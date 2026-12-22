#include "eastwood/StdDef.h"
#include "eastwood/Surface.h"
#include "RgbVbmiKernels.h"
#include <array>
#include <limits>
#include <stdexcept>
#include <vector>
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER) && \
    (defined(__i386__) || defined(__x86_64__))
#include <tmmintrin.h>
#endif
#if defined(__aarch64__) && (defined(__ARM_NEON) || defined(__ARM_NEON__))
#include <arm_neon.h>
#define EASTWOOD_BMP_NEON 1
#endif
#include "eastwood/Exception.h"

#include "eastwood/scaler/scalebit.h"

namespace eastwood {

void mmpxScale2x(const uint8_t*, uint8_t*, int, int, const Palette&);
void superXbrScale2x(const uint8_t*, uint8_t*, int, int, bool, Palette&);
void hq4xScale(const uint8_t*, uint8_t*, int, int, bool, Palette&);

namespace {

uint16_t checkedPitch(int32_t width, int32_t height, uint8_t bytesPerPixel)
{
    if (width <= 0 || height <= 0 || !bytesPerPixel ||
        width > std::numeric_limits<uint16_t>::max() / bytesPerPixel ||
        height > std::numeric_limits<int32_t>::max() / (width * bytesPerPixel))
        throw Exception(LOG_ERROR, "Surface", "Unsupported surface dimensions");
    return static_cast<uint16_t>(width * bytesPerPixel);
}

BytesPtr ownPixels(std::unique_ptr<uint8_t[]> pixels)
{
    auto buffer = std::make_shared<Bytes>(pixels.get());
    pixels.release();
    return buffer;
}

}

Surface::Surface(int32_t width, int32_t height, uint8_t bpp, Palette palette) :
    _bpp(bpp), _Bpp(bpp % 8 == 0 ? bpp / 8 : 0), _width(width), _height(height),
    _pitch(checkedPitch(width, height, _Bpp)),
    _pixels(ownPixels(std::make_unique<uint8_t[]>(size()))),
    _palette(0)
{
    _palette.swapColors(palette);
}

Surface::Surface(uint8_t *buffer, int32_t width, int32_t height, uint8_t bpp, Palette palette) :
    // Adopt the array before validation, including when construction fails.
    _bpp(bpp), _Bpp(bpp % 8 == 0 ? bpp / 8 : 0), _width(width), _height(height), _pitch(0),
    _pixels(ownPixels(std::unique_ptr<uint8_t[]>(buffer))), _palette(0)
{
    _pitch = checkedPitch(width, height, _Bpp);
    if (!buffer)
        throw Exception(LOG_ERROR, "Surface", "Missing pixel buffer");
    _palette.swapColors(palette);
}

Surface::Surface(AdoptPixels, std::unique_ptr<uint8_t[]> buffer, int32_t width,
                 int32_t height, uint8_t bpp, const Palette &palette) :
    _bpp(bpp), _Bpp(bpp % 8 == 0 ? bpp / 8 : 0), _width(width), _height(height),
    _pitch(checkedPitch(width, height, _Bpp)),
    _pixels(ownPixels(std::move(buffer))), _palette(palette)
{
}

Surface::Surface(const Surface &surface) :
    _bpp(surface._bpp), _Bpp(surface._Bpp), _width(surface._width), _height(surface._height),
    _pitch(surface._pitch), _pixels(), _palette(surface._palette)
{
    if (surface._pixels)
    {
        auto copy = std::make_unique_for_overwrite<uint8_t[]>(size());
        std::memcpy(copy.get(), static_cast<uint8_t*>(surface), size());
        _pixels = ownPixels(std::move(copy));
    }
}

Surface::Surface(Surface &&surface) : Surface()
{
    swap(surface);
}

Surface &Surface::operator=(const Surface &surface)
{
    if (this != &surface)
    {
        Surface copy(surface);
        swap(copy);
    }
    return *this;
}

Surface &Surface::operator=(Surface &&surface)
{
    if (this != &surface)
    {
        Surface moved(std::move(surface));
        swap(moved);
    }
    return *this;
}

void Surface::swap(Surface &surface)
{
    using std::swap;
    _palette.swapColors(surface._palette);
    swap(_bpp, surface._bpp);
    swap(_Bpp, surface._Bpp);
    swap(_width, surface._width);
    swap(_height, surface._height);
    swap(_pitch, surface._pitch);
    swap(_pixels, surface._pixels);
}

Surface::~Surface() = default;

std::span<uint8_t> Surface::pixels() & noexcept
{
    auto* data = _pixels ? static_cast<uint8_t*>(*_pixels) : nullptr;
    return data ? std::span(data, static_cast<std::size_t>(size())) : std::span<uint8_t>{};
}

std::span<const uint8_t> Surface::pixels() const & noexcept
{
    const auto* data = _pixels ? static_cast<uint8_t*>(*_pixels) : nullptr;
    return data ? std::span(data, static_cast<std::size_t>(size())) : std::span<const uint8_t>{};
}

namespace {
template<class Byte>
std::span<Byte> rowView(std::span<Byte> pixels, std::size_t pitch, std::size_t y)
{
    if (!pitch || y >= pixels.size() / pitch)
        throw std::out_of_range("Surface row out of range");
    return pixels.subspan(y * pitch, pitch);
}
}

std::span<uint8_t> Surface::row(std::size_t y) &
{
    return rowView(pixels(), _pitch, y);
}

std::span<const uint8_t> Surface::row(std::size_t y) const &
{
    return rowView(pixels(), _pitch, y);
}

bool Surface::scalePrecondition(Scaler scaler)
{
    if (scaler == SuperXbr2X || scaler == Hq4X) {
        const int factor = scaler == Hq4X ? 4 : 2;
        return (_bpp == 24 || (_bpp == 8 && _palette.size() != 0)) &&
               _width > 0 && _height > 0 &&
               _width <= std::numeric_limits<uint16_t>::max() / (3 * factor) &&
               _height <= std::numeric_limits<int32_t>::max() / (3 * factor * factor * _width);
    }
    if (scaler == Mmpx2X)
        return _Bpp == 1 && _palette.size() != 0 && _width > 0 && _height > 0 &&
               _width <= std::numeric_limits<uint16_t>::max() / 2 &&
               _height <= std::numeric_limits<int32_t>::max() / (4 * _width);
    return _width <= std::numeric_limits<uint16_t>::max() &&
           _height <= std::numeric_limits<uint16_t>::max() &&
           scale_precondition(scaler, _Bpp, _width, _height);
}

Surface Surface::getScaled(Scaler scaler)
{
    if (!scalePrecondition(scaler))
        throw Exception(LOG_ERROR, __FUNCTION__, "Unsupported scaler or input dimensions");

    if (scaler == SuperXbr2X || scaler == Hq4X) {
        const int factor = scaler == Hq4X ? 4 : 2;
        const auto scaleRgb = scaler == Hq4X ? hq4xScale : superXbrScale2x;
        Surface scaled(_width * factor, _height * factor, 24, Palette(0));
        scaleRgb(static_cast<uint8_t*>(*this), static_cast<uint8_t*>(scaled),
                 _width, _height, _bpp == 8, _palette);
        return scaled;
    }

    if (scaler == Mmpx2X) {
        Surface scaled(_width * 2, _height * 2, _bpp, _palette);
        mmpxScale2x(static_cast<uint8_t*>(*this), static_cast<uint8_t*>(scaled),
                    _width, _height, _palette);
        return scaled;
    }

    const int sx = scaler & 0xff;
    const int sy = scaler >> 8;
    if (_height > std::numeric_limits<int32_t>::max() / sy)
        throw Exception(LOG_ERROR, __FUNCTION__, "Scaled image is too large");

    Surface scaled(_width * sx, _height * sy, _bpp, _palette);
    scale(scaler, static_cast<uint8_t*>(scaled), scaled._pitch, static_cast<uint8_t*>(*this), _pitch, _Bpp, _width, _height);
    return scaled;
}

namespace {
// This portable loop is also inlined into the x86-targeted version below,
// where GCC/Clang can vectorize the packing using byte shuffles.
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER) && \
    (defined(__i386__) || defined(__x86_64__))
#define EASTWOOD_BMP_SSSE3 1
__attribute__((always_inline))
#endif
inline void convertRgbRow(char* output, const uint8_t* input, std::size_t pixels) noexcept
{
    for (std::size_t pixel = 0; pixel < pixels; ++pixel) {
        const auto i = 3 * pixel;
        output[i] = static_cast<char>(input[i + 2]);
        output[i + 1] = static_cast<char>(input[i + 1]);
        output[i + 2] = static_cast<char>(input[i]);
    }
}

#ifdef EASTWOOD_BMP_SSSE3
__attribute__((target("ssse3")))
void convertRgbRowSsse3(char* __restrict output, const uint8_t* __restrict input,
                        std::size_t pixels) noexcept
{
    // Reverse RGB->BGR within groups of five pixels (15 bytes) using
    // byte shuffles. Three *overlapping* 16-byte stores cover 45 bytes;
    // the last pixel is handled exactly. All loads/stores stay within
    // a 16-pixel, 48-byte input/output block, even at the final row.
    // BMP export always uses separate input and output buffers.
    const auto reverseTriples = _mm_setr_epi8(
        2, 1, 0, 5, 4, 3, 8, 7, 6, 11, 10, 9, 14, 13, 12, static_cast<char>(-128));
    while (pixels >= 16) {
        for (std::size_t segment = 0; segment < 3; ++segment) {
            const auto offset = segment * 15;
            const auto data = _mm_loadu_si128(
                reinterpret_cast<const __m128i*>(input + offset));
            _mm_storeu_si128(
                reinterpret_cast<__m128i*>(output + offset),
                _mm_shuffle_epi8(data, reverseTriples));
        }
        output[45] = static_cast<char>(input[47]);
        output[46] = static_cast<char>(input[46]);
        output[47] = static_cast<char>(input[45]);
        input += 48;
        output += 48;
        pixels -= 16;
    }
    convertRgbRow(output, input, pixels);
}
#endif

#ifdef EASTWOOD_BMP_NEON
void convertRgbRowNeon(char* output, const uint8_t* input, std::size_t pixels) noexcept
{
    // Load and store exactly 16 RGB triples, with no alignment assumption.
    constexpr std::size_t blockPixels = 16;
    for (; pixels >= blockPixels; pixels -= blockPixels) {
        auto channels = vld3q_u8(input);
        std::swap(channels.val[0], channels.val[2]);
        vst3q_u8(reinterpret_cast<uint8_t*>(output), channels);
        input += 3 * blockPixels;
        output += 3 * blockPixels;
    }
    convertRgbRow(output, input, pixels);
}
#endif

using RgbRowConverter = void (*)(char*, const uint8_t*, std::size_t) noexcept;

void writeNarrowRgbRows(std::ostream& output, const uint8_t* pixels, uint16_t pitch,
                  uint32_t padding, std::size_t width, int32_t height,
                  RgbRowConverter convert)
{
    constexpr std::size_t batchBytes = 16 * 1024;
    std::array<char, batchBytes> scratch;
    const auto stride = static_cast<std::size_t>(pitch) + padding;
    const auto rowsPerBatch = std::min<std::size_t>(height, batchBytes / stride);
    auto* const buffer = scratch.data();
    for (std::size_t row = 0; row < rowsPerBatch; ++row)
        std::memset(buffer + row * stride + pitch, 0, padding);

    for (std::size_t remaining = height; remaining > 0 && output;) {
        const auto count = std::min(rowsPerBatch, remaining);
        for (std::size_t row = 0; row < count; ++row)
            convert(buffer + row * stride, pixels + (--remaining) * pitch, width);
        output.write(buffer, count * stride);
    }
}

bool writePaddedIndexedRows(std::ostream& output, const uint8_t* pixels,
                            uint16_t pitch, uint32_t padding, int32_t height)
{
    constexpr std::size_t batchBytes = 4096;
    const auto stride = static_cast<std::size_t>(pitch) + padding;
    const auto rowsPerBatch = batchBytes / stride;
    if (rowsPerBatch < 2)
        return false;

    std::array<char, batchBytes> batch;
    for (std::size_t remaining = height; remaining > 0 && output;) {
        const auto count = std::min(rowsPerBatch, remaining);
        for (std::size_t row = 0; row < count; ++row) {
            const auto* source = pixels + (--remaining) * pitch;
            auto* destination = batch.data() + row * stride;
            std::memcpy(destination, source, pitch);
            std::memset(destination + pitch, 0, padding);
        }
        output.write(batch.data(), count * stride);
    }
    return true;
}

constexpr uint32_t fileHeaderSize = 14;
constexpr uint32_t infoHeaderSize = 40;

struct BmpLayout {
    uint16_t colors;
    uint32_t pixelOffset;
    uint32_t padding;
    uint32_t imageSize;
};

BmpLayout bmpLayout(int32_t width, int32_t height, uint8_t bpp, uint8_t bytesPerPixel,
                    uint16_t pitch, uint16_t paletteSize)
{
    const bool rgb = bpp == 24;
    const uint16_t colors = rgb ? 0 : paletteSize;
    if (!rgb && (bpp != 8 || !colors || colors > 256))
        throw Exception(LOG_ERROR, "saveBMP", "Format not supported");

    if (width <= 0 || height <= 0 || static_cast<int64_t>(width) * bytesPerPixel != pitch)
        throw Exception(LOG_ERROR, "saveBMP", "Invalid BMP dimensions");

    const uint32_t pixelOffset = fileHeaderSize + infoHeaderSize + 4u * colors;
    const uint32_t padding = (4u - pitch % 4u) % 4u;
    const uint64_t imageSize = static_cast<uint64_t>(height) * (pitch + padding);
    if (imageSize > std::numeric_limits<uint32_t>::max() - pixelOffset)
        throw Exception(LOG_ERROR, "saveBMP", "BMP file is too large");

    return {colors, pixelOffset, padding, static_cast<uint32_t>(imageSize)};
}
}

