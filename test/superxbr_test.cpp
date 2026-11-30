#include "eastwood/Surface.h"

#include <algorithm>
#include <array>
#include <iostream>
#include <sstream>
#include <string>

int main()
{
    constexpr std::array<uint8_t, 9> indices{0, 0, 1, 0, 1, 2, 1, 2, 2};
    constexpr std::array<eastwood::Color, 3> colors{
        eastwood::Color{15, 25, 40, 0}, {190, 160, 55, 0}, {35, 90, 210, 0}};
    eastwood::Palette palette(3);
    for (uint16_t i = 0; i < 3; ++i)
        palette[i] = colors[i];
    eastwood::Surface indexed(3, 3, 8, palette);
    std::copy(indices.begin(), indices.end(), static_cast<uint8_t*>(indexed));
    eastwood::Surface rgb(3, 3, 24, eastwood::Palette(0));
    auto* src = static_cast<uint8_t*>(rgb);
    for (const auto i : indices) {
        *src++ = colors[i].r;
        *src++ = colors[i].g;
        *src++ = colors[i].b;
    }
    const auto scaled = indexed.getScaled(eastwood::SuperXbr2X);
    const auto direct = rgb.getScaled(eastwood::SuperXbr2X);
    // Independent golden from Hanson Wang's reference implementation.
    constexpr std::array<uint8_t, 108> expected{
        15, 25, 40, 15, 25, 40, 15, 25, 40, 67, 61, 40, 175, 143, 48, 190, 160, 58,
        15, 25, 40, 15, 25, 40, 15, 25, 40, 138, 109, 40, 190, 160, 57, 142, 138, 106,
        15, 25, 40, 15, 25, 40, 130, 107, 40, 190, 160, 57, 113, 132, 155, 51, 96, 190,
        69, 62, 40, 118, 98, 40, 190, 160, 56, 143, 151, 147, 35, 90, 210, 35, 90, 210,
        162, 134, 48, 190, 160, 55, 119, 133, 145, 35, 90, 210, 35, 90, 210, 35, 90, 210,
        190, 160, 55, 148, 140, 96, 65, 103, 182, 35, 90, 210, 35, 90, 210, 35, 90, 210};
    const auto matches = [&](const eastwood::Surface& surface) {
        return surface.width() == 6 && surface.height() == 6 && surface.bpp() == 24 &&
               surface.pitch() == 18 && !surface.palette() &&
               std::equal(expected.begin(), expected.end(), static_cast<uint8_t*>(surface));
    };
    if (!matches(scaled) || !matches(direct)) {
        std::cerr << "Super-xBR RGB24 result differs from reference\n";
        return 1;
    }
    eastwood::Surface single(1, 1, 24, eastwood::Palette(0));
    std::copy_n(static_cast<uint8_t*>(rgb), 3, static_cast<uint8_t*>(single));
    auto doubled = single.getScaled(eastwood::SuperXbr2X);
    const auto* doubledPixels = static_cast<uint8_t*>(doubled);
    constexpr std::array<uint8_t, 12> repeated{15, 25, 40, 15, 25, 40, 15, 25, 40, 15, 25, 40};
    if (doubled.width() != 2 || doubled.height() != 2 ||
        !std::equal(repeated.begin(), repeated.end(), doubledPixels)) {
        std::cerr << "Super-xBR did not preserve a single flat pixel\n";
        return 1;
    }

    // This grid exercises both flat windows and boundaries with interpolated colors.
    // The checksum is from the original non-specialized implementation.
    constexpr int gridWidth = 320, gridHeight = 200;
    eastwood::Palette gridPalette(16);
    for (uint16_t i = 0; i < gridPalette.size(); ++i)
        gridPalette[i] = {uint8_t(i * 37), uint8_t(i * 89), uint8_t(i * 51), 0};
    eastwood::Surface grid(gridWidth, gridHeight, 8, gridPalette);
    auto gridPixels = grid.pixels();
    for (int y = 0; y < gridHeight; ++y)
        for (int x = 0; x < gridWidth; ++x)
            gridPixels[y * gridWidth + x] = static_cast<uint8_t>((x / 4 ^ y / 4) % 16);
    const auto zoomedGrid = grid.getScaled(eastwood::SuperXbr2X);
    uint64_t checksum = 14695981039346656037ULL;
    for (const auto value : zoomedGrid.pixels())
        checksum = (checksum ^ value) * 1099511628211ULL;
    if (checksum != 15385751400119838475ULL) {
        std::cerr << "Super-xBR changed the mix of flat areas and interpolated edges\n";
        return 1;
    }

    eastwood::Surface wide(10923, 1, 8, palette);
    if (wide.scalePrecondition(eastwood::SuperXbr2X)) {
        std::cerr << "Super-xBR accepted a result with an unrepresentable pitch\n";
        return 1;
    }

    std::ostringstream output;
    if (!rgb.saveBMP(output)) {
        std::cerr << "RGB24 BMP write failed\n";
        return 1;
    }
    const auto bmp = output.str();
    const std::string firstRow{"\x37\xa0\xbe\xd2\x5a\x23\xd2\x5a\x23\0\0\0", 12};
    if (bmp.size() != 90 || rgb.bmpSize() != bmp.size() || bmp.substr(0, 2) != "BM" || bmp[2] != 90 ||
        bmp[10] != 54 || bmp[28] != 24 || bmp[34] != 36 || bmp[46] != 0 ||
        bmp.substr(54, 12) != firstRow) {
        std::cerr << "RGB24 BMP header, bottom-up BGR row, or padding is incorrect\n";
        return 1;
    }
}
