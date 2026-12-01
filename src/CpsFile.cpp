#include <array>
#include <istream>
#include <ostream>

#include "eastwood/StdDef.h"

#include "eastwood/CpsFile.h"
#include "eastwood/Exception.h"
#include "eastwood/GraphicsCompression.h"
#include "eastwood/Log.h"
#include "eastwood/PalFile.h"

namespace eastwood {

namespace {

constexpr std::streamsize fileSizeFieldBytes = 2;
constexpr std::size_t headerBytes = 10;
constexpr uint16_t width = 320;
constexpr uint16_t height = 200;
constexpr uint16_t paletteColors = 256;
constexpr uint16_t embeddedPaletteBytes = paletteColors * 3;

} // namespace

CpsFile::CpsFile(std::istream &stream, Palette palette) :
    Decode(stream, width, height, palette), _format(UNCOMPRESSED)
{
    readHeader();
}

void CpsFile::readHeader()
{
    std::array<unsigned char, headerBytes> header;
    if (!_stream.read(reinterpret_cast<char *>(header.data()), header.size()))
        throw Exception(LOG_ERROR, "CpsFile", "Invalid file size");

    const auto wordAt = [&](std::size_t offset) {
        return static_cast<uint16_t>(header[offset] | (uint16_t{header[offset + 1]} << 8));
    };
    // The stored size excludes the size word itself.
    const auto fileBytes = static_cast<std::streamsize>(wordAt(0)) + fileSizeFieldBytes;
    if (fileBytes != streamSize())
        throw Exception(LOG_ERROR, "CpsFile", "Invalid file size");

    const auto compression = wordAt(2);
    switch (compression) {
        case UNCOMPRESSED:
        case FORMAT_80:
            _format = static_cast<compressionFormat>(compression);
            break;
        case FORMAT_LBM:
            throw Exception(LOG_ERROR, "CpsFile", "LBM format support not implemented");
        default:
            throw Exception(LOG_ERROR, "CpsFile", "Format not supported: %x",
                            static_cast<unsigned>(compression));
    }

    const auto imageBytes = uint32_t{wordAt(4)} | (uint32_t{wordAt(6)} << 16);
    if (imageBytes != uint32_t{_width} * _height)
        throw Exception(LOG_ERROR, "CpsFile", "Invalid image size");

    const auto paletteBytes = wordAt(8);
    if (paletteBytes == embeddedPaletteBytes) {
        LOG_DEBUG("%s", "CPS has embedded palette");
        if (_palette) {
            if (_stream.ignore(paletteBytes).gcount() != paletteBytes)
                throw Exception(LOG_ERROR, "CpsFile", "Incomplete CPS palette");
        } else {
            PalFile paletteFile(_stream);
            _palette = paletteFile.getPalette();
        }
    } else if (!_palette) {
        throw Exception(LOG_ERROR, "CpsFile", "No palette provided as argument or embedded in CPS");
    }
}

CpsFile::~CpsFile() = default;

Surface CpsFile::getSurface()
{
    Surface picture(_width, _height, 8, _palette);
    auto pixels = picture.pixels();

    switch (_format) {
        case UNCOMPRESSED:
            if (!_stream.read(reinterpret_cast<char *>(pixels.data()),
                              static_cast<std::streamsize>(pixels.size())))
                throw Exception(LOG_ERROR, __FUNCTION__, "Incomplete CPS image data");
            break;
        case FORMAT_80:
            if (decode80Size(_stream, pixels) != pixels.size())
                throw Exception(LOG_ERROR, __FUNCTION__, "Incorrect CPS decoded image size");
            break;
        case FORMAT_LBM:
            throw Exception(LOG_ERROR, __FUNCTION__, "LBM format not yet supported");
        default:
            throw Exception(LOG_ERROR, __FUNCTION__, "Unknown format");
    }
    return picture;
}

bool CpsFile::saveCPS(std::ostream& output, const Surface& picture, bool embedPalette)
{
    const auto pixels = picture.pixels();
    if (picture.width() != width || picture.height() != height || picture.bpp() != 8 ||
        pixels.size() != std::size_t{width} * height)
        throw Exception(LOG_ERROR, "saveCPS", "CPS requires a 320x200 indexed surface");

    auto palette = embedPalette ? picture.palette() : Palette(0);
    if (embedPalette && palette.size() != paletteColors)
        throw Exception(LOG_ERROR, "saveCPS", "CPS requires 256 embedded palette colors");
    if (!output)
        return false;

    const auto compressed = encodeFormat80(pixels);
    const bool useCompression = compressed.size() < pixels.size();
    const auto payload = useCompression ? std::span<const uint8_t>(compressed) : pixels;
    const auto paletteBytes = embedPalette ? embeddedPaletteBytes : 0;
    // Even the uncompressed file with a palette fits in the 16-bit size field.
    const auto fileSize = headerBytes - fileSizeFieldBytes + paletteBytes + payload.size();

    std::array<char, headerBytes> header{};
    const auto putWord = [&](std::size_t offset, uint16_t value) {
        header[offset] = static_cast<char>(value & 0xff);
        header[offset + 1] = static_cast<char>(value >> 8);
    };
    putWord(0, static_cast<uint16_t>(fileSize));
    putWord(2, useCompression ? FORMAT_80 : UNCOMPRESSED);
    putWord(4, static_cast<uint16_t>(pixels.size())); // Low word of the 32-bit size.
    putWord(8, paletteBytes);
    if (!output.write(header.data(), header.size()))
        return false;
    if (embedPalette && !palette.savePAL(output))
        return false;
    return static_cast<bool>(output.write(reinterpret_cast<const char*>(payload.data()), payload.size()));
}

}
