#include <array>
#include "PaletteKernels.h"
#include <istream>

#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"

#include "eastwood/PalFile.h"

namespace eastwood {

namespace {

using PackedPalette = std::array<uint8_t, 256 * 3>;

}

PalFile::PalFile(std::istream &stream, bool fullpal) : _palette(256)
{
    // Read exactly one palette, leaving any following bytes in the stream.
    PackedPalette rgb;
    if (!stream.read(reinterpret_cast<char*>(rgb.data()), rgb.size()))
        throw Exception(LOG_ERROR, "PalFile", "Incomplete palette: expected 256 RGB colors");

    // Choose the depth once and expand into the already-sized palette.
    if (fullpal)
        palette_kernels::expand<0>(rgb.data(), _palette._palette.data(), 256);
    else
        palette_kernels::expand<2>(rgb.data(), _palette._palette.data(), 256);
}

PalFile::~PalFile()
{
}

Palette PalFile::getPalette()
{
    return _palette;
}

}
