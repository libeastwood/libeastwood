#include "eastwood/Surface.h"
#include "eastwood/scaler/scalebit.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>

namespace {
constexpr unsigned height = 6;
constexpr unsigned maxWidth = 64;
constexpr unsigned maxBpp = 4;
constexpr unsigned maxOutput = maxWidth * height * maxBpp * 16;

struct Mode {
    eastwood::Scaler scaler;
    unsigned x;
    unsigned y;
};

constexpr std::array modes{
    Mode{eastwood::Scale2X, 2, 2}, Mode{eastwood::Scale2X3, 2, 3},
    Mode{eastwood::Scale2X4, 2, 4}, Mode{eastwood::Scale3X, 3, 3},
    Mode{eastwood::Scale4X, 4, 4}};

// Reference hashes from the pinned upstream revision in scalar (NOMEM) mode.
constexpr uint32_t expected[][5] = {
    {0x5946951d, 0x637ee74d, 0xa3bba3a1, 0x7ff01c1a, 0x87a11bcf},
    {0xeaa8af71, 0xdd14bb39, 0xf3e93879, 0xdf15c555, 0x312884a9},
    {0xb47ea931, 0x7b37d935, 0x15867b81, 0xe721dfc1, 0x2f5fb241},
    {0x14418a06, 0xe2a777df, 0xf77106fe, 0x71d56f92, 0x5c7a7e9a},
    {0xa5b095b5, 0x4b8ddef1, 0xb32ab1bd, 0xeed8fb35, 0x81837585},
    {0x314b6ca5, 0xe4fdeebd, 0x9707ca55, 0x285bd82d, 0x38944ec5},
};

uint32_t hash(const uint8_t* data, unsigned size)
{
    uint32_t value = 2166136261u;
    for (unsigned i = 0; i < size; ++i)
        value = (value ^ data[i]) * 16777619u;
    return value;
}
}

int main()
{
    unsigned sample = 0;
    for (const unsigned width : {64u, 19u}) {
        for (const unsigned bpp : {1u, 2u, 4u}) {
            eastwood::Surface source(width, height, bpp * 8, eastwood::Palette(0));
            auto* pixels = static_cast<uint8_t*>(source);
            for (unsigned y = 0; y < height; ++y)
                for (unsigned x = 0; x < width; ++x)
                    for (unsigned c = 0; c < bpp; ++c)
                        pixels[y * source.pitch() + x * bpp + c] =
                            ((x + y) / 3 + (x / 12) * (y / 2)) % 7 + 17 * c;

            alignas(16) std::array<uint8_t, maxWidth * height * maxBpp + 4> directSrc{};
            alignas(16) std::array<uint8_t, maxOutput + 4> directDst{};
            for (unsigned i = 0; i < modes.size(); ++i) {
                const auto [scaler, sx, sy] = modes[i];
                const auto output = source.getScaled(scaler);
                if (output.width() != width * sx || output.height() != height * sy ||
                    output.bpp() != source.bpp() ||
                    hash(static_cast<uint8_t*>(output), output.size()) != expected[sample][i]) {
                    std::cerr << "Unexpected Scale2x-family output: " << width << '/' << bpp
                              << " at " << sx << 'x' << sy << '\n';
                    return 1;
                }

                // Cover guaranteed SIMD alignment and the scalar fallback for
                // addresses that are only aligned for their native pixel type.
                for (const unsigned offset : {0u, 4u}) {
                    std::copy_n(pixels, source.size(), directSrc.data() + offset);
                    eastwood::scale(scaler, directDst.data() + offset, output.pitch(),
                                    directSrc.data() + offset, source.pitch(), bpp, width, height);
                    if (hash(directDst.data() + offset, output.size()) != expected[sample][i]) {
                        std::cerr << "Scale2x SIMD/scalar parity failed at offset " << offset << '\n';
                        return 1;
                    }
                }
            }
            ++sample;
        }
    }

    eastwood::Surface tiny(2, 2, 8, eastwood::Palette{});
    auto* p = static_cast<uint8_t*>(tiny);
    p[0] = 9; p[1] = 4; p[2] = 4; p[3] = 9;
    auto doubled = tiny.getScaled(eastwood::Scale2X);
    constexpr std::array<uint8_t, 16> small{9, 9, 4, 4, 9, 4, 9, 4,
                                             4, 9, 4, 9, 4, 4, 9, 9};
    if (!doubled.palette() || !std::equal(small.begin(), small.end(), static_cast<uint8_t*>(doubled))) {
        std::cerr << "Unexpected Scale2x result for a 2x2 indexed image\n";
        return 1;
    }
}
