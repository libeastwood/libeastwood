#include "eastwood/BmpFile.h"
#include "eastwood/Exception.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <vector>

namespace eastwood {
namespace {

uint16_t le16(const uint8_t* p) noexcept
{
    return static_cast<uint16_t>(uint16_t(p[0]) | (uint16_t(p[1]) << 8));
}

uint32_t le32(const uint8_t* p) noexcept
{
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

void exact(std::istream& input, uint8_t* data, std::size_t size)
{
    if (!input.read(reinterpret_cast<char*>(data), static_cast<std::streamsize>(size)))
        throw Exception(LOG_ERROR, "BmpFile", "Truncated BMP data");
}

void discard(std::istream& input, uint64_t count)
{
    // Support non-seekable streams as well as regular files.
    while (count) {
        const auto chunk = static_cast<std::streamsize>(
            std::min<uint64_t>(count, 1u << 20));
        input.ignore(chunk);
        if (input.gcount() != chunk)
            throw Exception(LOG_ERROR, "BmpFile", "Truncated BMP header or padding");
        count -= static_cast<uint64_t>(chunk);
    }
}

} // namespace

Surface BmpFile::getSurface()
{
    std::array<uint8_t, 14> file{};
    exact(_input, file.data(), file.size());
    if (file[0] != 'B' || file[1] != 'M')
        throw Exception(LOG_ERROR, "BmpFile", "Invalid BMP signature");

    const uint32_t fileSize = le32(file.data() + 2);
    const uint32_t pixelsAt = le32(file.data() + 10);
    std::array<uint8_t, 40> info{};
    exact(_input, info.data(), 4);
    const uint32_t headerSize = le32(info.data());
    if (headerSize < info.size() || headerSize > 4096 ||
        uint64_t(14) + headerSize > pixelsAt)
        throw Exception(LOG_ERROR, "BmpFile", "Unsupported BMP header");
    exact(_input, info.data() + 4, info.size() - 4);

    const int32_t width = std::bit_cast<int32_t>(le32(info.data() + 4));
    const int32_t signedHeight = std::bit_cast<int32_t>(le32(info.data() + 8));
    const uint16_t bpp = le16(info.data() + 14);
    const uint32_t compression = le32(info.data() + 16);
    const uint32_t imageSize = le32(info.data() + 20);
    const uint32_t colorsUsed = le32(info.data() + 32);
    if (width <= 0 || signedHeight == 0 ||
        signedHeight == std::numeric_limits<int32_t>::min() ||
        le16(info.data() + 12) != 1 || (bpp != 8 && bpp != 24) ||
        compression != 0)
        throw Exception(LOG_ERROR, "BmpFile", "Unsupported BMP dimensions or pixel format");

    const auto height = signedHeight < 0 ? -signedHeight : signedHeight;
    const bool topDown = signedHeight < 0;
    const uint32_t colors = bpp == 8 ? (colorsUsed ? colorsUsed : 256u) : 0u;
    if (colors > 256 || (bpp == 8 && colors == 0))
        throw Exception(LOG_ERROR, "BmpFile", "Invalid BMP color table");

    const uint64_t lineBytes = uint64_t(width) * (bpp / 8);
    const uint64_t stride = (lineBytes + 3u) & ~uint64_t{3};
    const uint64_t payload = stride * uint64_t(height);
    const uint64_t paletteAt = uint64_t(14) + headerSize;
    if (lineBytes > std::numeric_limits<uint16_t>::max() ||
        uint64_t(pixelsAt) < paletteAt + 4ull * colors ||
        uint64_t(pixelsAt) + payload > std::numeric_limits<uint32_t>::max() ||
        (fileSize && uint64_t(fileSize) < uint64_t(pixelsAt) + payload) ||
        (imageSize && uint64_t(imageSize) < payload))
        throw Exception(LOG_ERROR, "BmpFile", "Invalid BMP size or pixel offset");

    discard(_input, headerSize - info.size());
    Palette palette(static_cast<uint16_t>(colors));
    for (uint32_t i = 0; i < colors; ++i) {
        std::array<uint8_t, 4> entry{};
        exact(_input, entry.data(), entry.size());
        palette[static_cast<uint16_t>(i)] = {entry[2], entry[1], entry[0], entry[3]};
    }
    discard(_input, uint64_t(pixelsAt) - paletteAt - 4ull * colors);

    Surface image(width, height, static_cast<uint8_t>(bpp), palette);
    std::vector<uint8_t> inputRow(static_cast<std::size_t>(stride));
    for (int32_t fileRow = 0; fileRow < height; ++fileRow) {
        exact(_input, inputRow.data(), inputRow.size());
        const auto y = topDown ? fileRow : height - 1 - fileRow;
        auto out = image.row(static_cast<std::size_t>(y));
        if (bpp == 8) {
            for (std::size_t x = 0; x < out.size(); ++x) {
                const uint8_t index = inputRow[x];
                if (index >= colors)
                    throw Exception(LOG_ERROR, "BmpFile", "BMP palette index out of range");
                out[x] = index;
            }
        } else {
            for (int32_t x = 0; x < width; ++x) {
                out[3*x] = inputRow[3*x+2];
                out[3*x+1] = inputRow[3*x+1];
                out[3*x+2] = inputRow[3*x];
            }
        }
    }
    return image;
}

} // namespace eastwood
