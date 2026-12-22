#ifndef EASTWOOD_VQP_KERNELS_H
#define EASTWOOD_VQP_KERNELS_H

#include "SimdDispatch.h" // Reuse the OS-safe ISA check, including optional cpuinfo.
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

#ifdef EASTWOOD_PCM_STD_SIMD
#include <simd>
#include <span>
#endif

namespace eastwood::vqp {

constexpr unsigned paletteSize = 256;

struct PaletteChannels {
    std::array<int32_t, paletteSize> r{};
    std::array<int32_t, paletteSize> g{};
    std::array<int32_t, paletteSize> b{};
};

template<bool RedMean>
constexpr int32_t distance(int r, int g, int b, int cr, int cg, int cb) noexcept
{
    const int dr = cr - r;
    const int dg = cg - g;
    const int db = cb - b;
    if constexpr (RedMean) {
        // For 8-bit channels: 767*65025 < INT32_MAX, so all
        // intermediate products and the sum fit signed 32-bit.
        const int mean = (r + cr) / 2;
        return (((512 + mean) * dr * dr) >> 8) + 4 * dg * dg +
               (((767 - mean) * db * db) >> 8);
    }
    return dr * dr + dg * dg + db * db;
}

template<bool RedMean>
inline uint8_t bestScalar(const PaletteChannels& pal, int r, int g, int b) noexcept
{
    int bestDistance = (std::numeric_limits<int>::max)();
    uint8_t best = 0;
    for (unsigned candidate = 0; candidate < paletteSize; ++candidate) {
        const int d = distance<RedMean>(r, g, b,
            pal.r[candidate], pal.g[candidate], pal.b[candidate]);
        if (d < bestDistance) {
            bestDistance = d;
            best = static_cast<uint8_t>(candidate);
            if (d == 0) break;
        }
    }
    return best;
}

#ifdef EASTWOOD_PCM_STD_SIMD
template<bool RedMean>
inline uint8_t bestStandard(const PaletteChannels& pal, int r, int g, int b) noexcept
{
    using V = std::simd::vec<int32_t>;
    constexpr std::size_t width = static_cast<std::size_t>(V::size());
    const V vr(r), vg(g), vb(b);
    std::array<int32_t, width> block{};
    int bestDistance = (std::numeric_limits<int>::max)();
    uint8_t best = 0;
    for (std::size_t candidate = 0; candidate < paletteSize; candidate += width) {
        const auto available = std::min(width, static_cast<std::size_t>(paletteSize) - candidate);
        if (available != width) {
            for (std::size_t offset = 0; offset < available; ++offset) {
                const int d = distance<RedMean>(r, g, b, pal.r[candidate + offset],
                    pal.g[candidate + offset], pal.b[candidate + offset]);
                if (d < bestDistance) {
                    bestDistance = d;
                    best = static_cast<uint8_t>(candidate + offset);
                    if (d == 0) return best;
                }
            }
            break;
        }
        const V pr = std::simd::unchecked_load<V>(std::span(pal.r.data() + candidate, width));
        const V pg = std::simd::unchecked_load<V>(std::span(pal.g.data() + candidate, width));
        const V pb = std::simd::unchecked_load<V>(std::span(pal.b.data() + candidate, width));
        const V dr = pr - vr, dg = pg - vg, db = pb - vb;
        const V dr2 = dr * dr, dg2 = dg * dg, db2 = db * db;
        V result = dr2 + dg2 + db2;
        if constexpr (RedMean) {
            const V mean = (vr + pr) >> 1;
            result = (((V(512) + mean) * dr2) >> 8) + V(4) * dg2 +
                     (((V(767) - mean) * db2) >> 8);
        }
        std::simd::unchecked_store(result, std::span(block));
        for (std::size_t lane = 0; lane < width; ++lane) {
            if (block[lane] < bestDistance) {
                bestDistance = block[lane];
                best = static_cast<uint8_t>(candidate + lane);
                if (bestDistance == 0) return best;
            }
        }
    }
    return best;
}
#endif

#ifdef EASTWOOD_SIMD_X86_TARGETS
template<bool RedMean>
__attribute__((target("avx512f"), noinline))
uint8_t bestAvx512(const PaletteChannels& pal, int r, int g, int b) noexcept
{
    const __m512i vr = _mm512_set1_epi32(r);
    const __m512i vg = _mm512_set1_epi32(g);
    const __m512i vb = _mm512_set1_epi32(b);
    const __m512i factorR = _mm512_set1_epi32(512);
    const __m512i factorB = _mm512_set1_epi32(767);
    const __m512i four = _mm512_set1_epi32(4);
    alignas(64) std::array<int32_t, 16> block{};
    int bestDistance = (std::numeric_limits<int>::max)();
    uint8_t best = 0;
    for (unsigned candidate = 0; candidate < paletteSize; candidate += 16) {
        const __m512i pr = _mm512_loadu_si512(pal.r.data() + candidate);
        const __m512i pg = _mm512_loadu_si512(pal.g.data() + candidate);
        const __m512i pb = _mm512_loadu_si512(pal.b.data() + candidate);
        const __m512i dr = _mm512_sub_epi32(pr, vr);
        const __m512i dg = _mm512_sub_epi32(pg, vg);
        const __m512i db = _mm512_sub_epi32(pb, vb);
        const __m512i dr2 = _mm512_mullo_epi32(dr, dr);
        const __m512i dg2 = _mm512_mullo_epi32(dg, dg);
        const __m512i db2 = _mm512_mullo_epi32(db, db);
        __m512i result;
        if constexpr (RedMean) {
            const __m512i mean = _mm512_srli_epi32(_mm512_add_epi32(vr, pr), 1);
            const __m512i termR = _mm512_srli_epi32(
                _mm512_mullo_epi32(_mm512_add_epi32(factorR, mean), dr2), 8);
            const __m512i termB = _mm512_srli_epi32(
                _mm512_mullo_epi32(_mm512_sub_epi32(factorB, mean), db2), 8);
            result = _mm512_add_epi32(_mm512_add_epi32(termR, _mm512_mullo_epi32(four, dg2)), termB);
        } else {
            result = _mm512_add_epi32(_mm512_add_epi32(dr2, dg2), db2);
        }
        _mm512_storeu_si512(block.data(), result);
        // Candidate-ordered strict comparison preserves the first-index tie rule.
        for (unsigned lane = 0; lane < block.size(); ++lane) {
            const int d = block[lane];
            if (d < bestDistance) {
                bestDistance = d;
                best = static_cast<uint8_t>(candidate + lane);
                if (d == 0) return best;
            }
        }
    }
    return best;
}
#endif

template<bool RedMean>
inline uint8_t best(const PaletteChannels& pal, int r, int g, int b) noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (simd::selectedBackend() == simd::Backend::avx512)
        return bestAvx512<RedMean>(pal, r, g, b);
#endif
#ifdef EASTWOOD_PCM_STD_SIMD
    return bestStandard<RedMean>(pal, r, g, b);
#endif
    return bestScalar<RedMean>(pal, r, g, b);
}

} // namespace eastwood::vqp
#endif
