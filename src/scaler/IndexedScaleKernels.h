// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef EASTWOOD_INDEXED_SCALE_KERNELS_H
#define EASTWOOD_INDEXED_SCALE_KERNELS_H

#include "../SimdDispatch.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace eastwood::indexed_scale {

template<unsigned Factor>
inline void pixel(uint8_t* out, std::size_t pitch,
                  const uint8_t* top, const uint8_t* mid, const uint8_t* bot,
                  std::size_t x, std::size_t width) noexcept
{
    const auto l=x?x-1:x, r=x+1<width?x+1:x;
    const auto a=top[l], b=top[x], c=top[r];
    const auto d=mid[l], e=mid[x], f=mid[r];
    const auto g=bot[l], h=bot[x], i=bot[r];
    const bool edge=b!=h && d!=f;
    const bool db=edge && d==b, bf=edge && b==f;
    const bool dh=edge && d==h, hf=edge && h==f;
    auto* o=out+Factor*x;
    o[0]=db?d:e;
    o[Factor-1]=bf?f:e;
    o[(Factor-1)*pitch]=dh?d:e;
    o[(Factor-1)*pitch+Factor-1]=hf?f:e;
    if constexpr (Factor==3) {
        o[1]=((db && e!=c)||(bf && e!=a))?b:e;
        o[pitch]=((db && e!=g)||(dh && e!=a))?d:e;
        o[pitch+1]=e;
        o[pitch+2]=((bf && e!=i)||(hf && e!=c))?f:e;
        o[2*pitch+1]=((dh && e!=i)||(hf && e!=g))?h:e;
    }
}

#ifdef EASTWOOD_SIMD_X86_TARGETS

__attribute__((target("avx2"),always_inline))
static inline void store2Avx2(uint8_t* dst,__m256i a,__m256i b) noexcept
{
    const auto l=_mm256_unpacklo_epi8(a,b), h=_mm256_unpackhi_epi8(a,b);
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst),_mm256_permute2x128_si256(l,h,0x20));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst+32),_mm256_permute2x128_si256(l,h,0x31));
}

__attribute__((target("avx2"),always_inline))
static inline void store3Avx2(uint8_t* dst,__m256i a,__m256i b,__m256i c) noexcept
{
    // Each lane represents 16 pixels. Gather successive groups of 16
    // interleaved bytes with pshufb and store the two lanes in row order.
    alignas(64) static constexpr auto masks=[] {
        std::array<std::array<std::array<uint8_t,32>,3>,3> m{};
        for (unsigned block=0;block<3;++block)
            for (unsigned channel=0;channel<3;++channel)
                for (unsigned j=0;j<32;++j) {
                    const unsigned k=16*block+j%16;
                    m[block][channel][j]=k%3==channel?static_cast<uint8_t>(k/3):128;
                }
        return m;
    }();
    for (unsigned block=0;block<3;++block) {
        const auto ma=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(masks[block][0].data()));
        const auto mb=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(masks[block][1].data()));
        const auto mc=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(masks[block][2].data()));
        const auto v=_mm256_or_si256(_mm256_shuffle_epi8(a,ma),
            _mm256_or_si256(_mm256_shuffle_epi8(b,mb),_mm256_shuffle_epi8(c,mc)));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst+16*block),_mm256_castsi256_si128(v));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst+48+16*block),_mm256_extracti128_si256(v,1));
    }
}

template<unsigned Factor>
__attribute__((target("avx2"),always_inline))
static inline void blockAvx2(uint8_t* dst,std::size_t pitch,const uint8_t* top,
                             const uint8_t* mid,const uint8_t* bot,std::size_t x) noexcept
{
    const auto b=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(top+x));
    const auto d=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(mid+x-1));
    const auto e=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(mid+x));
    const auto f=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(mid+x+1));
    const auto h=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(bot+x));
    const auto edge=_mm256_andnot_si256(_mm256_or_si256(_mm256_cmpeq_epi8(b,h),_mm256_cmpeq_epi8(d,f)),_mm256_set1_epi8(-1));
    const auto db=_mm256_and_si256(edge,_mm256_cmpeq_epi8(d,b)),bf=_mm256_and_si256(edge,_mm256_cmpeq_epi8(b,f));
    const auto dh=_mm256_and_si256(edge,_mm256_cmpeq_epi8(d,h)),hf=_mm256_and_si256(edge,_mm256_cmpeq_epi8(h,f));
    const auto p0=_mm256_blendv_epi8(e,d,db),p2=_mm256_blendv_epi8(e,f,bf);
    const auto p6=_mm256_blendv_epi8(e,d,dh),p8=_mm256_blendv_epi8(e,f,hf);
    if constexpr (Factor==2) {
        store2Avx2(dst,p0,p2);
        store2Avx2(dst+pitch,p6,p8);
    } else {
        const auto a=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(top+x-1));
        const auto c=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(top+x+1));
        const auto g=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(bot+x-1));
        const auto i=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(bot+x+1));
        const auto na=_mm256_cmpeq_epi8(e,a),nc=_mm256_cmpeq_epi8(e,c);
        const auto ng=_mm256_cmpeq_epi8(e,g),ni=_mm256_cmpeq_epi8(e,i);
        const auto p1=_mm256_blendv_epi8(e,b,_mm256_or_si256(_mm256_andnot_si256(nc,db),_mm256_andnot_si256(na,bf)));
        const auto p3=_mm256_blendv_epi8(e,d,_mm256_or_si256(_mm256_andnot_si256(ng,db),_mm256_andnot_si256(na,dh)));
        const auto p5=_mm256_blendv_epi8(e,f,_mm256_or_si256(_mm256_andnot_si256(ni,bf),_mm256_andnot_si256(nc,hf)));
        const auto p7=_mm256_blendv_epi8(e,h,_mm256_or_si256(_mm256_andnot_si256(ni,dh),_mm256_andnot_si256(ng,hf)));
        store3Avx2(dst,p0,p1,p2);
        store3Avx2(dst+pitch,p3,e,p5);
        store3Avx2(dst+2*pitch,p6,p7,p8);
    }
}

