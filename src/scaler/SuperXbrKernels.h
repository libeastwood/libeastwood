#ifndef EASTWOOD_SUPERXBR_KERNELS_H
#define EASTWOOD_SUPERXBR_KERNELS_H

#include "../SimdDispatch.h"
#include <bit>
#include <cstdint>
#include <cstring>

#ifdef EASTWOOD_PCM_STD_SIMD
#include <simd>
#include <span>
#endif

namespace eastwood::superxbr {

// The reverse pass clamps each pixel to the range of itself, its left
// neighbour and the same pair one row above. Compare all four at matching
// byte positions. Only a contiguous suffix of complete RGB triples can be
// skipped. A difference in any channel ends the skip before that pixel.
#ifdef EASTWOOD_SIMD_X86_TARGETS
__attribute__((target("avx2"), noinline))
static int flatTail32(const uint8_t* end, const uint8_t* aboveEnd) noexcept
{
    const auto a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(end - 32));
    const auto b = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(end - 35));
    const auto c = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(aboveEnd - 32));
    const auto d = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(aboveEnd - 35));
    const auto same = _mm256_and_si256(_mm256_cmpeq_epi8(a, b),
        _mm256_and_si256(_mm256_cmpeq_epi8(a, c), _mm256_cmpeq_epi8(a, d)));
    const auto mask = static_cast<uint32_t>(_mm256_movemask_epi8(same));
    return std::countl_one(mask) / 3;
}

__attribute__((target("avx512f,avx512bw"), noinline))
static int flatTail64(const uint8_t* end, const uint8_t* aboveEnd) noexcept
{
    const auto a = _mm512_loadu_si512(end - 64);
    const auto b = _mm512_loadu_si512(end - 67);
    const auto c = _mm512_loadu_si512(aboveEnd - 64);
    const auto d = _mm512_loadu_si512(aboveEnd - 67);
    const auto mask = _mm512_cmpeq_epi8_mask(a, b) &
                      _mm512_cmpeq_epi8_mask(a, c) &
                      _mm512_cmpeq_epi8_mask(a, d);
    return std::countl_one(static_cast<uint64_t>(mask)) / 3;
}
#endif

// end and aboveEnd point just past column x. The shifted loads need one
// extra RGB pixel on the left. Reject a nonuniform first pixel cheaply.
static inline int flatTail(const uint8_t* end, const uint8_t* aboveEnd,
                           int rowBytes, simd::Backend backend) noexcept
{
    if (rowBytes < 6 || std::memcmp(end - 3, end - 6, 3) != 0 ||
        std::memcmp(end - 6, aboveEnd - 6, 6) != 0)
        return 0;
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (backend == simd::Backend::avx512 && rowBytes >= 67)
        return flatTail64(end, aboveEnd);
    if ((backend == simd::Backend::avx2 || backend == simd::Backend::avx512) &&
        rowBytes >= 35)
        return flatTail32(end, aboveEnd);
#endif
#ifdef EASTWOOD_PCM_STD_SIMD
    using V = std::simd::vec<uint8_t>;
    constexpr int count = V::size();
    if (backend == simd::Backend::standard && count >= 3 && rowBytes >= count + 3) {
        const auto load = [](const uint8_t* p) {
            return std::simd::unchecked_load<V>(std::span(p - V::size(), V::size()));
        };
        const auto a = load(end);
        if (std::simd::all_of((a == load(end - 3)) & (a == load(aboveEnd)) &
                              (a == load(aboveEnd - 3))))
            return count / 3;
    }
#endif
#if !defined(EASTWOOD_SIMD_X86_TARGETS) && !defined(EASTWOOD_PCM_STD_SIMD)
    (void)backend;
#endif
    return 1;
}

} // namespace eastwood::superxbr
#endif
