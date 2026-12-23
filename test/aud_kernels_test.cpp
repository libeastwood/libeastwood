#include "../src/AudKernels.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string_view>
#include <vector>

namespace {
using namespace eastwood::aud;
void check(bool ok) { if (!ok) {std::fputs("AUD kernel mismatch\n",stderr);std::exit(1);} }

struct RefState {
    int predictor=0,index=0;
    uint16_t next(unsigned code) noexcept {
        const int magnitude=code&7;
        const int delta=((2*magnitude+1)*imaSteps[index])>>3;
        predictor=std::clamp(predictor+((code&8)?-delta:delta),-32768,32767);
        index=std::clamp(index+adjustments[magnitude],0,88);
        return static_cast<uint16_t>(predictor);
    }
};

template<unsigned Channels>
void refIma(const uint8_t* src,std::size_t size,uint8_t* dst,std::array<RefState,2>& s) {
    for (std::size_t i=0;i<size;i+=Channels)
        for (unsigned shift:{0,4})
            for (unsigned c=0;c<Channels;++c) {
                putLE(dst,s[c].next((src[i+c]>>shift)&15));dst+=2;
            }
}

template<unsigned Bits>
void testDelta() {
    std::mt19937 rng(1245+Bits);
    const auto b=eastwood::simd::selectedBackend();
    for (int sample=0;sample<256;++sample)
        for (std::size_t n=1;n<=64;++n)
            for (unsigned pattern=0;pattern<7;++pattern) {
                std::vector<uint8_t> src(n);
                for (auto& x:src)
                    x=pattern==0?0:pattern==1?255:pattern==2?0x88:pattern==3?0x3c:pattern==4?0xf0:pattern==5?0xaa:static_cast<uint8_t>(rng());
                std::vector<uint8_t> a(n*8/Bits+2,0x71),v=a;
                const auto final=deltaScalar<Bits>(src.data(),n,a.data()+1,sample);
#ifdef EASTWOOD_SIMD_X86_TARGETS
                if (b==eastwood::simd::Backend::avx2 || b==eastwood::simd::Backend::avx512) {
                    check(deltaAvx2<Bits>(src.data(),n,v.data()+1,sample)==final && a==v);
                }
#endif
                std::fill(v.begin(),v.end(),0x71);
                check(decodeDelta<Bits>(src.data(),n,v.data()+1,sample)==final && a==v);
            }
    (void)b;
}

void testIma() {
    for (int index=0;index<89;++index)
        for (unsigned code=0;code<16;++code)
            for (int predictor:{-32768,-30000,-1,0,1,30000,32767}) {
                RefState r{predictor,index};ImaState s{predictor,index};
                check(r.next(code)==s.next(code) && r.index==s.index && r.predictor==s.predictor);
            }
    std::mt19937 rng(791);
    for (unsigned c:{1u,2u}) {
        std::array<RefState,2> r{};
        std::array<ImaState,2> s{};
        for (std::size_t n=c;n<=2048;n+=c) {
            std::vector<uint8_t> src(n),a(4*n+2,0x71),b=a;
            for (auto& x:src)x=static_cast<uint8_t>(rng());
            if(c==1)refIma<1>(src.data(),n,a.data()+1,r);
            else refIma<2>(src.data(),n,a.data()+1,r);
            decodeIma(src.data(),n,b.data()+1,s,c);
            check(a==b);
            for(unsigned ch=0;ch<c;++ch)check(r[ch].predictor==s[ch].predictor && r[ch].index==s[ch].index);
        }
    }
}
template<class F>
double measure(F fn,std::size_t samples) {
    std::array<double,5> runs{};
    const auto rounds=std::max(std::size_t{1},std::size_t{2'000'000}/samples);
    for(auto& t:runs){
        const auto start=std::chrono::steady_clock::now();
        for(std::size_t i=0;i<rounds;++i) {
            fn();
#if defined(__GNUC__) || defined(__clang__)
            asm volatile("" ::: "memory");
#endif
        }
        t=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/(rounds*samples);
    }
    std::sort(runs.begin(),runs.end());return runs[2];
}
template<unsigned Bits>
void benchDelta() {
    std::mt19937 rng(53+Bits);
    for(std::size_t n:{8u,16u,32u,64u})
        for(unsigned pattern:{0u,1u,2u}){
            std::vector<uint8_t> src(n),out(n*8/Bits);
            for(auto& x:src)x=pattern==0?0:pattern==1?0xff:static_cast<uint8_t>(rng());
            const auto a=measure([&]{deltaScalar<Bits>(src.data(),n,out.data(),128);},out.size());
#ifdef EASTWOOD_SIMD_X86_TARGETS
            const auto b=eastwood::simd::selectedBackend();
            if(b==eastwood::simd::Backend::avx2 || b==eastwood::simd::Backend::avx512) {
                const auto v=measure([&]{deltaAvx2<Bits>(src.data(),n,out.data(),128);},out.size());
                std::printf("SND1 %u-bit n=%zu pattern=%u %.3f/%.3f ns (%.2fx)\n",Bits,n,pattern,a,v,a/v);
            }
#else
            (void)a;
#endif
        }
}
template<unsigned C>
void benchIma() {
    std::mt19937 rng(678);
    for(std::size_t n:{64u,256u,4096u,16382u}) {
        std::vector<uint8_t> src(n),out(4*n);
        for(auto& x:src)x=static_cast<uint8_t>(rng());
        const auto a=measure([&]{std::array<RefState,2> s{};refIma<C>(src.data(),n,out.data(),s);},2*n);
        const auto b=measure([&]{std::array<ImaState,2> s{};decodeIma(src.data(),n,out.data(),s,C);},2*n);
        std::printf("IMA %u-ch n=%zu %.3f/%.3f ns (%.2fx)\n",C,n,a,b,a/b);
    }
}
}
int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--bench"){benchDelta<2>();benchDelta<4>();benchIma<1>();benchIma<2>();}
    else {testIma();testDelta<2>();testDelta<4>();std::puts("AUD kernel bit parity passed");}
}
