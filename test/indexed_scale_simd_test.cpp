#include "../src/scaler/IndexedScaleKernels.h"

#include "eastwood/scaler/scalebit.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string_view>
#include <vector>

extern "C" int eastwood_v41_scale(unsigned,void*,unsigned,const void*,unsigned,unsigned,unsigned,unsigned,unsigned);

using namespace eastwood::indexed_scale;

namespace {

void check(bool ok)
{
    if (!ok) {std::fputs("Scale2x/3x mismatch\n",stderr);std::exit(1);}
}

template<unsigned Factor,unsigned Bytes>
void parity()
{
    std::mt19937 rng(0x581u+Factor);
    for (std::size_t w : {2u,9u,10u,11u,17u,18u,19u,31u,32u,33u,34u,35u,63u,64u,65u,66u,67u,95u,127u,128u,129u,160u,320u,321u})
      for (std::size_t h : {2u,3u,7u,16u})
        for (std::size_t pad : {0u,1u,7u})
          for (unsigned pattern=0;pattern<5;++pattern) {
            const auto sp=Bytes*(w+pad),dp=Bytes*(w*Factor+pad);
            std::vector<uint8_t> src(sp*h+32,0x6a);
            uint8_t* data=src.data()+Bytes*pad;
            for (std::size_t y=0;y<h;++y)
                for (std::size_t x=0;x<w;++x)
                {
                    const uint32_t value=pattern==0?0xffe01125u:pattern==1?((x+y)%2?0xff501621u:0xff501622u):
                        pattern==2?((x/4+y/3)%7)*0x010e3041u:pattern==3?(rng()%8)*0x10203589u:rng();
                    std::memcpy(data+y*sp+Bytes*x,&value,Bytes);
                }
            auto saved=src;
            std::vector<uint8_t> a(dp*h*Factor+32,0xb9),b=a;
            check(eastwood_v41_scale(Factor,a.data()+Bytes*pad,dp,data,sp,Bytes,w,h,3)==0);
            const auto actual=[&](Row row) {
                std::fill(b.begin(),b.end(),0xb9);
                bitmap<Factor,Bytes>(b.data()+Bytes*pad,dp,data,sp,w,h,row);
                check(a==b && src==saved);
            };
#ifdef EASTWOOD_SIMD_X86_TARGETS
            const auto backend=eastwood::simd::selectedBackend();
            if(w>=32/Bytes+2 && (backend==eastwood::simd::Backend::avx2 || backend==eastwood::simd::Backend::avx512))
                actual(rowAvx2<Factor,Bytes>);
            if(w>=64/Bytes+2 && eastwood::simd::supportsAvx512Vbmi())
                actual(rowVbmi<Factor,Bytes>);
#endif
            (void)actual;
            std::fill(b.begin(),b.end(),0xb9);
            if (tryBitmap<Factor,Bytes>(b.data()+Bytes*pad,dp,data,sp,w,h))
                check(a==b && src==saved);
            // Exercise the real public bitmap API as well as direct kernels.
            std::fill(b.begin(),b.end(),0xb9);
            eastwood::scale(Factor==2?eastwood::Scale2X:eastwood::Scale3X,
                            b.data()+Bytes*pad,dp,data,sp,Bytes,w,h);
            check(a==b && src==saved);
        }
}

template<class F>
double measure(F fn,std::size_t n)
{
    const auto rounds=std::max(std::size_t{1},std::size_t{1'000'000}/n);
    std::array<double,5> runs{};
    for (auto& t:runs) {
        const auto start=std::chrono::steady_clock::now();
        for (std::size_t i=0;i<rounds;++i) {
            fn();
#if defined(__GNUC__) || defined(__clang__)
            asm volatile("" ::: "memory");
#endif
        }
        t=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/(rounds*n);
    }
    std::sort(runs.begin(),runs.end());
    return runs[2];
}

template<unsigned Factor,unsigned Bytes>
void bench()
{
    for (std::size_t w : {64u,128u,320u,640u})
      for (std::size_t pad : {0u,1u})
        for (unsigned pattern : {0u,1u}) {
            constexpr std::size_t h=128;
            const auto sp=Bytes*(w+pad),dp=Bytes*(Factor*w+pad);
            std::vector<uint8_t> src(sp*h+32),dst(dp*h*Factor+32);
            auto* data=src.data()+Bytes*pad;
            auto* out=dst.data()+Bytes*pad;
            for (std::size_t y=0;y<h;++y)
                for (std::size_t x=0;x<w;++x)
                {
                    const uint32_t value=pattern?static_cast<uint32_t>((x*73+y*19)^(x*y))*0xf31791u:
                        static_cast<uint32_t>((x/4+y/5)%7)*0x10203589u;
                    std::memcpy(data+y*sp+Bytes*x,&value,Bytes);
                }
            const unsigned opt=((reinterpret_cast<std::uintptr_t>(data)|reinterpret_cast<std::uintptr_t>(out)|sp|dp)&15)?1:0;
            const double old=measure([&]{check(eastwood_v41_scale(Factor,out,dp,data,sp,Bytes,w,h,opt)==0);},w*h);
            const auto row=selectRow<Factor,Bytes>(w);
            if(!row) continue;
            const double simd=measure([&]{bitmap<Factor,Bytes>(out,dp,data,sp,w,h,row);},w*h);
            std::printf("Scale%ux %u-bit %zux%zu pad=%zu pattern=%u: %.3f/%.3f ns (%.2fx)\n",
                        Factor,8*Bytes,w,h,pad,pattern,old,simd,old/simd);
        }
}
}
int main(int argc,char** argv)
{
    if(argc==2 && std::string_view(argv[1])=="--bench") {bench<2,1>();bench<3,1>();bench<2,2>();bench<3,2>();bench<2,4>();bench<3,4>();}
    else {parity<2,1>();parity<3,1>();parity<2,2>();parity<3,2>();parity<2,4>();parity<3,4>();std::puts("8/16/32-bit Scale2x/3x upstream parity passed");}
}