template<unsigned Factor>
__attribute__((target("avx2"),noinline))
static void rowAvx2(uint8_t* out,std::size_t pitch,const uint8_t* top,
                    const uint8_t* mid,const uint8_t* bot,std::size_t width) noexcept
{
    pixel<Factor>(out,pitch,top,mid,bot,0,width);
    std::size_t x=1;
    for (; width-x>32; x+=32)
        blockAvx2<Factor>(out+Factor*x,pitch,top,mid,bot,x);
    // Recompute an overlapping interior block instead of a long scalar tail.
    if (x<width-1) blockAvx2<Factor>(out+Factor*(width-33),pitch,top,mid,bot,width-33);
    pixel<Factor>(out,pitch,top,mid,bot,width-1,width);
}

__attribute__((target("avx512f,avx512bw,avx512vbmi"),always_inline))
static inline void store2Vbmi(uint8_t* dst,__m512i a,__m512i b) noexcept
{
    alignas(64) static constexpr auto masks=[] {
        std::array<std::array<uint8_t,64>,2> m{};
        for (unsigned k=0;k<2;++k)
            for (unsigned j=0;j<64;++j)
                m[k][j]=static_cast<uint8_t>(32*k+j/2+64*(j%2));
        return m;
    }();
    for (unsigned k=0;k<2;++k)
        _mm512_storeu_si512(dst+64*k,_mm512_permutex2var_epi8(a,_mm512_loadu_si512(masks[k].data()),b));
}

__attribute__((target("avx512f,avx512bw,avx512vbmi"),always_inline))
static inline void store3Vbmi(uint8_t* dst,__m512i a,__m512i b,__m512i c) noexcept
{
    alignas(64) static constexpr auto indices=[] {
        std::array<std::array<uint8_t,64>,3> m{};
        for (unsigned k=0;k<3;++k)
            for (unsigned j=0;j<64;++j) {
                const unsigned p=64*k+j;
                m[k][j]=static_cast<uint8_t>(p/3+(p%3==1?64:0));
            }
        return m;
    }();
    alignas(64) static constexpr auto masks=[] {
        std::array<uint64_t,3> m{};
        for (unsigned k=0;k<3;++k)
            for (unsigned j=0;j<64;++j)
                if ((64*k+j)%3==2) m[k]|=UINT64_C(1)<<j;
        return m;
    }();
    for (unsigned k=0;k<3;++k) {
        const auto idx=_mm512_loadu_si512(indices[k].data());
        const auto ab=_mm512_permutex2var_epi8(a,idx,b);
        _mm512_storeu_si512(dst+64*k,_mm512_mask_permutexvar_epi8(ab,masks[k],idx,c));
    }
}

