#include <array>
#include <limits>
#include <memory>

#include "eastwood/PcxFile.h"
#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"
#include "eastwood/PalFile.h"


namespace eastwood {

const uint8_t ZSOFT_SIG = 0x0A;    //zsoft pcx format signature
constexpr int OFFSET = 128;
constexpr int LINE_BYTES_OFFSET = 66;
constexpr int PALETTE_BYTES = 768;
constexpr int PALETTE_MARKER = 0x0c;

static std::streamoff paletteMarkerOffset(std::streamsize size)
{
    if (size <= OFFSET + PALETTE_BYTES + 1)
        throw Exception(LOG_ERROR, "PcxFile", "Image data or palette missing");
    return size - PALETTE_BYTES - 1;
}

PcxFile::PcxFile(std::istream &stream):
Decode(stream, 0, 0), _format(V30_STD)
{
    uint16_t x_min,
             y_min, 
             x_max, 
             y_max;
    uint16_t linebytes;
    
    if(_stream.get() != ZSOFT_SIG)
        throw(Exception(LOG_ERROR, "PcxFile", "Not a zSoft PCX"));
    
    _format = static_cast<formatVersion>(_stream.get());
    if(_format != V30_STD)
        throw(Exception(LOG_ERROR, "PcxFile", "Formats other than 5 not handled"));
    
    if(_stream.get() != 1)
        throw(Exception(LOG_ERROR, "PcxFile", "Encoding byte not correct"));
    
    if (_stream.get() != 8)
        throw Exception(LOG_ERROR, "PcxFile", "Only 8-bit PCX is supported");
    
    x_min = readU16LE();
    y_min = readU16LE();
    x_max = readU16LE();
    y_max = readU16LE();
    
    //ignore resolution and 16 color palette
    _stream.seekg(53, std::ios_base::cur);
    
    //again make sure we have a 256 colour image
    if(_stream.get() != 1)
        throw(Exception(LOG_ERROR, "PcxFile", "Bitplanes > 1 not supported"));
    
    linebytes = readU16LE();
    const auto height = int(y_max) - y_min + 1;
    const auto width = int(x_max) - x_min + 1;
    if (!_stream || width <= 0 || width > linebytes || height <= 0 ||
        height > std::numeric_limits<uint16_t>::max())
        throw Exception(LOG_ERROR, "PcxFile", "Invalid PCX dimensions or scan line length");
    _height = height;
    _width = width;

    _stream.seekg(paletteMarkerOffset(streamSize()), std::ios_base::beg);
    if (_stream.get() != PALETTE_MARKER)
        throw Exception(LOG_ERROR, "PcxFile", "256-color palette marker missing");
    PalFile pal(_stream, true);
    if (!_stream)
        throw Exception(LOG_ERROR, "PcxFile", "Incomplete PCX palette");
    _palette = pal.getPalette();
}

Surface PcxFile::getSurface()
{
    const auto encodedBytes = paletteMarkerOffset(streamSize()) - OFFSET;
    // Keep logical dimensions separate from the padded row length without
    // changing the installed PcxFile object layout.
    _stream.seekg(LINE_BYTES_OFFSET, std::ios::beg);
    const auto lineBytes = readU16LE();
    if (!_stream || lineBytes < _width)
        throw Exception(LOG_ERROR, "PcxFile", "Invalid PCX scan line length");
    Surface pic(_width, _height, 8, _palette);
    _stream.seekg(OFFSET, std::ios_base::beg);
    decodeRLE(pic, encodedBytes, lineBytes);
    return pic;
}

bool PcxFile::savePCX(std::ostream& output, const Surface& picture)
{
    constexpr auto maxWord = std::numeric_limits<uint16_t>::max();
    const auto width = picture.width();
    const auto height = picture.height();
    auto palette = picture.palette();
    if (picture.bpp() != 8 || width <= 0 || width >= maxWord ||
        height <= 0 || height > maxWord || palette.size() != 256)
        throw Exception(LOG_ERROR, "savePCX", "PCX requires an 8-bit indexed surface with 256 palette colors");
    if (!output)
        return false;

    const auto lineBytes = static_cast<unsigned>((width + 1) & ~1);
    std::array<char, OFFSET> header{};
    const auto putLE = [&](std::size_t pos, uint16_t value) {
        header[pos] = static_cast<char>(value & 0xff);
        header[pos + 1] = static_cast<char>(value >> 8);
    };
    header[0] = ZSOFT_SIG;
    header[1] = V30_STD;
    header[2] = 1; // RLE.
    header[3] = 8;
    putLE(8, width - 1);
    putLE(10, height - 1);
    putLE(12, width);
    putLE(14, height);
    header[65] = 1; // One plane of indexed pixels.
    putLE(LINE_BYTES_OFFSET, lineBytes);
    putLE(68, 1); // Color palette.
    if (!output.write(header.data(), header.size()))
        return false;

    // Every pixel needs at most two bytes. Reuse the scratch row without
    // growing a vector or checking for a pad byte inside the pixel loop.
    const auto encoded = std::make_unique_for_overwrite<char[]>(2 * lineBytes);
    const bool padded = width % 2 != 0;
    for (int y = 0; y < height; ++y) {
        auto* next = encoded.get();
        const auto pixels = picture.row(y);
        bool writePad = padded;
        for (std::size_t x = 0; x < pixels.size();) {
            const auto value = pixels[x++];
            unsigned run = 1;
            while (x < pixels.size() && run < 63 && pixels[x] == value) {
                ++run;
                ++x;
            }
            // The zero pad belongs to the final run when it fits.
            if (writePad && x == pixels.size() && value == 0 && run < 63) {
                ++run;
                writePad = false;
            }
            if (run > 1 || value >= 0xc0)
                *next++ = static_cast<char>(0xc0 | run);
            *next++ = static_cast<char>(value);
        }
        if (writePad)
            *next++ = 0;
        if (!output.write(encoded.get(), next - encoded.get()))
            return false;
    }
    if (!output.put(PALETTE_MARKER))
        return false;
    return palette.savePAL(output, true);
}

PcxFile::~PcxFile() {
    
}

} //eastwood
