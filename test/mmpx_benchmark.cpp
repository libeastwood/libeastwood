// Standalone, opt-in MMPX benchmark. Measures the full scaler on synthetic
// indexed images, not actual frame rate in Doon Lunacy.
#include <eastwood/Palette.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

namespace eastwood {
void mmpxScale2x(const uint8_t*, uint8_t*, int, int, const Palette&);
void mmpxScale2xScalarReference(const uint8_t*, uint8_t*, int, int, const Palette&);
}

using Kernel = void (*)(const uint8_t*, uint8_t*, int, int, const eastwood::Palette&);

static void measure(const char* name, const char* pattern, Kernel run,
                    const std::vector<uint8_t>& src, int width, int height,
                    const eastwood::Palette& palette)
{
    std::vector<uint8_t> result(src.size() * 4);
    constexpr int warmups = 2, runs = 7;
    double total = 0.0;
    uint64_t checksum = 0;
    for (int iteration = -warmups; iteration < runs; ++iteration) {
        const auto start = std::chrono::steady_clock::now();
        run(src.data(), result.data(), width, height, palette);
        const auto elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        std::atomic_signal_fence(std::memory_order_seq_cst);
        if (iteration >= 0) {
            total += elapsed;
            checksum += result[(iteration * 7919u) % result.size()];
        }
    }
    std::printf("module=mmpx pattern=%s backend=%s dimensions=%dx%d mean_ms=%.3f checksum=%llu\n",
        pattern, name, width, height, total / runs,
        static_cast<unsigned long long>(checksum));
}

int main()
{
    eastwood::Palette palette(256);
    for (unsigned i = 0; i < 256; ++i)
        palette[static_cast<uint16_t>(i)] = {
            static_cast<uint8_t>(i * 37u),
            static_cast<uint8_t>(i * 89u),
            static_cast<uint8_t>(i * 51u), 0
        };
    constexpr int width = 640, height = 400;
    std::mt19937 rng(20261221);
    for (int mode = 0; mode < 4; ++mode) {
        std::vector<uint8_t> src(width * height);
        const char* pattern = mode == 0 ? "uniform" :
                              mode == 1 ? "tiles" :
                              mode == 2 ? "random" : "stripes";
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                auto& pixel = src[y * width + x];
                if (mode == 0) pixel = 78;
                else if (mode == 1) pixel = static_cast<uint8_t>((x / 16 + y / 16) & 7);
                else if (mode == 2) pixel = static_cast<uint8_t>(rng());
                else pixel = static_cast<uint8_t>((y / 8) & 7);
            }
        std::vector<uint8_t> scalar(src.size() * 4), simd(scalar.size());
        eastwood::mmpxScale2xScalarReference(src.data(), scalar.data(), width, height, palette);
        eastwood::mmpxScale2x(src.data(), simd.data(), width, height, palette);
        if (simd != scalar)
            return 2;
        measure("scalar", pattern, eastwood::mmpxScale2xScalarReference,
                src, width, height, palette);
        measure("dispatch", pattern, eastwood::mmpxScale2x,
                src, width, height, palette);
    }
}
