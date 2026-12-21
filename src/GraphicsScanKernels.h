#ifndef EASTWOOD_GRAPHICS_SCAN_KERNELS_H
#define EASTWOOD_GRAPHICS_SCAN_KERNELS_H

#include "PcmKernels.h" // Shared OS-aware runtime dispatch, optionally DrakXtools/cpuinfo.
#include <bit>
#include <cstddef>
#include <cstdint>

namespace eastwood::graphics_scan {

enum class Backend { scalar, avx2, avx512 };

inline Backend selectedBackend() noexcept
{
#ifdef EASTWOOD_PCM_X86_TARGETS
    switch (pcm::selectedBackend()) {
    case pcm::Backend::avx512: return Backend::avx512;
    case pcm::Backend::avx2: return Backend::avx2;
    default: break;
    }
#endif
    return Backend::scalar;
}

// Return the index just after the final difference. For identical inputs,
// return zero so Format40 writes only its required three-byte terminator.
inline std::size_t differingPrefixScalar(const uint8_t* previous,
                                         const uint8_t* next, std::size_t end) noexcept
{
    while (end && previous[end - 1] == next[end - 1])
        --end;
    return end;
}

// Count adjacent bytes whose XOR equals delta. No vector load extends beyond
// count; Format40 run limits and encoding decisions stay in GraphicsCompression.
inline std::size_t xorPrefixScalar(const uint8_t* previous, const uint8_t* next,
                                   uint8_t delta, std::size_t count) noexcept
{
    std::size_t matched = 0;
    while (matched < count && (previous[matched] ^ next[matched]) == delta)
        ++matched;
    return matched;
}

#ifdef EASTWOOD_PCM_X86_TARGETS
__attribute__((target("avx2"), noinline))
static std::size_t differingPrefixAvx2(const uint8_t* previous,
                                       const uint8_t* next, std::size_t end) noexcept
{
    while (end >= 32) {
        const auto offset = end - 32;
        const auto a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(previous + offset));
        const auto b = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(next + offset));
        const auto match = static_cast<uint32_t>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(a, b)));
        if (match != UINT32_MAX)
            return end - static_cast<std::size_t>(std::countl_zero(static_cast<uint32_t>(~match)));
        end -= 32;
    }
    return differingPrefixScalar(previous, next, end);
}

__attribute__((target("avx2"), noinline))
static std::size_t xorPrefixAvx2(const uint8_t* previous, const uint8_t* next,
                                 uint8_t delta, std::size_t count) noexcept
{
    std::size_t matched = 0;
    const auto expected = _mm256_set1_epi8(static_cast<char>(delta));
    while (count - matched >= 32) {
        const auto a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(previous + matched));
        const auto b = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(next + matched));
        const auto match = static_cast<uint32_t>(_mm256_movemask_epi8(
            _mm256_cmpeq_epi8(_mm256_xor_si256(a, b), expected)));
        if (match != UINT32_MAX)
            return matched + static_cast<std::size_t>(std::countr_one(match));
        matched += 32;
    }
    return matched + xorPrefixScalar(previous + matched, next + matched,
                                     delta, count - matched);
}

__attribute__((target("avx512f,avx512bw"), noinline))
static std::size_t differingPrefixAvx512(const uint8_t* previous,
                                         const uint8_t* next, std::size_t end) noexcept
{
    while (end >= 64) {
        const auto offset = end - 64;
        const auto a = _mm512_loadu_si512(previous + offset);
        const auto b = _mm512_loadu_si512(next + offset);
        const auto match = static_cast<uint64_t>(_mm512_cmpeq_epi8_mask(a, b));
        if (match != UINT64_MAX)
            return end - static_cast<std::size_t>(std::countl_zero(static_cast<uint64_t>(~match)));
        end -= 64;
    }
    return differingPrefixAvx2(previous, next, end);
}

