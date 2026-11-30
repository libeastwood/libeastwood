#include <array>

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
    std::array<char, 256 * 3> bytes;
    std::size_t used = 0;
    const unsigned shift = fullpal ? 0 : 2;
    for (const auto& color : _palette) {
        bytes[used++] = static_cast<char>(color.r >> shift);
        bytes[used++] = static_cast<char>(color.g >> shift);
        bytes[used++] = static_cast<char>(color.b >> shift);
        if (used == bytes.size()) {
            if (!output.write(bytes.data(), used))
                return false;
            used = 0;
        }
    }
    if (used)
        output.write(bytes.data(), used);
    return static_cast<bool>(output);
}

Palette::~Palette()
{
}

}
