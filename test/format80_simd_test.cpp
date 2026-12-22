#include <eastwood/GraphicsCompression.h>
#include "../src/Format80RunKernels.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <random>
#include <span>
#include <vector>

namespace eastwood {
std::vector<uint8_t> encodeFormat80ScalarReference(std::span<const uint8_t>);
std::vector<uint8_t> encodeFormat80Unpruned(std::span<const uint8_t>);
}

static void require(bool yes, const char* what)
{
    if (!yes) {
        std::cerr << "Format80 SIMD parity failure: " << what << '\n';
        std::abort();
    }
}

static void runOne(const std::vector<uint8_t>& src)
{
    const auto actual = eastwood::encodeFormat80(src);
    const auto expected = eastwood::encodeFormat80ScalarReference(src);
    require(actual == expected, "full compressed byte stream");
    require(actual == eastwood::encodeFormat80Unpruned(src),
            "byte stream versus immediately preceding master");
}

int main()
{
    namespace kernels = eastwood::format80;
    namespace scan = eastwood::graphics_scan;
    std::mt19937 rng(20261221);
    std::size_t compared = 0;
    const auto backend = scan::selectedBackend();

    // Every length across vector boundaries, with all possible mismatch
    // offsets: unaligned reads and zero-length buffers must be safe.
    for (std::size_t n = 0; n < 257; ++n) {
        for (unsigned offset = 0; offset < 16; ++offset) {
            std::vector<uint8_t> buf(n + offset + 1, 0x57);
            auto* p = buf.data() + offset;
            for (std::size_t i = 0; i < n; ++i)
                p[i] = 0x57;
            for (std::size_t mismatch = 0; mismatch <= n; ++mismatch) {
                if (mismatch < n) p[mismatch] ^= 1;
                const auto exp = kernels::equalPrefixScalar(p, n, 0x57);
                require(kernels::equalPrefix(p, n, 0x57, backend) == exp,
                        "dispatch byte prefix");
#ifdef EASTWOOD_PCM_X86_TARGETS
                if (backend != scan::Backend::scalar && n >= 32)
                    require(kernels::equalPrefixAvx2(p, n, 0x57) == exp, "AVX2");
                if (backend == scan::Backend::avx512 && n >= 64)
                    require(kernels::equalPrefixAvx512(p, n, 0x57) == exp, "AVX512BW");
#endif
                if (mismatch < n) p[mismatch] ^= 1;
            }
        }
    }

    for (unsigned n = 0; n < 1000; ++n) {
        const std::size_t size = n < 200 ? n : (n < 700 ? n * 2 : n * 6);
        std::vector<uint8_t> input(size);
        const unsigned pattern = n % 8;
        for (std::size_t i = 0; i < input.size(); ++i) {
            switch (pattern) {
            case 0: input[i] = 0; break;
            case 1: input[i] = static_cast<uint8_t>(i / 16); break;
            case 2: input[i] = static_cast<uint8_t>(rng()); break;
            case 3: input[i] = static_cast<uint8_t>(i % 7); break;
            case 4: input[i] = static_cast<uint8_t>((i / 4) & 255); break;
            case 5: input[i] = static_cast<uint8_t>((i / 65) & 255); break;
            case 6: input[i] = static_cast<uint8_t>((i / 4096) & 255); break;
            default: input[i] = static_cast<uint8_t>(i & 255); break;
            }
        }
        runOne(input);
        ++compared;
    }
    for (std::size_t length : {std::size_t{4095}, std::size_t{4096},
                               std::size_t{16383}, std::size_t{16384},
                               std::size_t{65535}, std::size_t{65536},
                               std::size_t{131071}}) {
        for (unsigned pattern = 0; pattern < 4; ++pattern) {
            std::vector<uint8_t> input(length);
            for (std::size_t i = 0; i < length; ++i) {
                input[i] = pattern == 0 ? 0x37 :
                           pattern == 1 ? static_cast<uint8_t>((i / 8192) & 255) :
                           pattern == 2 ? static_cast<uint8_t>(i % 5) :
                                          static_cast<uint8_t>(rng());
            }
            runOne(input);
            ++compared;
        }
    }
    // Deliberately exercise hash collisions, short backward matches,
    // absolute-offset candidates and strict first-winner saving ties.
    // The reference uses the original unpruned 16-probe search.
    for (unsigned seed = 0; seed < 96; ++seed) {
        std::mt19937 adversarial(0x80c0ffeeu + seed);
        const std::size_t size = seed < 64 ? 4096 : 70000;
        std::vector<uint8_t> input(size);
        for (std::size_t i = 0; i < size; ++i) {
            // Only 32 possible 3-byte keys, making chained collisions
            // and overwritten history entries common.
            const unsigned value = adversarial() & 31u;
            if (seed % 4 == 0)
                input[i] = static_cast<uint8_t>(value);
            else if (seed % 4 == 1)
                input[i] = static_cast<uint8_t>((i / 8 + value) & 31);
            else if (seed % 4 == 2)
                input[i] = static_cast<uint8_t>(i % 17);
            else
                input[i] = static_cast<uint8_t>((i % 127) ^ (value & 3));
        }
        runOne(input);
        ++compared;
    }
    std::cout << "Format80 full byte-stream parity: " << compared
              << " cases, backend=" << static_cast<int>(backend) << '\n';
}
