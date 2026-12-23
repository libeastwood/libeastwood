#ifndef EASTWOOD_GRAPHICS_DECODE_KERNELS_H
#define EASTWOOD_GRAPHICS_DECODE_KERNELS_H

#include "SimdDispatch.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace eastwood::graphics_decode {

inline void xorFillScalar(uint8_t* dst, std::size_t count, uint8_t value) noexcept
{
    for (std::size_t i = 0; i < count; ++i)
        dst[i] ^= value;
}

inline void xorCopyScalar(uint8_t* dst, const uint8_t* src, std::size_t count) noexcept
{
    // Forward order is observable if callers supply overlapping buffers.
    for (std::size_t i = 0; i < count; ++i)
        dst[i] ^= src[i];
}

// The original Format80 copy algorithm, including its historical forward
// source and zero-distance semantics.
inline void repeatScalar(uint8_t* output, std::size_t destination,
                         std::size_t source, std::size_t count) noexcept
{
    if (!count || destination == source)
        return;
    auto* dst = output + destination;
    const auto* src = output + source;
    if (source > destination) {
        std::memmove(dst, src, count);
        return;
    }
    const auto distance = destination - source;
    if (distance >= count) {
        std::memcpy(dst, src, count);
        return;
    }
    if (distance == 1) {
        std::memset(dst, *src, count);
        return;
    }
    if (count <= 16) {
        for (std::size_t i = 0; i < count; ++i)
            dst[i] = src[i];
        return;
    }
    std::memcpy(dst, src, distance);
    for (std::size_t copied = distance; copied < count;) {
        const auto chunk = std::min(copied, count - copied);
        std::memcpy(dst + copied, dst, chunk);
        copied += chunk;
    }
}

#ifdef EASTWOOD_SIMD_X86_TARGETS
__attribute__((target("avx2"), noinline))
static void xorFillAvx2(uint8_t* dst, std::size_t n, uint8_t value) noexcept
{
    const auto mask = _mm256_set1_epi8(static_cast<char>(value));
    for (; n >= 32; n -= 32, dst += 32) {
        const auto d = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(dst));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst), _mm256_xor_si256(d, mask));
    }
    xorFillScalar(dst,n,value);
}

__attribute__((target("avx2"), noinline))
static void xorCopyAvx2(uint8_t* dst, const uint8_t* src, std::size_t n) noexcept
{
    for (; n >= 32; n -= 32, dst += 32, src += 32) {
        const auto d = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(dst));
        const auto s = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst), _mm256_xor_si256(d,s));
    }
    xorCopyScalar(dst,src,n);
}

__attribute__((target("avx512f,avx512bw,avx2"), noinline))
static void xorFillAvx512(uint8_t* dst, std::size_t n, uint8_t value) noexcept
{
    const auto mask = _mm512_set1_epi8(static_cast<char>(value));
    for (; n >= 64; n -= 64, dst += 64)
        _mm512_storeu_si512(dst, _mm512_xor_si512(_mm512_loadu_si512(dst),mask));
    if (n) {
        const auto tail = (UINT64_C(1)<<n)-1;
        _mm512_mask_storeu_epi8(dst,tail,_mm512_xor_si512(_mm512_maskz_loadu_epi8(tail,dst),mask));
    }
}

__attribute__((target("avx512f,avx512bw,avx2"), noinline))
static void xorCopyAvx512(uint8_t* dst, const uint8_t* src, std::size_t n) noexcept
{
    for (; n >= 64; n -= 64, dst += 64, src += 64)
        _mm512_storeu_si512(dst,_mm512_xor_si512(_mm512_loadu_si512(dst),_mm512_loadu_si512(src)));
    if (n) {
        const auto tail = (UINT64_C(1)<<n)-1;
        const auto d = _mm512_maskz_loadu_epi8(tail,dst);
        const auto s = _mm512_maskz_loadu_epi8(tail,src);
        _mm512_mask_storeu_epi8(dst,tail,_mm512_xor_si512(d,s));
    }
}

