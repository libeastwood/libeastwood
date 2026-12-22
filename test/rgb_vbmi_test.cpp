#include "../src/RgbVbmiKernels.h"
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

int main()
{
#ifdef EASTWOOD_RGB_VBMI_X86
    if (!eastwood::rgb_vbmi::supported()) {
        std::puts("VBMI unavailable: scalar correctness remains covered by BMP tests");
        return 0;
    }
    std::size_t cases = 0;
    for (std::size_t pixels = 0; pixels <= 2048; ++pixels) {
        for (std::size_t offset = 0; offset < 4; ++offset) {
            std::vector<uint8_t> input(3 * pixels + offset + 8, 0xa5);
            for (std::size_t i = 0; i < 3 * pixels; ++i)
                input[offset + i] = static_cast<uint8_t>((i * 73 + pixels * 19) & 255);
            std::vector<char> scalar(3 * pixels + 16, static_cast<char>(0x5a));
            std::vector<char> simd = scalar;
            auto* out1 = scalar.data() + offset;
            auto* out2 = simd.data() + offset;
            eastwood::rgb_vbmi::scalar(out1, input.data() + offset, pixels);
            eastwood::rgb_vbmi::convert(out2, input.data() + offset, pixels);
            if (scalar != simd) {
                std::fprintf(stderr, "RGB/BGR mismatch: pixels=%zu offset=%zu\n", pixels, offset);
                return 1;
            }
            ++cases;
        }
    }
    std::printf("%zu RGB/BGR VBMI exact comparisons passed\n", cases);
#else
    std::puts("Portable build: VBMI unavailable");
#endif
    return 0;
}
