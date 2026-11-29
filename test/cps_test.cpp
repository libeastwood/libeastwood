#include <eastwood/CpsFile.h>

#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

namespace {

constexpr uint16_t width = 320;
constexpr uint16_t height = 200;
constexpr uint16_t pixelCount = 64000;
constexpr uint16_t paletteSize = 256 * 3;

std::string makeCps(bool embedPalette)
{
    std::string bytes;
    const auto word = [&](uint16_t value) {
        bytes.push_back(static_cast<char>(value & 0xff));
        bytes.push_back(static_cast<char>(value >> 8));
    };

    const uint16_t paletteBytes = embedPalette ? paletteSize : 0;
    word(8 + paletteBytes + pixelCount); // Excludes the size field itself.
    word(0); // Uncompressed indexed pixels.
    word(pixelCount);
    word(0); // High word of the pixel count.
    word(paletteBytes);
    if (embedPalette) {
        const auto start = bytes.size();
        bytes.resize(start + paletteBytes, '\0');
        bytes[start + 3] = 3;
        bytes[start + 4] = 17;
        bytes[start + 5] = 63;
    }
    for (unsigned i = 0; i < pixelCount; ++i)
        bytes.push_back(static_cast<char>(i % 4));
    return bytes;
}

bool verifyImage(const eastwood::Surface& surface, uint8_t red, uint8_t green, uint8_t blue)
{
    if (surface.width() != width || surface.height() != height ||
        surface.bpp() != 8 || surface.size() != pixelCount) {
        std::cerr << "Unexpected CPS image dimensions or depth\n";
        return false;
    }
    const auto* pixels = static_cast<uint8_t*>(surface);
    if (!pixels)
        return false;
    for (unsigned i = 0; i < pixelCount; ++i) {
        if (pixels[i] != i % 4) {
            std::cerr << "Unexpected CPS pixel at " << i << '\n';
            return false;
        }
    }
    auto palette = surface.palette();
    const auto& color = palette[1];
    if (color.r != red || color.g != green || color.b != blue) {
        std::cerr << "Unexpected CPS palette color\n";
        return false;
    }
    return true;
}

} // namespace

int main()
{
    std::istringstream embedded(makeCps(true), std::ios::binary);
    eastwood::CpsFile embeddedImage(embedded);
    if (!verifyImage(embeddedImage.getSurface(), 12, 68, 252))
        return 1;

    eastwood::Palette external;
    external[1].r = 20;
    external[1].g = 28;
    external[1].b = 36;
    std::istringstream paletteLess(makeCps(false), std::ios::binary);
    eastwood::CpsFile externalImage(paletteLess, external);
    if (!verifyImage(externalImage.getSurface(), 20, 28, 36))
        return 1;
}
