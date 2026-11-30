#include <array>
#include <istream>

#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"

#include "eastwood/PalFile.h"

namespace eastwood {

PalFile::PalFile(std::istream &stream, bool fullpal) : _palette(256)
{
    // Read exactly one palette, leaving any following bytes in the stream.
    std::array<unsigned char, 256 * 3> rgb;
    if (!stream.read(reinterpret_cast<char*>(rgb.data()), rgb.size()))
        throw Exception(LOG_ERROR, "PalFile", "Incomplete palette: expected 256 RGB colors");

    const unsigned scale = fullpal ? 1 : 4;
    for (uint16_t i = 0; i < _palette.size(); ++i) {
        const auto offset = i * 3u;
        _palette[i] = {static_cast<uint8_t>(rgb[offset] * scale),
                       static_cast<uint8_t>(rgb[offset + 1] * scale),
                       static_cast<uint8_t>(rgb[offset + 2] * scale), 0};
    }
}

PalFile::~PalFile()
{
}

Palette PalFile::getPalette()
{
    return _palette;
}

}