uint32_t Surface::bmpSize() const
{
    const auto layout = bmpLayout(_width, _height, _bpp, _Bpp, _pitch, _palette.size());
    return layout.pixelOffset + layout.imageSize;
}

bool Surface::saveBMP(std::ostream &output)
{
    const auto [colors, pixelOffset, padding, imageSize] =
        bmpLayout(_width, _height, _bpp, _Bpp, _pitch, _palette.size());
    const bool rgb = _bpp == 24;

    // Encode the header and palette into one bounded buffer. This avoids
    // separate stream operations for each byte and still needs no seeking.
    std::array<char, fileHeaderSize + infoHeaderSize + 256 * 4> header;
    auto* next = header.data();
    const auto putLE = [&next](uint32_t value, unsigned bytes) {
        for (unsigned i = 0; i < bytes; ++i)
            *next++ = static_cast<char>((value >> (8 * i)) & 0xff);
    };
    *next++ = 'B';
    *next++ = 'M';
    putLE(pixelOffset + imageSize, 4);
    putLE(0, 4); // reserved
    putLE(pixelOffset, 4);
    putLE(infoHeaderSize, 4);
    putLE(static_cast<uint32_t>(_width), 4);
    putLE(static_cast<uint32_t>(_height), 4);
    putLE(1, 2); // planes
    putLE(_bpp, 2);
    putLE(0, 4); // BI_RGB
    putLE(imageSize, 4);
    putLE(0, 4); // horizontal resolution
    putLE(0, 4); // vertical resolution
    putLE(colors, 4);
    putLE(0, 4); // all colors are important

    for (uint16_t i = 0; i < colors; ++i) {
        const auto &color = _palette[i];
        *next++ = static_cast<char>(color.b);
        *next++ = static_cast<char>(color.g);
        *next++ = static_cast<char>(color.r);
        *next++ = 0;
    }
    output.write(header.data(), next - header.data());

    auto convert = convertRgbRow;
#ifdef EASTWOOD_BMP_SSSE3
    // Select once per image; the baseline build never requires SSSE3.
    if (rgb && _width >= 16 && __builtin_cpu_supports("ssse3"))
        convert = convertRgbRowSsse3;
#elif defined(EASTWOOD_BMP_NEON)
    if (rgb && _width >= 16)
        convert = convertRgbRowNeon;
#endif
#ifdef EASTWOOD_RGB_VBMI_X86
    // VBMI is an optional fast path. Preserve the existing SSSE3/scalar
    // and ARM NEON implementations on unsupported CPUs and platforms.
    // Short rows with a large scalar tail can be faster with SSSE3.
    // Use VBMI for wider rows; leave narrow rows on the existing path.
    if (rgb && _width >= 64 && rgb_vbmi::supported())
        convert = rgb_vbmi::convert;
#endif
    const auto *pixels = static_cast<uint8_t*>(*this);
    if (rgb) {
        const auto stride = static_cast<std::size_t>(_pitch) + padding;
        if (stride <= 512) {
            // On narrow images, stream-call overhead is a larger share of export time.
            writeNarrowRgbRows(output, pixels, _pitch, padding, _width, _height, convert);
        } else {
            std::vector<char> row(stride);
            for (int32_t y = _height; y > 0 && output; --y) {
                const auto* source = pixels + static_cast<std::size_t>(y - 1) * _pitch;
                convert(row.data(), source, _width);
                output.write(row.data(), row.size());
            }
        }
    } else if (!padding || !writePaddedIndexedRows(output, pixels, _pitch, padding, _height)) {
        constexpr char zeros[3] = {};
        for (int32_t row = _height; row > 0 && output; --row) {
            const auto offset = static_cast<uint64_t>(row - 1) * _pitch;
            output.write(reinterpret_cast<const char*>(pixels + offset), _pitch);
            if (padding)
                output.write(zeros, padding);
        }
    }

    return static_cast<bool>(output);
}

}
