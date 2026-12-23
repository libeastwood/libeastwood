#include <algorithm>
#include <array>
#include "PaletteKernels.h"

#include "eastwood/StdDef.h"
#include "eastwood/Palette.h"

namespace eastwood {

Palette::Palette(uint16_t colors) : _palette(colors)
{
}

bool Palette::savePAL(std::ostream &output, bool fullpal)
{
    // A normal 256-color palette fits in one write. Larger palettes use
    // the same bounded stack buffer rather than allocating another palette.
    std::array<uint8_t, 256 * 3> bytes;
    for (std::size_t offset = 0; offset < _palette.size();) {
        const auto count = std::min(std::size_t{256}, _palette.size() - offset);
        if (fullpal)
            palette_kernels::pack<0>(_palette.data() + offset, bytes.data(), count);
        else
            palette_kernels::pack<2>(_palette.data() + offset, bytes.data(), count);
        if (!output.write(reinterpret_cast<const char*>(bytes.data()),
                          static_cast<std::streamsize>(3 * count)))
            return false;
        offset += count;
    }
    return static_cast<bool>(output);
}

Palette::~Palette()
{
}

}
