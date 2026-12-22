#include <eastwood/GraphicsCompression.h>
#include "../src/GraphicsScanKernels.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <random>
#include <span>
#include <stdexcept>
#include <vector>

using eastwood::graphics_scan::Backend;
namespace scan = eastwood::graphics_scan;

// Preserve an independent copy of the original Format40 scalar encoder:
// same packet choices and run limits, but no shared SIMD scan helpers.
static std::vector<uint8_t> reference40(std::span<const uint8_t> previous,
                                         std::span<const uint8_t> next)
{
    if (previous.size() != next.size())
        throw std::invalid_argument("Format40 requires equally sized frames");
    std::size_t end = next.size();
    while (end && previous[end - 1] == next[end - 1])
        --end;

    constexpr std::size_t shortCount = 0x7f;
    constexpr std::size_t maxSkip = 0x7fff;
    constexpr std::size_t maxRun = 0x3fff;
    constexpr std::size_t minRepeat = 4;
    std::vector<uint8_t> encoded;
    const auto extendedCommand = [&](std::size_t word) {
        encoded.push_back(0x80);
        encoded.push_back(static_cast<uint8_t>(word & 0xff));
        encoded.push_back(static_cast<uint8_t>(word >> 8));
    };
    const auto mask = [&](std::size_t pos) {
        return static_cast<uint8_t>(previous[pos] ^ next[pos]);
    };
    const auto startsRepeat = [&](std::size_t pos) {
        return end - pos >= minRepeat && mask(pos) == mask(pos + 1) &&
               mask(pos) == mask(pos + 2) && mask(pos) == mask(pos + 3);
    };

    for (std::size_t pos = 0; pos < end;) {
        const auto first = pos;
        const auto value = mask(pos);
        if (value == 0) {
            do {
                ++pos;
            } while (pos < end && pos - first < maxSkip && mask(pos) == 0);
            const auto count = pos - first;
            if (count <= shortCount)
                encoded.push_back(static_cast<uint8_t>(0x80 | count));
            else
                extendedCommand(count);
        } else if (startsRepeat(pos)) {
            pos += minRepeat;
            while (pos < end && pos - first < maxRun && mask(pos) == value)
                ++pos;
            const auto count = pos - first;
            if (count <= 0xff) {
                encoded.push_back(0);
                encoded.push_back(static_cast<uint8_t>(count));
            } else {
                extendedCommand(0xc000 | count);
            }
            encoded.push_back(value);
        } else {
            do {
                ++pos;
            } while (pos < end && pos - first < maxRun &&
                     mask(pos) && !startsRepeat(pos));
            const auto count = pos - first;
            if (count <= shortCount)
                encoded.push_back(static_cast<uint8_t>(count));
            else
                extendedCommand(0x8000 | count);
            for (std::size_t i = first; i < pos; ++i)
                encoded.push_back(mask(i));
        }
    }
    extendedCommand(0);
    return encoded;
}

static void require(bool test, const char* message)
{
    if (!test) {
        std::cerr << "Format40 SIMD mismatch: " << message << '\n';
        std::abort();
    }
}

