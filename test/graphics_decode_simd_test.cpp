#include "../src/GraphicsDecodeKernels.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

using namespace eastwood::graphics_decode;

namespace {
void require(bool ok)
{
    if (!ok) { std::fputs("graphics decode mismatch\n",stderr); std::exit(1); }
}

void parity()
{
    for (std::size_t n=0; n<=513; ++n) {
        for (std::size_t offset=0; offset<8; ++offset) {
            std::vector<uint8_t> src(n+offset+8), orig(src.size());
            for (std::size_t i=0;i<src.size();++i) {
                src[i]=static_cast<uint8_t>(i*37+n);
                orig[i]=static_cast<uint8_t>(i*71+offset);
            }
            auto a=orig,b=orig;
            xorCopyScalar(a.data()+offset,src.data()+offset,n);
            xorCopy(b.data()+offset,src.data()+offset,n);
            require(a==b);
            for (unsigned value : {0u,1u,127u,128u,255u}) {
                a=orig;b=orig;
                xorFillScalar(a.data()+offset,n,static_cast<uint8_t>(value));
                xorFill(b.data()+offset,n,static_cast<uint8_t>(value));
                require(a==b);
            }
#ifdef EASTWOOD_SIMD_X86_TARGETS
            auto backend=eastwood::simd::selectedBackend();
            if (backend==eastwood::simd::Backend::avx2 || backend==eastwood::simd::Backend::avx512) {
                a=orig;b=orig;
                xorCopyScalar(a.data()+offset,src.data()+offset,n);
                xorCopyAvx2(b.data()+offset,src.data()+offset,n);
                require(a==b);
                xorFillScalar(a.data()+offset,n,213);
                xorFillAvx2(b.data()+offset,n,213);
                require(a==b);
            }
            if (backend==eastwood::simd::Backend::avx512) {
                a=orig;b=orig;
                xorCopyScalar(a.data()+offset,src.data()+offset,n);
                xorCopyAvx512(b.data()+offset,src.data()+offset,n);
                require(a==b);
                xorFillScalar(a.data()+offset,n,213);
                xorFillAvx512(b.data()+offset,n,213);
                require(a==b);
            }
#endif
        }
        // The legacy pointer entry point can alias the command buffer.
        // Exercise both directions, self-alias and exact adjacency.
        for (std::size_t distance : {0u,1u,7u,16u,32u,63u,64u,128u,512u}) {
            std::vector<uint8_t> a(n+distance+8);
            for (std::size_t i=0;i<a.size();++i) a[i]=static_cast<uint8_t>(i*17+n);
            auto b=a;
            for (std::size_t d : {std::size_t{0},distance}) {
                const auto s=distance-d;
                xorCopyScalar(a.data()+d+3,a.data()+s+3,n);
                xorCopy(b.data()+d+3,b.data()+s+3,n);
                require(a==b);
            }
        }
    }
    for (std::size_t n=0;n<=513;++n) {
        for (std::size_t period=0;period<=80;++period) {
            constexpr std::size_t start=3;
            std::vector<uint8_t> init(n+period+12);
            for (std::size_t i=0;i<init.size();++i)
                init[i]=static_cast<uint8_t>(i*43+n+period);
            auto a=init,b=init;
            repeatScalar(a.data(),start+period,start,n);
            repeat(b.data(),start+period,start,n);
            require(a==b);
            a=init;b=init;
            repeatScalar(a.data(),start,start+period,n);
            repeat(b.data(),start,start+period,n);
            require(a==b);
#ifdef EASTWOOD_SIMD_X86_TARGETS
            auto backend=eastwood::simd::selectedBackend();
            const bool small=period==2 || period==4 || period==8 || period==16;
            if (n>=32 && (small || period==32) &&
                (backend==eastwood::simd::Backend::avx2 || backend==eastwood::simd::Backend::avx512)) {
                a=init;b=init;
                repeatScalar(a.data(),start+period,start,n);
                repeatAvx2(b.data()+start+period,b.data()+start,n,period);
                require(a==b);
            }
            if (n>=64 && small && backend==eastwood::simd::Backend::avx512) {
                a=init;b=init;
                repeatScalar(a.data(),start+period,start,n);
                repeatAvx512(b.data()+start+period,b.data()+start,n,period);
                require(a==b);
            }
#endif
        }
    }
    std::puts("Format40 XOR and Format80 copy: parity, tails and overlap passed");
}

template<class F>
double measure(F fn,std::size_t n)
{
    const auto rounds=std::max(std::size_t{1},std::size_t{16'000'000}/n);
    std::array<double,5> runs{};
    for(auto& t:runs) {
        const auto start=std::chrono::steady_clock::now();
        for(std::size_t i=0;i<rounds;++i) {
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

void bench()
{
    for(std::size_t n : {64u,128u,257u,513u,1024u,2048u,4096u,16384u}) {
        std::vector<uint8_t> a(n+32,37),b(n,91);
        const double xs=measure([&]{xorCopyScalar(a.data()+3,b.data(),n);},n);
        const double xv=measure([&]{xorCopy(a.data()+3,b.data(),n);},n);
        const double fs=measure([&]{xorFillScalar(a.data()+5,n,213);},n);
        const double fv=measure([&]{xorFill(a.data()+5,n,213);},n);
        std::printf("%zu bytes: xor copy %.3f/%.3f ns (%.2fx), fill %.3f/%.3f ns (%.2fx)\n",
                    n,xs,xv,xs/xv,fs,fv,fs/fv);
        for(std::size_t period : {2u,4u,8u,16u,32u}) {
            const double rs=measure([&]{repeatScalar(a.data(),period,0,n);},n);
            const double rv=measure([&]{repeat(a.data(),period,0,n);},n);
            std::printf("  repeat %zu: %.3f/%.3f ns (%.2fx)\n",period,rs,rv,rs/rv);
        }
    }
}
}
int main(int argc,char** argv)
{
    if(argc==2 && std::string_view(argv[1])=="--bench") bench();
    else parity();
}
