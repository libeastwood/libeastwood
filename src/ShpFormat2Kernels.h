#ifndef EASTWOOD_SHP_FORMAT2_KERNELS_H
#define EASTWOOD_SHP_FORMAT2_KERNELS_H

#include "SimdDispatch.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>

namespace eastwood::shp_format2 {

enum class Result { ok, literalOverflow, truncatedRun, runOverflow };

// Copy up to, but not including, the first zero byte. The caller bounds
// count by BOTH input and output capacity.
inline std::size_t copyScalar(uint8_t* dst, const uint8_t* src,
                              std::size_t count) noexcept
{
    std::size_t i = 0;
    for (; i < count && src[i]; ++i)
        dst[i] = src[i];
    return i;
}

#ifdef EASTWOOD_SIMD_X86_TARGETS
__attribute__((target("avx2"), noinline))
static std::size_t copyAvx2(uint8_t* dst, const uint8_t* src, std::size_t count) noexcept
{
    std::size_t i = 0;
    for (; count-i >= 32; i += 32) {
        const auto v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src+i));
        const auto zeros = static_cast<uint32_t>(
            _mm256_movemask_epi8(_mm256_cmpeq_epi8(v,_mm256_setzero_si256())));
        if (zeros) {
            const auto prefix = static_cast<std::size_t>(std::countr_zero(zeros));
            if (prefix) std::memcpy(dst+i,src+i,prefix);
            return i+prefix;
        }
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst+i),v);
    }
    return i+copyScalar(dst+i,src+i,count-i);
}

__attribute__((target("avx512f,avx512bw,avx2"), noinline))
static std::size_t copyAvx512(uint8_t* dst, const uint8_t* src, std::size_t count) noexcept
{
    std::size_t i = 0;
    for (; count-i >= 64; i += 64) {
        const auto v = _mm512_loadu_si512(src+i);
        const auto zeros = static_cast<uint64_t>(_mm512_cmpeq_epi8_mask(v,_mm512_setzero_si512()));
        if (zeros) {
            const auto prefix = static_cast<std::size_t>(std::countr_zero(zeros));
            // zeros is nonzero: prefix is in [0,63], so shifting is defined.
            _mm512_mask_storeu_epi8(dst+i,(UINT64_C(1)<<prefix)-1,v);
            return i+prefix;
        }
        _mm512_storeu_si512(dst+i,v);
    }
    return i+copyAvx2(dst+i,src+i,count-i);
}
#endif

using Copy = std::size_t (*)(uint8_t*, const uint8_t*, std::size_t) noexcept;

static inline Copy selectCopy() noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    const auto backend = simd::selectedBackend();
    if (backend == simd::Backend::avx512) return copyAvx512;
    if (backend == simd::Backend::avx2) return copyAvx2;
#endif
    return nullptr;
}

// The wire format and error precedence match the original scalar decoder.
// A zero byte introduces a length or the zero-length terminator.
template<bool Vector>
static inline Result decodeImpl(std::span<const uint8_t> src, std::span<uint8_t> dst,
                                Copy copy) noexcept
{
    std::size_t read = 0, written = 0;
    while (read < src.size()) {
        const auto pixel = src[read++];
        if (pixel) {
            if (written == dst.size())
                return Result::literalOverflow;
            dst[written++] = pixel;
            // Probe the next few bytes before calling a wide kernel. Most
            // short literal runs will remain on the original scalar path.
            if constexpr (Vector)
            if (src.size()-read >= 32 && dst.size()-written >= 32 &&
                src[read] && src[read+1] && src[read+2] && src[read+3]) {
                const auto limit = std::min(src.size()-read,dst.size()-written);
                const auto n = copy(dst.data()+written,src.data()+read,limit);
                read += n;
                written += n;
            }
            continue;
        }
        if (read == src.size())
            return Result::truncatedRun;
        const auto length = src[read++];
        if (!length)
            break;
        if (length > dst.size()-written)
            return Result::runOverflow;
        std::fill_n(dst.data()+written,length,uint8_t{0});
        written += length;
    }
    if (written < dst.size())
        std::fill(dst.begin()+written,dst.end(),uint8_t{0});
    return Result::ok;
}

static inline Result decode(std::span<const uint8_t> src, std::span<uint8_t> dst,
                            Copy copy) noexcept
{
    if (copy) return decodeImpl<true>(src,dst,copy);
    return decodeImpl<false>(src,dst,nullptr);
}

// A fixed, bounded sample avoids penalizing sparse sprites with tiny literal
// runs. This is only a performance heuristic; it cannot change decoding.
static inline bool hasLongLiterals(std::span<const uint8_t> src) noexcept
{
    if (src.size() < 256) return false;
    for (std::size_t offset=0; offset<256; offset+=32)
        if (!std::memchr(src.data()+offset,0,32)) return true;
    return false;
}

static inline Result decode(std::span<const uint8_t> src, std::span<uint8_t> dst) noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (dst.size() >= 256 && hasLongLiterals(src))
        if (const auto copy=selectCopy()) return decodeImpl<true>(src,dst,copy);
#endif
    return decodeImpl<false>(src,dst,nullptr);
}

} // namespace eastwood::shp_format2
#endif
