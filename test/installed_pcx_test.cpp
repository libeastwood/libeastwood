#include <eastwood/PcxFile.h>

#include <iostream>
#include <sstream>
#include <string>

int main()
{
    // A 2-by-1, 8-bit indexed PCX with two literal pixels and a palette.
    std::string pcx(128 + 2 + 1 + 768, '\0');
    pcx[0] = 0x0a;   // ZSoft signature
    pcx[1] = 5;      // Version 3.0
    pcx[2] = 1;      // Run-length encoding
    pcx[3] = 8;      // Bits per pixel
    pcx[8] = 1;      // Inclusive maximum x
    pcx[65] = 1;     // Color planes
    pcx[66] = 2;     // Bytes per scan line
    pcx[128] = 3;
    pcx[129] = 7;
    pcx[130] = 0x0c; // Palette marker

    std::istringstream stream(pcx);
    eastwood::PcxFile image(stream);
    auto surface = image.getSurface();
    if (!stream.good() || stream.tellg() != std::streampos(130) || stream.gcount() != 1) {
        std::cerr << "Unexpected caller stream state after PCX decoding\n";
        return 1;
    }
    if (surface.width() != 2 || surface.height() != 1 || surface.bpp() != 8) {
        std::cerr << "Unexpected PCX surface dimensions or depth\n";
        return 1;
    }
    const auto* pixels = static_cast<uint8_t*>(surface);
    if (pixels[0] != 3 || pixels[1] != 7) {
        std::cerr << "Unexpected PCX pixel indices\n";
        return 1;
    }
}
