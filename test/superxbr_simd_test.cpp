#include <eastwood/Palette.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <random>
#include <vector>

namespace eastwood {
void superXbrScale2x(const uint8_t*, uint8_t*, int, int, bool, Palette&);
void superXbrScale2xScalarReference(const uint8_t*, uint8_t*, int, int, bool, Palette&);
}

static void check(int width, int height, bool indexed, unsigned pattern)
{
    std::mt19937 rng(20261221u + 71u * pattern + 31u * width + height);
    eastwood::Palette palette(256);
    for (unsigned i = 0; i < 256; ++i)
        palette[static_cast<uint16_t>(i)] = {
            static_cast<uint8_t>(rng()), static_cast<uint8_t>(rng()),
            static_cast<uint8_t>(rng()), 0
        };
    const std::size_t count = static_cast<std::size_t>(width) * height;
    std::vector<uint8_t> source(count * (indexed ? 1 : 3));
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            auto index = static_cast<uint8_t>(
                pattern == 0 ? 37 :
                pattern == 1 ? (x / 16 + y / 16) % 8 :
                pattern == 2 ? rng() & 255 :
                pattern == 3 ? (x / 4 ^ y / 4) & 15 :
                pattern == 4 ? (y / 8) & 7 :
                               (x > 2 && x < width - 3 ? 91 : rng() & 7));
            const auto at = static_cast<std::size_t>(y) * width + x;
            if (indexed) source[at] = index;
            else {
                const auto color = palette[index];
                source[3 * at] = color.r;
                source[3 * at + 1] = color.g;
                source[3 * at + 2] = color.b;
            }
        }
    const auto before = source;
    std::vector<uint8_t> original(count * 12 + 32, 0xA5);
    std::vector<uint8_t> optimized(original);
    eastwood::superXbrScale2xScalarReference(
        source.data(), original.data() + 3, width, height, indexed, palette);
    eastwood::superXbrScale2x(
        source.data(), optimized.data() + 3, width, height, indexed, palette);
    if (optimized != original || source != before) {
        std::cerr << "Super-xBR SIMD mismatch " << width << "x" << height
                  << " indexed=" << indexed << " pattern=" << pattern << '\n';
        std::abort();
    }
}

int main()
{
    std::size_t cases = 0;
    for (int width : {1, 2, 3, 7, 15, 16, 17, 18, 19, 31, 32, 33, 63, 64, 65, 128})
        for (int height : {1, 2, 3, 4, 8, 17})
            for (unsigned pattern = 0; pattern < 6; ++pattern)
                for (bool indexed : {false, true}) {
                    check(width, height, indexed, pattern);
                    ++cases;
                }
    for (int width : {160, 320})
        for (int height : {32, 64})
            for (unsigned pattern : {0u, 1u, 2u})
                for (bool indexed : {false, true}) {
                    check(width, height, indexed, pattern);
                    ++cases;
                }
    std::cout << "Super-xBR exact output parity: " << cases << " images\n";
}
