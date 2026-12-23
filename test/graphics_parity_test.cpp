#include "graphics_reference.h"
#include "../src/GraphicsScanKernels.h"
#include "../src/scaler/SuperXbrKernels.h"
#include <eastwood/Exception.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>

namespace {

using Bytes = std::vector<uint8_t>;
using Backend = eastwood::simd::Backend;
using Scan = eastwood::graphics_scan::Backend;

[[noreturn]] void fail(const char* name, int n, int mode, int offset)
{
    std::fprintf(stderr, "%s mismatch, size=%d mode=%d offset=%d\n", name, n, mode, offset);
    std::abort();
}

void checkLiterals(Scan backend)
{
    // Every possible start (including the join of the two AVX2 masks),
    // a run one byte too short, and the final legal four-byte lookahead.
    for (int size : {1, 3, 4, 62, 63, 64, 65, 66, 67, 128})
        for (int start = 1; start <= size; ++start)
            for (int count : {3, 4}) {
                Bytes in(size);
                for (int i = 0; i < size; ++i)
                    in[i] = uint8_t(i);
                std::fill_n(in.data() + start, std::min(size - start, count), 245);
                const int want = count == 4 && size - start >= 4 ? std::min(start, 63)
                                                                : std::min(size, 63);
                if (eastwood::graphics_scan::literalLength(in.data(), in.size(), backend) !=
                    static_cast<std::size_t>(want))
                    fail("format80 literal", size, int(backend), start);
            }
}

void checkTails(Backend backend)
{
    for (int width = 1; width <= 48; ++width) {
        const int size = 3 * width;
        Bytes row(size), above(size);
        for (int i = 0; i < size; ++i)
            above[i] = row[i] = uint8_t(33 + (i % 3) * 81);
        // Change each component separately, on both rows. Include the case
        // without changes to prove nontrivial skips actually take place.
        for (int flip = -1; flip < 2 * size; ++flip) {
            auto& changed = flip < size ? row : above;
            if (flip >= 0)
                changed[flip % size] ^= 1;
            const int skip = eastwood::superxbr::flatTail(
                row.data() + size, above.data() + size, size, backend);
            int valid = 0;
            for (int p = size - 3; p >= 3; p -= 3) {
                if (!std::equal(row.begin() + p, row.begin() + p + 3, row.begin() + p - 3) ||
                    !std::equal(row.begin() + p - 3, row.begin() + p + 3, above.begin() + p - 3))
                    break;
                ++valid;
            }
            if (skip < 0 || skip > valid || (!skip && valid))
                fail("superxbr suffix", width, int(backend), flip);
            if (flip < 0 && width >= 24) {
                int expected = 1;
                if (backend == Backend::avx512) expected = 21;
                if (backend == Backend::avx2) expected = 10;
#ifdef EASTWOOD_PCM_STD_SIMD
                if (backend == Backend::standard && int(std::simd::vec<uint8_t>::size()) + 3 <= size)
                    expected = std::max(1, int(std::simd::vec<uint8_t>::size()) / 3);
#endif
                if (skip != expected)
                    fail("superxbr uniform", width, int(backend), skip);
            }
            if (flip >= 0)
                changed[flip % size] ^= 1;
        }
    }
}

void checkKernels()
{
    checkLiterals(Scan::scalar);
    checkTails(Backend::scalar);
    const auto selected = eastwood::simd::selectedBackend();
    std::puts("Checking scalar kernels");
    if (selected == Backend::avx512) {
        std::puts("Checking AVX-512 kernels");
        checkLiterals(Scan::avx512);
        checkTails(Backend::avx512);
    }
    if (selected == Backend::avx512 || selected == Backend::avx2) {
        std::puts("Checking AVX2 kernels");
        checkLiterals(Scan::avx2);
        checkTails(Backend::avx2);
    }
#ifdef EASTWOOD_PCM_STD_SIMD
    if (selected != Backend::scalar) {
        std::puts("Checking C++26 std::simd kernel");
        checkTails(Backend::standard);
    }
#endif
}

int checkFormat80()
{
    std::mt19937 rng(20261221);
    int cases = 0;
    const auto check = [&](const Bytes& input, int mode) {
        const auto before = input;
        const auto expected = eastwood::encodeFormat80ScalarReference(input);
        const auto actual = eastwood::encodeFormat80(input);
        if (actual != expected || input != before)
            fail("format80 stream", int(input.size()), mode, cases);
        ++cases;
    };
    for (int n : {0, 1, 2, 3, 4, 5, 14, 15, 16, 17, 18, 19, 20, 21, 31, 32, 33,
                  62, 63, 64, 65, 66, 67, 127, 128, 129, 4094, 4095, 4096, 4097,
                  65534, 65535, 65536, 65537, 131079}) {
        for (int mode = 0; mode < 6; ++mode) {
            Bytes data(n);
            for (int i = 0; i < n; ++i)
                data[i] = mode == 0 ? 42 : mode == 1 ? i % 5 :
                          mode == 2 ? uint8_t(rng()) : mode == 3 ? uint8_t(rng() & 7) :
                          mode == 4 ? uint8_t(i / 20) : uint8_t((i / 16 + i / 320) % 8);
            check(data, mode);
        }
        // Keep the dictionary active even when a single fill is tiny on
        // the wire. Revisit the same bucket after the run and ring wrap.
        Bytes data(96);
        for (auto& b : data) b = uint8_t(rng());
        data.insert(data.end(), n, 253);
        data.insert(data.end(), {1, 2, 3, 4, 253, 253, 253, 5, 6, 7});
        const auto copy = data;
        data.insert(data.end(), copy.begin(), copy.end());
        check(data, 6);
    }
    for (int trial = 0; trial < 250; ++trial) {
        Bytes data;
        for (int i = 0; i < 32; ++i) {
            const auto value = uint8_t(rng() % 8);
            data.insert(data.end(), 1 + rng() % 96, value);
            for (int j = int(rng() % 32); j > 0; --j)
                data.push_back(uint8_t(rng()));
        }
        check(data, 7);
    }
    return cases;
}

int checkSuperXbr()
{
    eastwood::Palette palette(256);
    for (unsigned i = 0; i < 256; ++i)
        palette[i] = {uint8_t(37*i), uint8_t(89*i), uint8_t(51*i), 0};
    palette[255] = palette[0];
    std::mt19937 rng(20261221);
    int cases = 0;
    for (int w : {1, 2, 3, 5, 6, 7, 10, 11, 12, 13, 16, 21, 22, 23, 32, 33, 65, 129})
        for (int h : {1, 2, 3, 7, 16})
            for (int mode = 0; mode < 8; ++mode)
                for (bool indexed : {false, true}) {
                    const int offset = (w + h + mode) % 7;
                    Bytes input(offset + w * h * (indexed ? 1 : 3));
                    for (int y = 0; y < h; ++y)
                        for (int x = 0; x < w; ++x) {
                            const int at = x + y * w;
                            const auto index = uint8_t(mode == 0 ? 73 : mode == 1 ? rng() :
                                mode == 2 ? (x / 16 ^ y / 4) : mode == 3 ? (x == w - 2 && y == h / 2) :
                                mode == 4 ? (x >= y) : mode == 5 ? (at & 1) * 255 :
                                mode == 6 ? (rng() & 3) : y / 2);
                            if (indexed) {
                                input[offset + at] = index;
                            } else {
                                const auto& c = palette[index];
                                auto* p = input.data() + offset + 3 * at;
                                p[0] = c.r;
                                p[1] = mode == 1 ? uint8_t(rng()) : c.g;
                                p[2] = mode == 1 ? uint8_t(rng()) : c.b;
                            }
                        }
                    const auto original = input;
                    Bytes expected(12 * w * h + offset + 32, 0xab), actual(expected);
                    eastwood::superXbrScale2xReference(input.data() + offset, expected.data() + offset,
                                                       w, h, indexed, palette);
                    eastwood::superXbrScale2x(input.data() + offset, actual.data() + offset,
                                              w, h, indexed, palette);
                    if (actual != expected || input != original)
                        fail("superxbr pixels", w, mode, cases);
                    ++cases;
                }

    // A skipped neighbourhood must never hide an invalid palette index.
    eastwood::Palette missing(1);
    Bytes invalid(256), out(12 * invalid.size());
    invalid.back() = 1;
    try {
        eastwood::superXbrScale2x(invalid.data(), out.data(), 64, 4, true, missing);
    } catch (const eastwood::Exception& e) {
        if (e.getLocation() == "superXbrScale2x") return cases;
    }
    fail("missing palette entry", 64, 0, 0);
}

} // namespace

int main()
{
    checkKernels();
    const auto streams = checkFormat80();
    const auto images = checkSuperXbr();
    std::printf("Exact reference parity for %d Format80 streams and %d Super-xBR images\n",
                streams, images);
}
