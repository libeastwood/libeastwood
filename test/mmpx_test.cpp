#include <eastwood/Surface.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>

int main()
{
    eastwood::Palette palette;
    palette[1].r = palette[1].g = palette[1].b = 255;
    eastwood::Surface source(3, 3, 8, palette);
    constexpr std::array<uint8_t, 9> input{0, 0, 1, 0, 1, 1, 1, 1, 1};
    std::copy(input.begin(), input.end(), static_cast<uint8_t*>(source));
    const auto scaled = source.getScaled(eastwood::Mmpx2X);
    constexpr std::array<uint8_t, 36> expected{
        0, 0, 0, 0, 1, 1,
        0, 0, 0, 0, 1, 1,
        0, 0, 0, 1, 1, 1,
        0, 0, 1, 1, 1, 1,
        1, 1, 1, 1, 1, 1,
        1, 1, 1, 1, 1, 1,
    };
    if (scaled.width() != 6 || scaled.height() != 6 || scaled.bpp() != 8 ||
        !std::equal(expected.begin(), expected.end(), static_cast<uint8_t*>(scaled))) {
        std::cerr << "Unexpected MMPX diagonal or dimensions\n";
        return 1;
    }
    auto scaledPalette = scaled.palette();
    if (scaledPalette[1].r != 255 || scaledPalette[1].g != 255 ||
        scaledPalette[1].b != 255 || !std::equal(input.begin(), input.end(), static_cast<uint8_t*>(source)))
        return 1;

    eastwood::Surface single(1, 1, 8, palette);
    static_cast<uint8_t*>(single)[0] = 1;
    const auto edge = single.getScaled(eastwood::Mmpx2X);
    const auto* edgePixels = static_cast<uint8_t*>(edge);
    return edge.size() == 4 && std::all_of(edgePixels, edgePixels + 4, [](auto value) {
        return value == 1;
    }) ? 0 : 1;
}
