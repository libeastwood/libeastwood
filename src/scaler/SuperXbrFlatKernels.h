#ifndef EASTWOOD_SUPERXBR_FLAT_KERNELS_H
#define EASTWOOD_SUPERXBR_FLAT_KERNELS_H

#include "../PcmKernels.h"
#include <cstddef>
#include <cstdint>

namespace eastwood::superxbr {

// A conservative flat-source-cell fast path for Super-xBR pass one only.
// All 4x4 gathered neighbours must be identical; this guarantees both
// the exact output value and the original indexed-palette validation.
inline bool uniform16Scalar(const uint8_t* const rows[4], int x, uint8_t value) noexcept
{
    for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 16; ++k)
            if (rows[r][x + k] != value) return false;
    return true;
}

#ifdef EASTWOOD_PCM_X86_TARGETS
__attribute__((target("sse2"), noinline))
static bool uniform16Sse2(const uint8_t* const rows[4], int x, uint8_t value) noexcept
{
    const auto mask = _mm_set1_epi8(static_cast<char>(value));
    for (int r = 0; r < 4; ++r) {
        const auto bytes = _mm_loadu_si128(
            reinterpret_cast<const __m128i*>(rows[r] + x));
        if (_mm_movemask_epi8(_mm_cmpeq_epi8(bytes, mask)) != 0xffff)
            return false;
    }
    return true;
}
#endif

inline bool isUniform16(const uint8_t* source, int width, int height,
                        int x, int y, uint8_t value, bool haveSse2) noexcept
{
    // A block [x,x+15] gathers x-1..x+17 across rows y-1..y+2.
    if (x < 1 || x + 17 >= width || y < 1 || y + 2 >= height)
        return false;
    const uint8_t* rows[4]{
        source + static_cast<std::size_t>(y - 1) * width,
        source + static_cast<std::size_t>(y) * width,
        source + static_cast<std::size_t>(y + 1) * width,
        source + static_cast<std::size_t>(y + 2) * width
    };
    for (auto* row : rows)
        if (row[x - 1] != value || row[x + 16] != value ||
            row[x + 17] != value)
            return false;
#ifdef EASTWOOD_PCM_X86_TARGETS
    if (haveSse2)
        return uniform16Sse2(rows, x, value);
#else
    (void)haveSse2;
#endif
    return uniform16Scalar(rows, x, value);
}

} // namespace eastwood::superxbr
#endif