static void checkScanKernels()
{
    std::mt19937 rng(20261221);
    for (std::size_t count = 0; count < 300; ++count)
        for (unsigned offset = 0; offset < 66; ++offset) {
            std::vector<uint8_t> a(count + offset + 1);
            std::vector<uint8_t> b(count + offset + 1);
            for (auto& byte : a)
                byte = static_cast<uint8_t>(rng());
            b = a;
            for (auto mismatch : {std::size_t{0}, count / 2, count ? count - 1 : 0}) {
                if (mismatch < count)
                    b[offset + mismatch] ^= 0xff;
                const auto expected = scan::differingPrefixScalar(
                    a.data() + offset, b.data() + offset, count);
                require(scan::differingPrefix(a.data() + offset, b.data() + offset,
                    count, scan::selectedBackend()) == expected, "suffix dispatch");
#ifdef EASTWOOD_SIMD_X86_TARGETS
                if (scan::selectedBackend() != Backend::scalar)
                    require(scan::differingPrefixAvx2(a.data() + offset,
                        b.data() + offset, count) == expected, "suffix AVX2");
                if (scan::selectedBackend() == Backend::avx512)
                    require(scan::differingPrefixAvx512(a.data() + offset,
                        b.data() + offset, count) == expected, "suffix AVX-512");
#endif
                if (mismatch < count)
                    b[offset + mismatch] ^= 0xff;
            }
            for (auto value : {uint8_t{0}, uint8_t{0x33}, uint8_t{0x80}, uint8_t{0xff}}) {
                for (std::size_t i = 0; i < count; ++i)
                    b[offset + i] = a[offset + i] ^ value;
                for (auto mismatch : {count, count / 2, std::size_t{0}}) {
                    if (mismatch < count)
                        b[offset + mismatch] ^= 1;
                    const auto expected = scan::xorPrefixScalar(
                        a.data() + offset, b.data() + offset, value, count);
                    require(scan::xorPrefix(a.data() + offset, b.data() + offset,
                        value, count, scan::selectedBackend()) == expected,
                        "XOR prefix dispatch");
#ifdef EASTWOOD_SIMD_X86_TARGETS
                    if (scan::selectedBackend() != Backend::scalar)
                        require(scan::xorPrefixAvx2(a.data() + offset, b.data() + offset,
                            value, count) == expected, "XOR prefix AVX2");
                    if (scan::selectedBackend() == Backend::avx512)
                        require(scan::xorPrefixAvx512(a.data() + offset, b.data() + offset,
                            value, count) == expected, "XOR prefix AVX-512");
#endif
                    if (mismatch < count)
                        b[offset + mismatch] ^= 1;
                }
            }
        }
}

// Check each scanner independently rather than relying on runtime dispatch.
// Compare every candidate against the exact scalar rules at both vector ends.
static void checkLiteralStop()
{
    std::mt19937 rng(20261221 + 40);
    std::size_t checks = 0;
    for (std::size_t size : std::array<std::size_t,35>{0,1,2,3,4,7,15,16,31,32,33,34,
                             35,36,62,63,64,65,66,67,68,95,96,97,127,128,
                             129,130,255,256,257,512,16382,16383,16384}) {
        for (unsigned offset : {0u,1u,7u,15u,31u,63u}) {
            std::vector<uint8_t> previous(size + offset + 8);
            std::vector<uint8_t> next(previous);
            for (auto& c : previous)
                c = static_cast<uint8_t>(rng());
            for (int mode = 0; mode < 9; ++mode) {
                next = previous;
                for (std::size_t i=0; i<size; ++i) {
                    uint8_t delta = 0x55;
                    if (mode == 0) delta = static_cast<uint8_t>((i * 17 + 1) % 251 + 1);
                    if (mode == 1) delta = static_cast<uint8_t>(rng() | 1);
                    if (mode == 2) delta = i == 31 ? 0 : static_cast<uint8_t>((i % 7) + 1);
                    if (mode == 3) delta = i == 32 ? 0 : static_cast<uint8_t>((i % 11) + 1);
                    if (mode == 4) delta = i == 63 ? 0 : static_cast<uint8_t>((i % 13) + 1);
                    if (mode == 5) delta = i == 64 ? 0 : static_cast<uint8_t>((i % 17) + 1);
                    if (mode == 6) delta = static_cast<uint8_t>((i % 3) + 1);
                    if (mode == 7) delta = static_cast<uint8_t>((i / 31) % 17 + 1);
                    if (mode == 8) delta = 0x5a;
                    next[offset + i] = previous[offset + i] ^ delta;
                }
                // Insert four-byte nonzero repeated XORs at every vector edge.
                if (mode >= 2 && mode <= 5 && size >= 4) {
                    const std::size_t run = std::min(size - 4, std::size_t(mode == 2 ? 29u :
                        mode == 3 ? 31u : mode == 4 ? 61u : 63u));
                    for (std::size_t j=run; j<run+4; ++j)
                        next[offset+j] = previous[offset+j] ^ 0x79;
                }
                const auto* a=previous.data()+offset;
                const auto* b=next.data()+offset;
                for (std::size_t budget : {size, std::min(size,std::size_t{31}),
                                           std::min(size,std::size_t{63}),
                                           std::min(size,std::size_t{128})}) {
                    const std::size_t expected = scan::literalStopScalar(a,b,budget,size);
                    require(scan::literalStop(a,b,budget,size,Backend::scalar)==expected,
                            "literal stop scalar");
#ifdef EASTWOOD_SIMD_X86_TARGETS
                    if (scan::selectedBackend()!=Backend::scalar) {
                        require(scan::literalStopAvx2(a,b,budget,size)==expected,
                                "literal stop AVX2");
                    }
                    if (scan::selectedBackend()==Backend::avx512) {
                        require(scan::literalStopAvx512(a,b,budget,size)==expected,
                                "literal stop AVX-512");
                    }
#endif
                    ++checks;
                }
            }
        }
    }
    std::cout << "Format40 literal scanner parity: " << checks << " cases passed\n";
}

