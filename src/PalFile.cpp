#include <istream>

#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"

#include "eastwood/PalFile.h"

namespace eastwood {

PalFile::PalFile(std::istream &stream, bool fullpal) : _palette(256)
{
    const unsigned scale = fullpal ? 1 : 4;
    for (uint16_t i = 0; i < _palette.size(); ++i) {
        unsigned char rgb[3];
        if (!stream.read(reinterpret_cast<char*>(rgb), sizeof(rgb)))
            throw Exception(LOG_ERROR, "PalFile", "Incomplete palette: expected 256 RGB colors");
        _palette[i].r = static_cast<uint8_t>(rgb[0] * scale);
        _palette[i].g = static_cast<uint8_t>(rgb[1] * scale);
        _palette[i].b = static_cast<uint8_t>(rgb[2] * scale);
        _palette[i].unused = 0;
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
