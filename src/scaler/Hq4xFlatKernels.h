#ifndef EASTWOOD_HQ4X_FLAT_KERNELS_H
#define EASTWOOD_HQ4X_FLAT_KERNELS_H

// HQ4x keeps its complete FFmpeg-derived interpolation rule tree. This
// helper only recognizes contiguous 3x3 neighbourhoods whose cached
// RGB/YUV samples are byte-identical, so their 4x4 output blocks are
// necessarily copies of the central RGB value.
#include "../SimdDispatch.h"
#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace eastwood::hq4x {

struct Sample {
    uint32_t rgb;
    uint32_t yuv;
};

static_assert(sizeof(Sample) == 8 && std::is_trivially_copyable_v<Sample>);

enum class FlatBackend { scalar, avx2, avx512 };

inline FlatBackend selectedFlatBackend()
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    switch (simd::selectedBackend()) {
    case simd::Backend::avx512: return FlatBackend::avx512;
    case simd::Backend::avx2: return FlatBackend::avx2;
    default: break;
    }
#endif
    return FlatBackend::scalar;
}

inline bool sameSample(const Sample& a, const Sample& b) noexcept
{
    return a.rgb == b.rgb && a.yuv == b.yuv;
}

inline bool halosEqual(const Sample* above, const Sample* center,
                       const Sample* below, int x, int width,
                       int block, const Sample& value) noexcept
{
    // The scanline arrays have one cached and initialized extra pixel
    // on *both* ends: [0] and [width+1].
    return x >= 0 && block <= width - x &&
           sameSample(above[x], value) &&
           sameSample(above[x + block + 1], value) &&
           sameSample(center[x], value) &&
           sameSample(center[x + block + 1], value) &&
           sameSample(below[x], value) &&
           sameSample(below[x + block + 1], value);
}

#ifdef EASTWOOD_SIMD_X86_TARGETS
__attribute__((target("avx2"), noinline))
static bool uniform4(const Sample* above, const Sample* center,
                     const Sample* below, int x, Sample value) noexcept
{
    const auto pattern = _mm256_set1_epi64x(std::bit_cast<int64_t>(value));
    const auto a = _mm256_loadu_si256(
        reinterpret_cast<const __m256i*>(above + x + 1));
    const auto c = _mm256_loadu_si256(
        reinterpret_cast<const __m256i*>(center + x + 1));
    const auto b = _mm256_loadu_si256(
        reinterpret_cast<const __m256i*>(below + x + 1));
    const auto match = _mm256_and_si256(
        _mm256_and_si256(_mm256_cmpeq_epi64(a, pattern),
                         _mm256_cmpeq_epi64(c, pattern)),
        _mm256_cmpeq_epi64(b, pattern));
    return static_cast<uint32_t>(_mm256_movemask_epi8(match)) == UINT32_MAX;
}

__attribute__((target("avx512f"), noinline))
static bool uniform8(const Sample* above, const Sample* center,
                     const Sample* below, int x, Sample value) noexcept
{
    const auto pattern = _mm512_set1_epi64(std::bit_cast<int64_t>(value));
    const auto a = _mm512_loadu_si512(above + x + 1);
    const auto c = _mm512_loadu_si512(center + x + 1);
    const auto b = _mm512_loadu_si512(below + x + 1);
    return (_mm512_cmpeq_epi64_mask(a, pattern) &
            _mm512_cmpeq_epi64_mask(c, pattern) &
            _mm512_cmpeq_epi64_mask(b, pattern)) == 0xff;
}
#endif

inline unsigned flatBlock(const Sample* above, const Sample* center,
                          const Sample* below, int x, int width,
                          Sample value, FlatBackend backend) noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (backend == FlatBackend::avx512 &&
        halosEqual(above, center, below, x, width, 8, value) &&
        uniform8(above, center, below, x, value))
        return 8;
    if (backend != FlatBackend::scalar &&
        halosEqual(above, center, below, x, width, 4, value) &&
        uniform4(above, center, below, x, value))
        return 4;
#else
    (void)above; (void)center; (void)below;
    (void)x; (void)width; (void)value; (void)backend;
#endif
    return 0;
}

} // namespace eastwood::hq4x

#endif
