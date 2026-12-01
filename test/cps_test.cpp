#include <eastwood/CpsFile.h>

#include <algorithm>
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

class OutputBuffer : public std::stringbuf {
    pos_type seekoff(off_type, std::ios::seekdir, std::ios::openmode) override
    {
        return pos_type(off_type(-1));
    }

    pos_type seekpos(pos_type, std::ios::openmode) override
    {
        return pos_type(off_type(-1));
    }
};

bool matchesCpsExport(bool compressible, bool embedPalette)
{
    eastwood::Palette palette;
    palette[1] = {13, 70, 255, 0};
    eastwood::Surface original(width, height, 8, palette);
    auto pixels = original.pixels();
    uint32_t noise = 0x6d2b79f5;
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        noise ^= noise << 13;
        noise ^= noise >> 17;
        noise ^= noise << 5;
        pixels[i] = static_cast<uint8_t>(compressible ? (i < pixelCount / 2 ? 1 : 2) : noise >> 24);
    }

    OutputBuffer target;
    std::ostream output(&target);
    if (!eastwood::CpsFile::saveCPS(output, original, embedPalette))
        return false;
    const auto bytes = target.str();
    if (bytes.size() < 10)
        return false;
    const auto wordAt = [&](std::size_t i) {
        return static_cast<unsigned>(static_cast<unsigned char>(bytes[i])) |
            (static_cast<unsigned>(static_cast<unsigned char>(bytes[i + 1])) << 8);
    };
    if (wordAt(0) + 2 != bytes.size() ||
        wordAt(2) != (compressible ? eastwood::FORMAT_80 : eastwood::UNCOMPRESSED) ||
        wordAt(4) != pixelCount || wordAt(6) != 0 ||
        wordAt(8) != (embedPalette ? paletteSize : 0))
        return false;

    std::istringstream input(bytes, std::ios::binary);
    eastwood::CpsFile copy(input, embedPalette ? eastwood::Palette(0) : palette);
    const auto decoded = copy.getSurface();
    auto roundTripPalette = decoded.palette();
    const auto color = roundTripPalette[1];
    return std::ranges::equal(decoded.pixels(), pixels) &&
           color.r == (embedPalette ? 12 : 13) &&
           color.g == (embedPalette ? 68 : 70) &&
           color.b == (embedPalette ? 252 : 255);
}

} // namespace

int main()
{
    for (bool compressible : {false, true}) {
        for (bool embedPalette : {false, true}) {
            if (!matchesCpsExport(compressible, embedPalette)) {
                std::cerr << "CPS export did not round-trip\n";
                return 1;
            }
        }
    }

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
