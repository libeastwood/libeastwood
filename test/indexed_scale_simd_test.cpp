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
    if (!ok) {std::fputs("indexed Scale2x/3x mismatch\n",stderr);std::exit(1);}
}

template<unsigned Factor>
void parity()
{
    std::mt19937 rng(0x581u+Factor);
    for (std::size_t w : {2u,19u,32u,34u,35u,63u,64u,65u,66u,67u,95u,127u,128u,129u,160u,320u,321u})
      for (std::size_t h : {2u,3u,7u,16u})
        for (std::size_t pad : {0u,1u,7u})
          for (unsigned pattern=0;pattern<5;++pattern) {
            const auto sp=w+pad,dp=w*Factor+pad;
            std::vector<uint8_t> src(sp*h+16,0x6a);
            uint8_t* data=src.data()+pad;
            for (std::size_t y=0;y<h;++y)
                for (std::size_t x=0;x<w;++x)
                    data[y*sp+x]=pattern==0?37:pattern==1?(x+y)%2:
                        pattern==2?(x/4+y/3)%7:pattern==3?rng()%8:rng()%256;
            auto saved=src;
            std::vector<uint8_t> a(dp*h*Factor+16,0xb9),b=a;
            check(eastwood_v41_scale(Factor,a.data()+pad,dp,data,sp,1,w,h,3)==0);
            const auto actual=[&](Row row) {
                std::fill(b.begin(),b.end(),0xb9);
                bitmap<Factor>(b.data()+pad,dp,data,sp,w,h,row);
                check(a==b && src==saved);
            };
#ifdef EASTWOOD_SIMD_X86_TARGETS
            const auto backend=eastwood::simd::selectedBackend();
            if(w>=34 && (backend==eastwood::simd::Backend::avx2 || backend==eastwood::simd::Backend::avx512))
                actual(rowAvx2<Factor>);
            if(w>=66 && eastwood::simd::supportsAvx512Vbmi())
                actual(rowVbmi<Factor>);
#endif
            (void)actual;
            std::fill(b.begin(),b.end(),0xb9);
            if (tryBitmap<Factor>(b.data()+pad,dp,data,sp,w,h))
                check(a==b && src==saved);
            // Exercise the real public bitmap API as well as direct kernels.
            std::fill(b.begin(),b.end(),0xb9);
            eastwood::scale(Factor==2?eastwood::Scale2X:eastwood::Scale3X,
                            b.data()+pad,dp,data,sp,1,w,h);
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

template<unsigned Factor>
void bench()
{
    for (std::size_t w : {64u,128u,320u,640u})
      for (std::size_t pad : {0u,1u})
        for (unsigned pattern : {0u,1u}) {
            constexpr std::size_t h=128;
            const auto sp=w+pad,dp=Factor*w+pad;
            std::vector<uint8_t> src(sp*h+16),dst(dp*h*Factor+16);
            auto* data=src.data()+pad;
            auto* out=dst.data()+pad;
            for (std::size_t y=0;y<h;++y)
                for (std::size_t x=0;x<w;++x)
                    data[y*sp+x]=pattern?static_cast<uint8_t>((x*73+y*19)^(x*y)):
                                             static_cast<uint8_t>((x/4+y/5)%7);
            const unsigned opt=((reinterpret_cast<std::uintptr_t>(data)|reinterpret_cast<std::uintptr_t>(out)|sp|dp)&15)?1:0;
            const double old=measure([&]{check(eastwood_v41_scale(Factor,out,dp,data,sp,1,w,h,opt)==0);},w*h);
            const auto row=selectRow<Factor>(w);
            if(!row) continue;
            const double simd=measure([&]{bitmap<Factor>(out,dp,data,sp,w,h,row);},w*h);
            std::printf("Scale%ux %zux%zu pad=%zu pattern=%u: %.3f/%.3f ns (%.2fx)\n",
                        Factor,w,h,pad,pattern,old,simd,old/simd);
        }
}
}
int main(int argc,char** argv)
{
    if(argc==2 && std::string_view(argv[1])=="--bench") {bench<2>();bench<3>();}
    else {parity<2>();parity<3>();std::puts("Indexed Scale2x/3x upstream parity passed");}
}
