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

std::string makeCps(bool embedPalette, bool compressed = false)
{
    std::string bytes;
    const auto word = [&](uint16_t value) {
        bytes.push_back(static_cast<char>(value & 0xff));
        bytes.push_back(static_cast<char>(value >> 8));
    };

    const uint16_t paletteBytes = embedPalette ? paletteSize : 0;
    constexpr uint16_t format80Bytes = 9; // Two four-byte runs and a terminator.
    word(8 + paletteBytes + (compressed ? format80Bytes : pixelCount));
    word(compressed ? eastwood::FORMAT_80 : eastwood::UNCOMPRESSED);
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
    if (compressed) {
        for (char color : {char(1), char(2)}) {
            bytes.push_back(static_cast<char>(0xfe)); // Format80 fill.
            word(pixelCount / 2);
            bytes.push_back(color);
        }
        bytes.push_back(static_cast<char>(0x80)); // Format80 terminator.
    } else {
        for (unsigned i = 0; i < pixelCount; ++i)
            bytes.push_back(static_cast<char>(i % 4));
    }
    return bytes;
}

bool verifyImage(const eastwood::Surface& surface, uint8_t red, uint8_t green, uint8_t blue,
                 bool compressed = false)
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
        const auto expected = compressed ? (i < pixelCount / 2 ? 1U : 2U) : i % 4;
        if (pixels[i] != expected) {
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
    std::istringstream compressed(makeCps(true, true), std::ios::binary);
    eastwood::CpsFile compressedImage(compressed);
    if (!verifyImage(compressedImage.getSurface(), 12, 68, 252, true))
        return 1;

    std::istringstream overridden(makeCps(true, true), std::ios::binary);
    eastwood::CpsFile overriddenImage(overridden, external);
    if (!verifyImage(overriddenImage.getSurface(), 20, 28, 36, true))
        return 1;
}
