#include <array>
#include <istream>

#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"

#include "eastwood/PalFile.h"

namespace eastwood {

namespace {

using PackedPalette = std::array<uint8_t, 256 * 3>;

template <unsigned Shift>
void expandPalette(const PackedPalette& rgb, Color* colors)
{
    for (std::size_t i = 0; i < 256; ++i) {
        const auto offset = i * 3;
        colors[i] = {static_cast<uint8_t>(rgb[offset] << Shift),
                     static_cast<uint8_t>(rgb[offset + 1] << Shift),
                     static_cast<uint8_t>(rgb[offset + 2] << Shift), 0};
    }
}

}

PalFile::PalFile(std::istream &stream, bool fullpal) : _palette(256)
{
    // Read exactly one palette, leaving any following bytes in the stream.
    PackedPalette rgb;
    if (!stream.read(reinterpret_cast<char*>(rgb.data()), rgb.size()))
        throw Exception(LOG_ERROR, "PalFile", "Incomplete palette: expected 256 RGB colors");

    // Choose the depth once and expand into the already-sized palette.
    if (fullpal)
        expandPalette<0>(rgb, _palette._palette.data());
    else
        expandPalette<2>(rgb, _palette._palette.data());
}

PalFile::~PalFile()
{
}

Palette PalFile::getPalette()
{
    return _palette;
}

}
