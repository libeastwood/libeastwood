#include <eastwood/Palette.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <span>
#include <vector>

namespace eastwood {
void superXbrScale2x(const uint8_t*, uint8_t*, int, int, bool, Palette&);
void superXbrScale2xScalarReference(const uint8_t*, uint8_t*, int, int, bool, Palette&);
}
using Fn = void (*)(const uint8_t*, uint8_t*, int, int, bool, eastwood::Palette&);

static void measure(const char* pattern, const char* name,
                    const std::vector<uint8_t>& input,
                    int width, int height, bool indexed,
                    eastwood::Palette& palette, Fn fn)
{
    constexpr int repeats = 5;
    std::vector<uint8_t> out(static_cast<std::size_t>(width) * height * 12);
    double ms = 0;
    uint64_t checksum = 0;
    fn(input.data(), out.data(), width, height, indexed, palette);
    for (int i = 0; i < repeats; ++i) {
        const auto start = std::chrono::steady_clock::now();
        fn(input.data(), out.data(), width, height, indexed, palette);
        std::atomic_signal_fence(std::memory_order_seq_cst);
        ms += std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        checksum += out[(i * 7919u) % out.size()];
    }
    std::printf("module=superxbr input=%s backend=%s indexed=%d size=%dx%d mean_ms=%.3f checksum=%llu\n",
        pattern, name, indexed, width, height, ms / repeats,
        static_cast<unsigned long long>(checksum));
}

int main()
{
    constexpr int width = 160, height = 100;
    eastwood::Palette palette(256);
    for (unsigned i = 0; i < 256; ++i)
        palette[static_cast<uint16_t>(i)] = {
            static_cast<uint8_t>(i * 37u),
            static_cast<uint8_t>(i * 89u),
            static_cast<uint8_t>(i * 51u), 0
        };
    std::mt19937 rng(20261221);
    for (bool indexed : {false, true})
        for (int mode = 0; mode < 4; ++mode) {
            const char* pattern = mode == 0 ? "uniform" :
                mode == 1 ? "tiles" : mode == 2 ? "random" : "stripes";
            std::vector<uint8_t> src(width * height * (indexed ? 1 : 3));
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    const auto index = static_cast<uint8_t>(
                        mode == 0 ? 37 : mode == 1 ? (x / 16 + y / 16) & 7 :
                        mode == 2 ? rng() & 255 : y / 8 & 7);
                    const auto at = static_cast<std::size_t>(y) * width + x;
                    if (indexed) src[at] = index;
                    else {
                        const auto color = palette[index];
                        src[3 * at] = color.r;
                        src[3 * at + 1] = color.g;
                        src[3 * at + 2] = color.b;
                    }
                }
            std::vector<uint8_t> scalar(width * height * 12), simd(scalar.size());
            eastwood::superXbrScale2xScalarReference(
                src.data(), scalar.data(), width, height, indexed, palette);
            eastwood::superXbrScale2x(
                src.data(), simd.data(), width, height, indexed, palette);
            if (scalar != simd) std::abort();
            measure(pattern, "original", src, width, height, indexed,
                    palette, eastwood::superXbrScale2xScalarReference);
            measure(pattern, "simd", src, width, height, indexed,
                    palette, eastwood::superXbrScale2x);
        }
}
