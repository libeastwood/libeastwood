#ifndef EASTWOOD_FORMAT80_RUN_KERNELS_H
#define EASTWOOD_FORMAT80_RUN_KERNELS_H

#include "GraphicsScanKernels.h" // Reuse validated OS-aware ISA detection.
#include <bit>
#include <cstddef>
#include <cstdint>

namespace eastwood::format80 {

// Count a bounded run of bytes equal to value without reading past count.
// All compression decisions and packet limits remain in GraphicsCompression.
inline std::size_t equalPrefixScalar(const uint8_t* bytes, std::size_t count,
                                     uint8_t value) noexcept
{
    std::size_t i = 0;
    while (i < count && bytes[i] == value)
        ++i;
    return i;
}

#ifdef EASTWOOD_SIMD_X86_TARGETS
__attribute__((target("avx2"), noinline))
static std::size_t equalPrefixAvx2(const uint8_t* bytes, std::size_t count,
                                   uint8_t value) noexcept
{
    const auto pattern = _mm256_set1_epi8(static_cast<char>(value));
    std::size_t i = 0;
    while (count - i >= 32) {
        const auto data = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(bytes + i));
        const auto mask = static_cast<uint32_t>(_mm256_movemask_epi8(
            _mm256_cmpeq_epi8(data, pattern)));
        if (mask != UINT32_MAX)
            return i + static_cast<std::size_t>(std::countr_one(mask));
        i += 32;
    }
    return i + equalPrefixScalar(bytes + i, count - i, value);
}

__attribute__((target("avx512f,avx512bw"), noinline))
static std::size_t equalPrefixAvx512(const uint8_t* bytes, std::size_t count,
                                     uint8_t value) noexcept
{
    const auto pattern = _mm512_set1_epi8(static_cast<char>(value));
    std::size_t i = 0;
    while (count - i >= 64) {
        const auto data = _mm512_loadu_si512(bytes + i);
        const auto mask = static_cast<uint64_t>(
            _mm512_cmpeq_epi8_mask(data, pattern));
        if (mask != UINT64_MAX)
            return i + static_cast<std::size_t>(std::countr_one(mask));
        i += 64;
    }
    return i + equalPrefixAvx2(bytes + i, count - i, value);
}
#endif

inline std::size_t equalPrefix(const uint8_t* bytes, std::size_t count,
                               uint8_t value,
                               graphics_scan::Backend backend) noexcept
{
    // The first four bytes have already matched in Format80. On textured
    // data a run commonly ends immediately afterwards: cheaply reject it.
    const std::size_t probe = count < 4 ? count : 4;
    const auto prefix = equalPrefixScalar(bytes, probe, value);
    if (prefix != probe || prefix == count)
        return prefix;
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (backend == graphics_scan::Backend::avx512 && count - prefix >= 64)
        return prefix + equalPrefixAvx512(bytes + prefix, count - prefix, value);
    if (backend != graphics_scan::Backend::scalar && count - prefix >= 32)
        return prefix + equalPrefixAvx2(bytes + prefix, count - prefix, value);
#else
    (void)backend;
#endif
    return prefix + equalPrefixScalar(bytes + prefix, count - prefix, value);
}

} // namespace eastwood::format80
#endif