template<unsigned Factor>
__attribute__((target("avx512f,avx512bw,avx512vbmi"),always_inline))
static inline void blockVbmi(uint8_t* dst,std::size_t pitch,const uint8_t* top,
                             const uint8_t* mid,const uint8_t* bot,std::size_t x) noexcept
{
    const auto b=_mm512_loadu_si512(top+x),d=_mm512_loadu_si512(mid+x-1),e=_mm512_loadu_si512(mid+x);
    const auto f=_mm512_loadu_si512(mid+x+1),h=_mm512_loadu_si512(bot+x);
    const auto edge=_mm512_cmpneq_epi8_mask(b,h)&_mm512_cmpneq_epi8_mask(d,f);
    const auto db=edge&_mm512_cmpeq_epi8_mask(d,b),bf=edge&_mm512_cmpeq_epi8_mask(b,f);
    const auto dh=edge&_mm512_cmpeq_epi8_mask(d,h),hf=edge&_mm512_cmpeq_epi8_mask(h,f);
    const auto p0=_mm512_mask_mov_epi8(e,db,d),p2=_mm512_mask_mov_epi8(e,bf,f);
    const auto p6=_mm512_mask_mov_epi8(e,dh,d),p8=_mm512_mask_mov_epi8(e,hf,f);
    if constexpr (Factor==2) {
        store2Vbmi(dst,p0,p2);
        store2Vbmi(dst+pitch,p6,p8);
    } else {
        const auto a=_mm512_loadu_si512(top+x-1),c=_mm512_loadu_si512(top+x+1);
        const auto g=_mm512_loadu_si512(bot+x-1),i=_mm512_loadu_si512(bot+x+1);
        const auto na=_mm512_cmpneq_epi8_mask(e,a),nc=_mm512_cmpneq_epi8_mask(e,c);
        const auto ng=_mm512_cmpneq_epi8_mask(e,g),ni=_mm512_cmpneq_epi8_mask(e,i);
        const auto p1=_mm512_mask_mov_epi8(e,(db&nc)|(bf&na),b);
        const auto p3=_mm512_mask_mov_epi8(e,(db&ng)|(dh&na),d);
        const auto p5=_mm512_mask_mov_epi8(e,(bf&ni)|(hf&nc),f);
        const auto p7=_mm512_mask_mov_epi8(e,(dh&ni)|(hf&ng),h);
        store3Vbmi(dst,p0,p1,p2);
        store3Vbmi(dst+pitch,p3,e,p5);
        store3Vbmi(dst+2*pitch,p6,p7,p8);
    }
}

template<unsigned Factor>
__attribute__((target("avx512f,avx512bw,avx512vbmi"),noinline))
static void rowVbmi(uint8_t* out,std::size_t pitch,const uint8_t* top,
                    const uint8_t* mid,const uint8_t* bot,std::size_t width) noexcept
{
    pixel<Factor>(out,pitch,top,mid,bot,0,width);
    std::size_t x=1;
    for (;width-x>64;x+=64) blockVbmi<Factor>(out+Factor*x,pitch,top,mid,bot,x);
    if (x<width-1) blockVbmi<Factor>(out+Factor*(width-65),pitch,top,mid,bot,width-65);
    pixel<Factor>(out,pitch,top,mid,bot,width-1,width);
}

#endif

using Row=void(*)(uint8_t*,std::size_t,const uint8_t*,const uint8_t*,const uint8_t*,std::size_t) noexcept;

template<unsigned Factor>
static inline Row selectRow(std::size_t width) noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (width>=66 && simd::supportsAvx512Vbmi()) return rowVbmi<Factor>;
    if (width>=34) {
        const auto backend=simd::selectedBackend();
        if (backend==simd::Backend::avx2 || backend==simd::Backend::avx512)
            return rowAvx2<Factor>;
    }
#else
    (void)width;
#endif
    return nullptr;
}

template<unsigned Factor>
static inline void bitmap(uint8_t* dst,std::size_t dp,const uint8_t* src,std::size_t sp,
                          std::size_t width,std::size_t height,Row row) noexcept
{
    for (std::size_t y=0;y<height;++y) {
        const auto* top=src+(y?y-1:y)*sp;
        const auto* mid=src+y*sp;
        const auto* bot=src+(y+1<height?y+1:y)*sp;
        row(dst+Factor*y*dp,dp,top,mid,bot,width);
    }
}

template<unsigned Factor>
static inline bool tryBitmap(uint8_t* dst,std::size_t dp,const uint8_t* src,std::size_t sp,
                             std::size_t width,std::size_t height) noexcept
{
    if (!dst || !src || height<2 || sp<width || dp<Factor*width) return false;
    // Do not change behavior for legacy callers providing overlapping
    // bitmaps. Compare full pitched ranges without address addition.
    const auto x=reinterpret_cast<std::uintptr_t>(src),y=reinterpret_cast<std::uintptr_t>(dst);
    const auto srcBytes=uint64_t(sp)*(height-1)+width;
    const auto dstBytes=uint64_t(dp)*(Factor*height-1)+Factor*width;
    if (srcBytes>SIZE_MAX || dstBytes>SIZE_MAX ||
        (x<=y ? uint64_t(y-x)<srcBytes : uint64_t(x-y)<dstBytes))
        return false;
    const auto row=selectRow<Factor>(width);
    if (!row) return false;
    bitmap<Factor>(dst,dp,src,sp,width,height,row);
    return true;
}

} // namespace eastwood::indexed_scale
#endif
