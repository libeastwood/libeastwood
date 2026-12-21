// Opt-in whole-operation timings. Validate output before recording paired samples.
#include "graphics_reference.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <random>

namespace {

template<class Before, class After>
bool measure(const char* name, const char* pattern, int batch, Before before, After after)
{
    if (before() != after()) {
        std::fprintf(stderr, "%s %s output mismatch\n", name, pattern);
        return false;
    }
    using Clock = std::chrono::steady_clock;
    constexpr int runs = 9;
    std::array<double, runs> a{}, b{};
    unsigned checksum = 0;
    unsigned sample = 0;
    const auto time = [&](auto& run) {
        const auto start = Clock::now();
        for (int i = 0; i < batch; ++i) {
            const auto& bytes = run();
            checksum += bytes[(++sample * 7919u) % bytes.size()];
        }
        return std::chrono::duration<double, std::micro>(Clock::now() - start).count() / batch;
    };
    for (int i = 0; i < runs; ++i) {
        if (i % 2 == 0) {
            a[i] = time(before);
            b[i] = time(after);
        } else {
            b[i] = time(after);
            a[i] = time(before);
        }
    }
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    const auto oldUs = a[runs / 2], newUs = b[runs / 2];
    std::printf("%-16s %-10s %9.2f %9.2f %6.2fx  %u\n",
                name, pattern, oldUs, newUs, oldUs / newUs, checksum);
    return true;
}

} // namespace

int main()
{
    constexpr int width = 320, height = 200;
    eastwood::Palette palette(256);
    for (unsigned i = 0; i < 256; ++i)
        palette[i] = {uint8_t(37*i), uint8_t(89*i), uint8_t(51*i), 0};
    std::mt19937 rng(20261221);
    std::puts("320x200 synthetic inputs, median microseconds per operation (9 alternating pairs)");
    std::puts("operation        pattern    reference  current   ratio   checksum");
    for (const int mode : {0, 1, 2, 3, 4}) {
        constexpr const char* patterns[]{"uniform", "tiles16", "stripes", "noise", "rows"};
        std::vector<uint8_t> input(width * height);
        std::vector<uint8_t> rgb(input.size() * 3);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                const auto i = y * width + x;
                input[i] = mode == 0 ? 78 : mode == 1 ? (x / 16 + y / 16) & 7 :
                           mode == 2 ? (y / 8) & 7 : mode == 3 ? uint8_t(rng()) : uint8_t(x);
                const auto& c = palette[input[i]];
                rgb[3*i] = c.r;
                rgb[3*i+1] = c.g;
                rgb[3*i+2] = c.b;
            }

        if (!measure("format80", patterns[mode], mode == 3 ? 2 : 16,
                     [&] { return eastwood::encodeFormat80Reference(input); },
                     [&] { return eastwood::encodeFormat80(input); }))
            return 1;

        for (bool indexed : {true, false}) {
            const auto* src = indexed ? input.data() : rgb.data();
            std::vector<uint8_t> oldOutput(12 * input.size()), newOutput(oldOutput.size());
            if (!measure(indexed ? "superxbr-index" : "superxbr-rgb", patterns[mode], 1,
                [&]() -> const auto& {
                    eastwood::superXbrScale2xReference(src, oldOutput.data(), width, height, indexed, palette);
                    return oldOutput;
                }, [&]() -> const auto& {
                    eastwood::superXbrScale2x(src, newOutput.data(), width, height, indexed, palette);
                    return newOutput;
                }))
                return 1;
        }
    }
}