static void checkFormat40()
{
    std::mt19937 rng(20261221);
    std::size_t checked = 0;
    for (std::size_t n = 0; n < 1800; ++n) {
        const auto length = n < 350 ? n : (n < 900 ? n * 3 : n * 11);
        std::vector<uint8_t> previous(length), next(length);
        for (auto& byte : previous)
            byte = static_cast<uint8_t>(rng());
        next = previous;
        const auto pattern = n % 8;
        if (pattern == 0) for (auto& byte : next) byte = static_cast<uint8_t>(rng());
        if (pattern == 1) for (std::size_t i = 0; i < length; i += 7) next[i] ^= 0x7f;
        if (pattern == 2) for (std::size_t i = 0; i < length / 2; ++i) next[i] ^= 0x33;
        if (pattern == 3) for (std::size_t i = length / 2; i < length; ++i)
            next[i] ^= static_cast<uint8_t>(i);
        if (pattern == 4 && length) next.back() ^= 0x80;
        if (pattern == 5 && length) next.front() ^= 0xff;
        if (pattern == 6) for (std::size_t i = 0; i < length; i += 8) next[i] ^= 0xa5;
        if (pattern == 7) for (auto& byte : next) byte ^= 0xcc;
        require(eastwood::encodeFormat40(previous, next) ==
                reference40(previous, next), "random/structured encoded stream");
        ++checked;
    }
    for (auto length : {std::size_t{32766}, std::size_t{32767},
                        std::size_t{32768}, std::size_t{65535},
                        std::size_t{65536}, std::size_t{262144}}) {
        std::vector<uint8_t> previous(length, 0x7e), next(previous);
        for (unsigned pattern = 0; pattern < 6; ++pattern) {
            next = previous;
            if (pattern == 0) next.front() ^= 1;
            if (pattern == 1) next.back() ^= 1;
            if (pattern == 2) for (auto& b : next) b ^= 0x5d;
            if (pattern == 3) for (std::size_t i = 0; i < length; i += 32) next[i] ^= 0xff;
            if (pattern == 4) for (std::size_t i = 0; i < length / 2; ++i) next[i] ^= 0x5d;
            if (pattern == 5) for (std::size_t i = length / 2; i < length; ++i) next[i] ^= 0x5d;
            require(eastwood::encodeFormat40(previous, next) ==
                    reference40(previous, next), "long run and boundary encoding");
            ++checked;
        }
    }
    try {
        const std::array<uint8_t, 1> single{42};
        (void)eastwood::encodeFormat40({}, single);
        require(false, "unequal-size exception missing");
    } catch (const std::invalid_argument&) {
        // Required behavior.
    }
    std::cout << "Format40 SIMD exact-parity cases: " << checked
              << "; backend=" << static_cast<int>(scan::selectedBackend()) << '\n';
}

int main()
{
    checkScanKernels();
    checkLiteralStop();
    checkFormat40();
}