// Precondition: period is 2, 4, 8, 16 or 32 and n >= 32.
__attribute__((target("avx2"), noinline))
static void repeatAvx2(uint8_t* dst, const uint8_t* src, std::size_t n,
                        std::size_t period) noexcept
{
    __m256i pattern;
    switch (period) {
    case 2: { int16_t x; std::memcpy(&x,src,2); pattern=_mm256_set1_epi16(x); break; }
    case 4: { int32_t x; std::memcpy(&x,src,4); pattern=_mm256_set1_epi32(x); break; }
    case 8: { int64_t x; std::memcpy(&x,src,8); pattern=_mm256_set1_epi64x(x); break; }
    case 16: pattern=_mm256_broadcastsi128_si256(_mm_loadu_si128(reinterpret_cast<const __m128i*>(src))); break;
    default: pattern=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(src)); break;
    }
    auto* first = dst;
    for (; n >= 32; n -= 32, dst += 32)
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst),pattern);
    // The first 32 bytes are initialized; period divides the vector width.
    if (n) std::memcpy(dst,first,n);
}

// Precondition: period is 2, 4, 8 or 16 and n >= 64.
__attribute__((target("avx512f,avx512bw"), noinline))
static void repeatAvx512(uint8_t* dst, const uint8_t* src, std::size_t n,
                          std::size_t period) noexcept
{
    __m512i pattern;
    switch (period) {
    case 2: { int16_t x; std::memcpy(&x,src,2); pattern=_mm512_set1_epi16(x); break; }
    case 4: { int32_t x; std::memcpy(&x,src,4); pattern=_mm512_set1_epi32(x); break; }
    case 8: { int64_t x; std::memcpy(&x,src,8); pattern=_mm512_set1_epi64(x); break; }
    default: pattern=_mm512_broadcast_i32x4(_mm_loadu_si128(reinterpret_cast<const __m128i*>(src))); break;
    }
    for (; n >= 64; n -= 64, dst += 64)
        _mm512_storeu_si512(dst,pattern);
    if (n) _mm512_mask_storeu_epi8(dst,(UINT64_C(1)<<n)-1,pattern);
}

static inline bool disjoint(const uint8_t* a, const uint8_t* b, std::size_t n) noexcept
{
    const auto x = reinterpret_cast<std::uintptr_t>(a);
    const auto y = reinterpret_cast<std::uintptr_t>(b);
    return (x > y ? x-y : y-x) >= n;
}
#endif

static inline void xorFill(uint8_t* dst, std::size_t n, uint8_t value) noexcept
{
    if (!value) return;
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (n >= 512) {
        const auto backend = simd::selectedBackend();
        if (backend == simd::Backend::avx512) return xorFillAvx512(dst,n,value);
        if (backend == simd::Backend::avx2) return xorFillAvx2(dst,n,value);
    }
#endif
    xorFillScalar(dst,n,value);
}

static inline void xorCopy(uint8_t* dst, const uint8_t* src, std::size_t n) noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (n >= 512 && disjoint(dst,src,n)) {
        const auto backend = simd::selectedBackend();
        if (backend == simd::Backend::avx512) return xorCopyAvx512(dst,src,n);
        if (backend == simd::Backend::avx2) return xorCopyAvx2(dst,src,n);
    }
#endif
    xorCopyScalar(dst,src,n);
}

static inline void repeat(uint8_t* output, std::size_t destination,
                          std::size_t source, std::size_t n) noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    // Large ranges already benefit from the tuned libc copy loop.
    if (destination > source && n >= 128 && n <= 2048) {
        const auto period = destination-source;
        if (period == 2 || period == 4 || period == 8 || period == 16 || period == 32) {
            const auto backend = simd::selectedBackend();
            if (backend == simd::Backend::avx512 && period <= 16)
                return repeatAvx512(output+destination,output+source,n,period);
            if (backend == simd::Backend::avx2 || backend == simd::Backend::avx512)
                return repeatAvx2(output+destination,output+source,n,period);
        }
    }
#endif
    repeatScalar(output,destination,source,n);
}

} // namespace eastwood::graphics_decode
#endif
