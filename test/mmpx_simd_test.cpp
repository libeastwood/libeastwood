#include <eastwood/Palette.h>
#include "../src/scaler/MmpxFlatKernels.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <random>
#include <vector>

namespace eastwood {
void mmpxScale2x(const uint8_t*, uint8_t*, int, int, const Palette&);
void mmpxScale2xScalarReference(const uint8_t*, uint8_t*, int, int, const Palette&);
}

static void fail(int width, int height, unsigned pattern, unsigned offset,
                 std::size_t at, unsigned expected, unsigned actual)
{
    std::cerr << "MMPX SIMD mismatch: width=" << width << " height=" << height
              << " pattern=" << pattern << " offset=" << offset
              << " byte=" << at << " expected=" << expected
              << " actual=" << actual << '\n';
    std::abort();
}

static void check(int width, int height, unsigned pattern, unsigned offset)
{
    std::mt19937 rng(20261221u + 1009u * pattern + 3u * width + 37u * height);
    eastwood::Palette palette(256);
    for (unsigned i = 0; i < 256; ++i) {
        palette[static_cast<uint16_t>(i)] = {
            static_cast<uint8_t>(rng()), static_cast<uint8_t>(rng()),
            static_cast<uint8_t>(rng()), 0
        };
    }
    const auto count = static_cast<std::size_t>(width) * height;
    std::vector<uint8_t> input(count + offset + 16, 0xB9);
    auto* pixels = input.data() + offset;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            uint8_t value = 0;
            switch (pattern) {
            case 0: value = 117; break; // Entire image uniform.
            case 1: value = static_cast<uint8_t>((x / 64) & 3); break;
            case 2: value = static_cast<uint8_t>((y / 4) & 15); break;
            case 3: value = static_cast<uint8_t>(((x / 8) ^ (y / 8)) & 3); break;
            case 4: value = static_cast<uint8_t>(rng()); break;
            case 5: value = static_cast<uint8_t>(x ^ (y * 7)); break;
            case 6: value = static_cast<uint8_t>((x + y) & 255); break;
            case 7:
                value = static_cast<uint8_t>(
                    x > 2 && x < width - 3 && y > 1 && y < height - 2
                        ? 97 : (rng() & 3));
                break;
            case 8:
                value = static_cast<uint8_t>((x / 3 + 17 * (y / 3)) & 255);
                break;
            case 9:
                value = static_cast<uint8_t>(
                    (x > y && x < width - y - 1) ? 0 : 255);
                break;
            case 10:
                value = static_cast<uint8_t>((x / 16 + y / 16) & 1 ? 0 : 255);
                break;
            default:
                value = static_cast<uint8_t>(rng() & 1);
                break;
            }
            pixels[static_cast<std::size_t>(y) * width + x] = value;
        }
    }
    const auto originalInput = input;
    const auto outputBytes = count * 4;
    const unsigned outOffset = (offset * 13) & 63;
    std::vector<uint8_t> reference(outputBytes + outOffset + 64, 0xA5);
    std::vector<uint8_t> actual(reference);
    eastwood::mmpxScale2xScalarReference(
        pixels, reference.data() + outOffset, width, height, palette);
    eastwood::mmpxScale2x(
        pixels, actual.data() + outOffset, width, height, palette);
    for (std::size_t i = 0; i < reference.size(); ++i) {
        if (actual[i] != reference[i])
            fail(width, height, pattern, offset, i,
                 static_cast<unsigned>(reference[i]),
                 static_cast<unsigned>(actual[i]));
    }
    if (input != originalInput)
        fail(width, height, pattern, offset, 0, 0, 1);
}

int main()
{
#ifdef EASTWOOD_MMPX_ARM64_NEON
    // Verify that the native ARM64 build actually exercises NEON rather
    // than silently comparing the original scalar path with itself.
    using eastwood::mmpx::FlatBackend;
    if (eastwood::mmpx::selectedFlatBackend() != FlatBackend::neon)
        std::abort();
    // Exact row-end boundaries: no allocation padding is needed because
    // the halo check is stricter than the NEON load's [x,x+block) range.
    std::array<uint8_t, 96> edgeAbove{}, edgeCenter{}, edgeBelow{};
    edgeAbove.fill(0x52);
    edgeCenter.fill(0x52);
    edgeBelow.fill(0x52);
    const auto edgeBlock = [&](int x) {
        return eastwood::mmpx::flatBlock(
            edgeAbove.data(), edgeCenter.data(), edgeBelow.data(),
            x, 96, 0x52, FlatBackend::neon);
    };
    if (edgeBlock(0) != 0 || edgeBlock(79) != 16 ||
        edgeBlock(80) != 8 || edgeBlock(88) != 0)
        std::abort();

    for (int x = 1; x <= 31; ++x) {
        std::array<uint8_t, 96> above{}, center{}, below{};
        above.fill(0x52);
        center.fill(0x52);
        below.fill(0x52);
        const auto good = [&] {
            return eastwood::mmpx::flatBlock(above.data(), center.data(),
                                            below.data(), x, 96, 0x52,
                                            FlatBackend::neon);
        };
        if (good() != 16) std::abort();
        for (int row = 0; row < 3; ++row) {
            auto* p = row == 0 ? above.data() :
                      row == 1 ? center.data() : below.data();
            for (int k = -1; k <= 16; ++k) {
                p[x + k] ^= 0xff;
                if (k < 8 && good() != 0)
                    std::abort();
                if (k >= 8 && good() == 16)
                    std::abort();
                p[x + k] ^= 0xff;
            }
        }
    }
#endif
    constexpr std::array widths{
        1, 2, 3, 7, 8, 9, 10, 11, 15, 16, 17, 18, 31, 32, 33, 34,
        63, 64, 65, 66, 100, 127, 128, 129, 130, 256, 320
    };
    constexpr std::array heights{1, 2, 3, 5, 17, 24};
    constexpr std::array offsets{0u, 1u, 7u, 31u, 63u};
    std::size_t checks = 0;
    for (int width : widths)
        for (int height : heights)
            for (unsigned pattern = 0; pattern < 12; ++pattern)
                for (auto offset : offsets) {
                    check(width, height, pattern, offset);
                    ++checks;
                }

    // Longer rows with flat regions spanning multiple 64-byte vectors.
    for (int width : {640, 1024})
        for (int height : {64, 128})
            for (unsigned pattern : {0u, 1u, 3u, 7u, 11u}) {
                check(width, height, pattern, 3u);
                ++checks;
            }
    std::cout << "MMPX bit-identical vs preserved scalar oracle: "
              << checks << " images passed\n";
}
