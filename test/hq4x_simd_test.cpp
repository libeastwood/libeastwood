#include <eastwood/Palette.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <random>
#include <vector>

namespace eastwood {
void hq4xScale(const uint8_t*, uint8_t*, int, int, bool, Palette&);
void hq4xScaleScalarReference(const uint8_t*, uint8_t*, int, int, bool, Palette&);
}

static void fail(int width, int height, bool indexed, unsigned pattern,
                 unsigned offset, std::size_t at, unsigned expected, unsigned actual)
{
    std::cerr << "HQ4x SIMD mismatch: width=" << width << " height=" << height
              << " indexed=" << indexed << " pattern=" << pattern
              << " offset=" << offset << " at=" << at
              << " expected=" << expected << " actual=" << actual << '\n';
    std::abort();
}

static void check(int width, int height, bool indexed, unsigned pattern, unsigned offset)
{
    std::mt19937 rng(20261221u + 17u * pattern + 7u * width + 29u * height);
    eastwood::Palette palette(256);
    for (unsigned i = 0; i < 256; ++i)
        palette[static_cast<uint16_t>(i)] = {
            static_cast<uint8_t>(rng()), static_cast<uint8_t>(rng()),
            static_cast<uint8_t>(rng()), 0
        };

    const auto count = static_cast<std::size_t>(width) * height;
    std::vector<uint8_t> src(count * (indexed ? 1 : 3) + offset + 32, 0x91);
    auto* pixels = src.data() + offset;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            uint8_t index = 0;
            switch (pattern) {
            case 0: index = 42; break;
            case 1: index = static_cast<uint8_t>(x / 16 & 15); break;
            case 2: index = static_cast<uint8_t>(y / 4 & 15); break;
            case 3: index = static_cast<uint8_t>(((x / 8) ^ (y / 8)) & 3); break;
            case 4: index = static_cast<uint8_t>(rng()); break;
            case 5: index = static_cast<uint8_t>(x + 7 * y); break;
            case 6: index = static_cast<uint8_t>(
                x > 2 && x < width - 3 && y > 1 && y < height - 2
                    ? 121 : rng() & 7);
                break;
            default: index = static_cast<uint8_t>((x / 3 + y / 3) & 1 ? 7 : 2); break;
            }
            const auto at = static_cast<std::size_t>(y) * width + x;
            if (indexed) {
                pixels[at] = index;
            } else {
                const auto color = palette[index];
                pixels[3 * at] = color.r;
                pixels[3 * at + 1] = color.g;
                pixels[3 * at + 2] = color.b;
            }
        }
    const auto before = src;
    const auto size = count * 16 * 3;
    const unsigned outputOffset = (offset * 17) & 63;
    std::vector<uint8_t> expected(size + outputOffset + 64, 0xA5), actual(expected);
    eastwood::hq4xScaleScalarReference(
        pixels, expected.data() + outputOffset, width, height, indexed, palette);
    eastwood::hq4xScale(
        pixels, actual.data() + outputOffset, width, height, indexed, palette);
    for (std::size_t i = 0; i < expected.size(); ++i)
        if (actual[i] != expected[i])
            fail(width, height, indexed, pattern, offset, i,
                 static_cast<unsigned>(expected[i]),
                 static_cast<unsigned>(actual[i]));
    if (before != src)
        fail(width, height, indexed, pattern, offset, 0, 0, 1);
}

int main()
{
    constexpr std::array widths{
        1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17,
        31, 32, 33, 63, 64, 65, 100, 128
    };
    constexpr std::array heights{1, 2, 3, 8, 17};
    constexpr std::array offsets{0u, 1u, 7u};
    std::size_t cases = 0;
    for (auto width : widths)
        for (auto height : heights)
            for (auto pattern = 0u; pattern < 8; ++pattern)
                for (auto offset : offsets)
                    for (bool indexed : {false, true}) {
                        check(width, height, indexed, pattern, offset);
                        ++cases;
                    }
    for (auto width : {256, 320})
        for (auto height : {32, 64})
            for (auto pattern : {0u, 3u, 4u, 6u})
                for (bool indexed : {false, true}) {
                    check(width, height, indexed, pattern, 3u);
                    ++cases;
                }
    std::cout << "HQ4x pixel-exact differential images passed: " << cases << '\n';
}
