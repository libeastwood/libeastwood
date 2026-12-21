#include <eastwood/VqpFile.h>
#include <array>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <sstream>
#include <string>

using namespace eastwood;

// Independent reference: do not reuse SIMD or VqpKernels.h implementations.
static uint8_t reference(const Palette& palette, unsigned first, unsigned second, bool redMean)
{
    const auto a = palette[static_cast<uint16_t>(first)];
    const auto b = palette[static_cast<uint16_t>(second)];
    const int r = (int(a.r) + b.r) / 2;
    const int g = (int(a.g) + b.g) / 2;
    const int blue = (int(a.b) + b.b) / 2;
    int smallestDistance = (std::numeric_limits<int>::max)();
    uint8_t nearest = 0;
    for (unsigned i = 0; i < 256; ++i) {
        const auto c = palette[static_cast<uint16_t>(i)];
        const int dr = int(c.r) - r, dg = int(c.g) - g, db = int(c.b) - blue;
        const int mean = (r + c.r) / 2;
        const int distance = redMean
            ? (((512 + mean) * dr * dr) >> 8) + 4 * dg * dg + (((767 - mean) * db * db) >> 8)
            : dr * dr + dg * dg + db * db;
        if (distance < smallestDistance) {
            smallestDistance = distance;
            nearest = static_cast<uint8_t>(i);
            if (distance == 0) break;
        }
    }
    return nearest;
}

int main()
{
    std::string raw(256 * 256, '\0');
    raw[3 * 256 + 5] = 42;
    std::istringstream input(raw, std::ios::binary);
    const VqpFile loaded(input);
    if (loaded.size() != 1 || loaded.getAverage(3, 5) != 42) return 1;

    std::mt19937 rng(20261221);
    for (unsigned pattern = 0; pattern < 3; ++pattern) {
        Palette palette(256);
        for (unsigned i = 0; i < 256; ++i) {
            auto& c = palette[static_cast<uint16_t>(i)];
            if (pattern == 0) {
                c.r = c.g = c.b = 43; // same-distance ties
            } else if (pattern == 1) {
                c.r = c.g = c.b = static_cast<uint8_t>(i);
            } else {
                c.r = static_cast<uint8_t>(rng() % 256);
                c.g = static_cast<uint8_t>(rng() % 256);
                c.b = static_cast<uint8_t>(rng() % 256);
            }
            c.unused = 0;
        }

        const VqpFile rgb(palette, VqpColorMetric::Rgb);
        const VqpFile redmean(palette, VqpColorMetric::RedMean);
        if (rgb.size() != 1 || redmean.size() != 1) return 2;
        for (unsigned a = 0; a < 256; ++a) {
            for (unsigned b = 0; b <= a; ++b) {
                if (rgb.getAverage(static_cast<uint8_t>(a), static_cast<uint8_t>(b)) !=
                    reference(palette, a, b, false)) return 3;
                if (redmean.getAverage(static_cast<uint8_t>(a), static_cast<uint8_t>(b)) !=
                    reference(palette, a, b, true)) return 4;
            }
        }
    }
    std::cout << "VQP read/write and two-metric independent oracle parity passed\n";
}
