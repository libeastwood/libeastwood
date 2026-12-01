#include <eastwood/FntFile.h>
#include <cstdint>
#include <iostream>

namespace {

bool emptyFontIgnoresText()
{
    const eastwood::FntFile font;
    uint16_t width = 1, height = 1;
    font.extents("text", width, height);
    eastwood::Surface surface(2, 2, 8, eastwood::Palette(0));
    surface.row(0)[0] = 42;
    font.render("text", surface, 0, 0, 0);
    return width == 0 && height == 0 &&
           surface.row(0)[0] == 42 && surface.row(0)[1] == 0 &&
           surface.row(1)[0] == 0 && surface.row(1)[1] == 0;
}

} // namespace

int main()
{
    if (!emptyFontIgnoresText()) {
        std::cerr << "FNT dimensions or rendered glyph pixels changed\n";
        return 1;
    }
}
