#include <limits>

#include "eastwood/PcxFile.h"
#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"
#include "eastwood/PalFile.h"


namespace eastwood {

const uint8_t ZSOFT_SIG = 0x0A;    //zsoft pcx format signature
constexpr int OFFSET = 128;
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
    _width = linebytes;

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
    Surface pic(_width, _height, 8, _palette);
    _stream.seekg(OFFSET, std::ios_base::beg);
    decodeRLE(pic, encodedBytes);
    return pic;
}

PcxFile::~PcxFile() {
    
}

} //eastwood