__attribute__((target("avx512f,avx512bw"), noinline))
static std::size_t xorPrefixAvx512(const uint8_t* previous, const uint8_t* next,
                                   uint8_t delta, std::size_t count) noexcept
{
    std::size_t matched = 0;
    const auto expected = _mm512_set1_epi8(static_cast<char>(delta));
    while (count - matched >= 64) {
        const auto a = _mm512_loadu_si512(previous + matched);
        const auto b = _mm512_loadu_si512(next + matched);
        const auto match = static_cast<uint64_t>(_mm512_cmpeq_epi8_mask(
            _mm512_xor_si512(a, b), expected));
        if (match != UINT64_MAX)
            return matched + static_cast<std::size_t>(std::countr_one(match));
        matched += 64;
    }
    return matched + xorPrefixAvx2(previous + matched, next + matched,
                                   delta, count - matched);
}

// Bits i..i+2 are set together exactly when bytes i..i+3 form a fill.
// Joining the masks before testing triples covers the AVX2 lane boundary.
__attribute__((target("avx2"), noinline))
static uint64_t adjacentMaskAvx2(const uint8_t* p) noexcept
{
    const auto a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
    const auto b = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 1));
    const auto c = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 32));
    const auto d = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 33));
    const auto low = static_cast<uint32_t>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(a, b)));
    const auto high = static_cast<uint32_t>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(c, d)));
    return low | (uint64_t{high} << 32);
}

__attribute__((target("avx512f,avx512bw"), noinline))
static uint64_t adjacentMaskAvx512(const uint8_t* p) noexcept
{
    return _mm512_cmpeq_epi8_mask(_mm512_loadu_si512(p), _mm512_loadu_si512(p + 1));
}
#endif

// The first literal byte is known. With 65 bytes after it, a single
// 64-bit mask tests all 62 remaining starts in a Format80 literal block.
static inline std::size_t literalLength(const uint8_t* p, std::size_t remaining,
                                        Backend backend) noexcept
{
    constexpr std::size_t limit = 63;
#ifdef EASTWOOD_PCM_X86_TARGETS
    if (remaining >= 66 && backend != Backend::scalar) {
        const auto mask = backend == Backend::avx512 ? adjacentMaskAvx512(p + 1)
                                                     : adjacentMaskAvx2(p + 1);
        const auto starts = mask & (mask >> 1) & (mask >> 2);
        return starts ? 1 + std::countr_zero(starts) : limit;
    }
#else
    (void)backend;
#endif
    std::size_t length = 1;
    while (length < limit && length < remaining) {
        if (remaining - length >= 4 && p[length] == p[length + 1] &&
            p[length] == p[length + 2] && p[length] == p[length + 3])
            break;
        ++length;
    }
    return length;
}

inline std::size_t differingPrefix(const uint8_t* previous, const uint8_t* next,
                                   std::size_t end, Backend backend) noexcept
{
    // High-entropy frames often differ in the last byte: avoid loading a
    // vector if a single scalar comparison already determines the answer.
    if (!end || previous[end - 1] != next[end - 1])
        return end;
#ifdef EASTWOOD_PCM_X86_TARGETS
    if (backend == Backend::avx512 && end >= 64)
        return differingPrefixAvx512(previous, next, end);
    if (backend != Backend::scalar && end >= 32)
        return differingPrefixAvx2(previous, next, end);
#else
    (void)backend;
#endif
    return differingPrefixScalar(previous, next, end);
}

inline std::size_t xorPrefix(const uint8_t* previous, const uint8_t* next,
                             uint8_t delta, std::size_t count, Backend backend) noexcept
{
    // Format40's *maximum* run can be long even when the *actual* XOR run
    // ends immediately. A four-byte scalar probe avoids a full AVX-512
    // load for these common short runs in noisy graphics.
    const auto probe = count < 4 ? count : std::size_t{4};
    const auto prefix = xorPrefixScalar(previous, next, delta, probe);
    if (prefix != probe || prefix == count)
        return prefix;
#ifdef EASTWOOD_PCM_X86_TARGETS
    if (backend == Backend::avx512 && count - prefix >= 64)
        return prefix + xorPrefixAvx512(previous + prefix, next + prefix,
                                       delta, count - prefix);
    if (backend != Backend::scalar && count - prefix >= 32)
        return prefix + xorPrefixAvx2(previous + prefix, next + prefix,
                                     delta, count - prefix);
#else
    (void)backend;
#endif
    return prefix + xorPrefixScalar(previous + prefix, next + prefix,
                                    delta, count - prefix);
}

} // namespace eastwood::graphics_scan
#endif
