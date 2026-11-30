#include "eastwood/Surface.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>

namespace {
uint32_t hash(const eastwood::Surface& image)
{
    const auto* pixels = static_cast<uint8_t*>(image);
    uint32_t value = 2166136261u;
    for (int i = 0; i < image.size(); ++i)
        value = (value ^ pixels[i]) * 16777619u;
    return value;
}
}

int main()
{
    constexpr std::array<uint8_t, 25> indices{
        0,0,1,4,4, 0,1,1,3,4, 1,2,2,2,3, 2,2,4,1,0, 2,4,1,0,0};
    constexpr std::array<eastwood::Color, 5> colors{
        eastwood::Color{15,25,40,0}, {190,160,55,0}, {35,90,210,0},
        {191,158,59,0}, {246,235,163,0}};
    eastwood::Palette palette(5);
    for (uint16_t i = 0; i < 5; ++i)
        palette[i] = colors[i];
    eastwood::Surface indexed(5, 5, 8, palette);
    std::copy(indices.begin(), indices.end(), static_cast<uint8_t*>(indexed));
    eastwood::Surface rgb(5, 5, 24, eastwood::Palette(0));
    auto* pixel = static_cast<uint8_t*>(rgb);
    for (auto i : indices) {
        *pixel++ = colors[i].r;
        *pixel++ = colors[i].g;
        *pixel++ = colors[i].b;
    }

    // FFmpeg 7.1.5, raw RGB24 through the original hqx=n=4 filter.
    const auto check = [](const eastwood::Surface& image) {
        return image.width() == 20 && image.height() == 20 && image.bpp() == 24 &&
               !image.palette() && hash(image) == 0xa178493au;
    };
    if (!check(indexed.getScaled(eastwood::Hq4X)) || !check(rgb.getScaled(eastwood::Hq4X))) {
        std::cerr << "HQ4x differs from reference\n";
        return 1;
    }
    const auto old = indexed.getScaled(eastwood::Scale4X);
    if (old.width() != 20 || old.height() != 20 || old.bpp() != 8 || !old.palette()) {
        std::cerr << "HQ4x changed existing Scale4x behavior\n";
        return 1;
    }
    eastwood::Surface one(1, 1, 24, eastwood::Palette(0));
    constexpr std::array<uint8_t, 3> color{27, 58, 119};
    std::copy(color.begin(), color.end(), static_cast<uint8_t*>(one));
    const auto block = one.getScaled(eastwood::Hq4X);
    const auto* pixels = static_cast<uint8_t*>(block);
    if (block.width() != 4 || block.height() != 4)
        return 1;
    for (int i = 0; i < block.size(); i += 3)
        if (!std::equal(color.begin(), color.end(), pixels + i))
            return 1;

    eastwood::Surface wide(5462, 1, 8, palette);
    if (wide.scalePrecondition(eastwood::Hq4X)) {
        std::cerr << "HQ4x accepted a result with an unrepresentable pitch\n";
        return 1;
    }
}
