// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef EASTWOOD_AUD_KERNELS_H
#define EASTWOOD_AUD_KERNELS_H

#include "SimdDispatch.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace eastwood::aud {
namespace {

inline constexpr std::array imaSteps{
            7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37,
            41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173,
            190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
            724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
            2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
            6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289,
            16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};
inline constexpr int adjustments[]{-1,-1,-1,-1,2,4,6,8};
// Signed delta in the high 25 bits; next index in the low seven.
// Every entry fits int32_t (maximum delta = 61438).
alignas(64) inline constexpr auto transitions=[] {
    std::array<std::array<int32_t,16>,89> table{};
    for (int index=0;index<89;++index)
        for (unsigned code=0;code<16;++code) {
            const int magnitude=code&7;
            const int delta=((2*magnitude+1)*imaSteps[index])>>3;
            table[index][code]=128*((code&8)?-delta:delta)+
                std::clamp(index+adjustments[magnitude],0,88);
        }
    return table;
}();

struct ImaState {
    int predictor=0;
    int index=0;
    uint16_t nextScalar(unsigned code) noexcept
    {
        const int magnitude=code&7;
        const int delta=((2*magnitude+1)*imaSteps[index])>>3;
        predictor=std::clamp(predictor+((code&8)?-delta:delta),-32768,32767);
        index=std::clamp(index+adjustments[magnitude],0,88);
        return static_cast<uint16_t>(predictor);
    }
    uint16_t next(unsigned code) noexcept
    {
        const int32_t entry=transitions[index][code];
        predictor=std::clamp(predictor+(entry>>7),-32768,32767);
        index=entry&127;
        return static_cast<uint16_t>(predictor);
    }
};

inline void putLE(uint8_t* dst,uint16_t value) noexcept
{
    dst[0]=static_cast<uint8_t>(value);
    dst[1]=static_cast<uint8_t>(value>>8);
}

inline void decodeIma(const uint8_t* src,std::size_t size,uint8_t* dst,
                      std::array<ImaState,2>& state,unsigned channels) noexcept
{
    if (channels==1) {
        auto s=state[0];
        for (std::size_t i=0;i<size;++i) {
            const auto byte=src[i];
            putLE(dst+4*i,s.nextScalar(byte&15));
            putLE(dst+4*i+2,s.nextScalar(byte>>4));
        }
        state[0]=s;
    } else {
        auto l=state[0],r=state[1];
        for (std::size_t i=0;i<size;i+=2) {
            const auto x=src[i],y=src[i+1];
            putLE(dst+4*i,l.next(x&15));
            putLE(dst+4*i+2,r.next(y&15));
            putLE(dst+4*i+4,l.next(x>>4));
            putLE(dst+4*i+6,r.next(y>>4));
        }
        state[0]=l;state[1]=r;
    }
}

inline constexpr std::array delta4{-9,-8,-6,-5,-4,-3,-2,-1,0,1,2,3,4,5,6,8};
template<unsigned Bits>
inline int deltaScalar(const uint8_t* src,std::size_t size,uint8_t* dst,int sample) noexcept
{
    for (std::size_t i=0;i<size;++i) {
        const unsigned byte=src[i];
        for (unsigned shift=0;shift<8;shift+=Bits) {
            const auto code=(byte>>shift)&((1u<<Bits)-1);
            sample=std::clamp(sample+(Bits==2?static_cast<int>(code)-2:delta4[code]),0,255);
            *dst++=static_cast<uint8_t>(sample);
        }
    }
    return sample;
}

#ifdef EASTWOOD_SIMD_X86_TARGETS
// Eight deltas vary by at most 72 in total. Thus a starting value <=127
// cannot reach 255, even after a low clamp; a value >127 cannot reach 0
// even after a high clamp. Reflection at the one possible boundary is
// exactly the running minimum/maximum of the unconstrained prefix sum.
template<unsigned Bits>
__attribute__((target("avx2"),always_inline))
inline int prefix8(__m128i deltas,uint8_t* dst,int sample) noexcept
{
    auto sum=_mm_cvtepi8_epi16(deltas);
    sum=_mm_add_epi16(sum,_mm_slli_si128(sum,2));
    sum=_mm_add_epi16(sum,_mm_slli_si128(sum,4));
    sum=_mm_add_epi16(sum,_mm_slli_si128(sum,8));
    const auto base=_mm_set1_epi16(static_cast<short>(sample));
    auto result=_mm_add_epi16(base,sum);
    constexpr int low=Bits==2?16:72,high=Bits==2?8:64;
    if (sample<low) {
        auto m=_mm_min_epi16(sum,_mm_slli_si128(sum,2));
        m=_mm_min_epi16(m,_mm_slli_si128(m,4));
        m=_mm_min_epi16(m,_mm_slli_si128(m,8));
        const auto correction=_mm_min_epi16(_mm_add_epi16(base,m),_mm_setzero_si128());
        result=_mm_sub_epi16(result,correction);
    } else if (sample>255-high) {
        auto m=_mm_max_epi16(sum,_mm_slli_si128(sum,2));
        m=_mm_max_epi16(m,_mm_slli_si128(m,4));
        m=_mm_max_epi16(m,_mm_slli_si128(m,8));
        const auto correction=_mm_max_epi16(_mm_sub_epi16(_mm_add_epi16(base,m),_mm_set1_epi16(255)),_mm_setzero_si128());
        result=_mm_sub_epi16(result,correction);
    }
    const auto bytes=_mm_packus_epi16(result,result);
    _mm_storel_epi64(reinterpret_cast<__m128i*>(dst),bytes);
    return _mm_extract_epi16(result,7);
}

template<unsigned Bits>
__attribute__((target("avx2"),noinline))
inline int deltaAvx2(const uint8_t* src,std::size_t size,uint8_t* dst,int sample) noexcept
{
    constexpr std::size_t block=16*Bits/8;
    for (;size>=block;size-=block,src+=block,dst+=16) {
        __m128i deltas;
        if constexpr (Bits==2) {
            int32_t raw;
            std::memcpy(&raw,src,4);
            const auto v=_mm_cvtsi32_si128(raw);
            const auto mask=_mm_set1_epi8(3);
            const auto lo=_mm_unpacklo_epi8(_mm_and_si128(v,mask),_mm_and_si128(_mm_srli_epi16(v,2),mask));
            const auto hi=_mm_unpacklo_epi8(_mm_and_si128(_mm_srli_epi16(v,4),mask),_mm_and_si128(_mm_srli_epi16(v,6),mask));
            deltas=_mm_sub_epi8(_mm_unpacklo_epi16(lo,hi),_mm_set1_epi8(2));
        } else {
            const auto v=_mm_loadl_epi64(reinterpret_cast<const __m128i*>(src));
            const auto mask=_mm_set1_epi8(15);
            const auto codes=_mm_unpacklo_epi8(_mm_and_si128(v,mask),_mm_and_si128(_mm_srli_epi16(v,4),mask));
            deltas=_mm_shuffle_epi8(_mm_setr_epi8(-9,-8,-6,-5,-4,-3,-2,-1,0,1,2,3,4,5,6,8),codes);
        }
        sample=prefix8<Bits>(deltas,dst,sample);
        sample=prefix8<Bits>(_mm_srli_si128(deltas,8),dst+8,sample);
    }
    return deltaScalar<Bits>(src,size,dst,sample);
}
#endif

template<unsigned Bits>
inline int decodeDelta(const uint8_t* src,std::size_t size,uint8_t* dst,int sample) noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (size>=16) {
        const auto b=simd::selectedBackend();
        if (b==simd::Backend::avx2 || b==simd::Backend::avx512)
            return deltaAvx2<Bits>(src,size,dst,sample);
    }
#endif
    return deltaScalar<Bits>(src,size,dst,sample);
}

} // namespace
} // namespace eastwood::aud
#endif
