// Optional full-scaler microbenchmark for flat and detailed HQ4x frames.
// The baseline is the original FFmpeg-derived implementation in this tree.
#include <eastwood/Palette.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

namespace eastwood {
void hq4xScale(const uint8_t*, uint8_t*, int, int, bool, Palette&);
void hq4xScaleScalarReference(const uint8_t*, uint8_t*, int, int, bool, Palette&);
}
using Kernel = void (*)(const uint8_t*, uint8_t*, int, int, bool, eastwood::Palette&);

static void measure(const char* backend, const char* pattern, bool indexed,
                    Kernel run, const std::vector<uint8_t>& src,
                    int width, int height, eastwood::Palette& palette)
{
    constexpr int warmups = 1, repeats = 5;
    std::vector<uint8_t> out(static_cast<std::size_t>(width) * height * 48);
    double total = 0;
    uint64_t checksum = 0;
    for (int i = -warmups; i < repeats; ++i) {
        const auto start = std::chrono::steady_clock::now();
        run(src.data(), out.data(), width, height, indexed, palette);
        std::atomic_signal_fence(std::memory_order_seq_cst);
        const auto elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        if (i >= 0) {
            total += elapsed;
            checksum += out[(i * 104729u) % out.size()];
        }
    }
    std::printf("module=hq4x backend=%s indexed=%d pattern=%s size=%dx%d mean_ms=%.3f checksum=%llu\n",
        backend, indexed, pattern, width, height, total / repeats,
        static_cast<unsigned long long>(checksum));
}

int main()
{
    constexpr int width = 160, height = 100;
    eastwood::Palette palette(256);
    std::mt19937 rng(20261221);
    for (unsigned i = 0; i < 256; ++i)
        palette[static_cast<uint16_t>(i)] = {
            static_cast<uint8_t>(i * 37u),
            static_cast<uint8_t>(i * 89u),
            static_cast<uint8_t>(i * 51u), 0
        };

    for (bool indexed : {false, true}) {
        for (int mode = 0; mode < 4; ++mode) {
            const char* pattern = mode == 0 ? "uniform" :
                mode == 1 ? "tiles" : mode == 2 ? "noise" : "stripes";
            std::vector<uint8_t> input(static_cast<std::size_t>(width) * height *
                                       (indexed ? 1 : 3));
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    const auto i = static_cast<std::size_t>(y) * width + x;
                    const auto index = static_cast<uint8_t>(
                        mode == 0 ? 42 : mode == 1 ? (x / 16 + y / 16) & 7 :
                        mode == 2 ? rng() & 255 : (y / 8) & 15);
                    if (indexed)
                        input[i] = index;
                    else {
                        const auto color = palette[index];
                        input[3 * i] = color.r;
                        input[3 * i + 1] = color.g;
                        input[3 * i + 2] = color.b;
                    }
                }
            std::vector<uint8_t> expected(width * height * 48), actual(expected.size());
            eastwood::hq4xScaleScalarReference(
                input.data(), expected.data(), width, height, indexed, palette);
            eastwood::hq4xScale(
                input.data(), actual.data(), width, height, indexed, palette);
            if (actual != expected) return 2;
            measure("scalar", pattern, indexed, eastwood::hq4xScaleScalarReference,
                    input, width, height, palette);
            measure("dispatch", pattern, indexed, eastwood::hq4xScale,
                    input, width, height, palette);
        }
    }
}
