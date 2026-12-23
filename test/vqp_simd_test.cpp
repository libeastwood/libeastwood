#include "../src/VqpKernels.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>

using namespace eastwood::vqp;

[[noreturn]] static void fail(const char* label)
{
    std::cerr << "VQP SIMD mismatch: " << label << '\n';
    std::abort();
}

template<bool RedMean>
static void compare(const PaletteChannels& pal, int r, int g, int b)
{
    const uint8_t expected = bestScalar<RedMean>(pal, r, g, b);
    if (best<RedMean>(pal, r, g, b) != expected) fail("dispatch");
#ifdef EASTWOOD_PCM_STD_SIMD
    if (bestStandard<RedMean>(pal, r, g, b) != expected) fail("standard");
#endif
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (eastwood::simd::selectedBackend() == eastwood::simd::Backend::avx512 &&
        bestAvx512<RedMean>(pal, r, g, b) != expected) fail("AVX-512");
#endif
}

int main()
{
    std::mt19937 rng(20261221);
    PaletteChannels pal;

    for (unsigned pattern = 0; pattern < 12; ++pattern) {
        for (unsigned i = 0; i < paletteSize; ++i) {
            switch (pattern % 4) {
            case 0:
                pal.r[i] = pal.g[i] = pal.b[i] = static_cast<int>(i);
                break;
            case 1:
                pal.r[i] = pal.g[i] = pal.b[i] = 43; // all candidates tie
                break;
            case 2:
                pal.r[i] = static_cast<int>(rng() % 256);
                pal.g[i] = static_cast<int>(rng() % 256);
                pal.b[i] = static_cast<int>(rng() % 256);
                break;
            default:
                pal.r[i] = static_cast<int>(i & 1 ? 255 : 0);
                pal.g[i] = static_cast<int>(i & 2 ? 255 : 0);
                pal.b[i] = static_cast<int>(i & 4 ? 255 : 0);
            }
        }
        for (unsigned i = 0; i < 800; ++i) {
            const int r = static_cast<int>(rng() % 256);
            const int g = static_cast<int>(rng() % 256);
            const int b = static_cast<int>(rng() % 256);
            compare<false>(pal, r, g, b);
            compare<true>(pal, r, g, b);
        }
        for (const int e : {0, 1, 127, 128, 254, 255}) {
            compare<false>(pal, e, e, e);
            compare<true>(pal, e, e, e);
        }
    }
    static_assert(distance<false>(0, 0, 0, 255, 255, 255) == 3 * 65025);
    static_assert(distance<true>(0, 0, 0, 255, 255, 255) > 0);
    std::cout << "VQP parity: all cases passed; CPU dispatch="
              << static_cast<int>(eastwood::simd::selectedBackend()) << '\n';
}
