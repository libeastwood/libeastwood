#include "../src/ShpFormat2Kernels.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string_view>
#include <vector>

using namespace eastwood::shp_format2;

namespace {

// Independent copy of the original per-pixel decoder.
Result reference(std::span<const uint8_t> encoded, std::span<uint8_t> output)
{
    std::size_t read = 0, written = 0;
    while (read < encoded.size()) {
        const auto pixel = encoded[read++];
        if (pixel != 0) {
            if (written == output.size()) return Result::literalOverflow;
            output[written++] = pixel;
            continue;
        }
        if (read == encoded.size()) return Result::truncatedRun;
        const auto transparent = encoded[read++];
        if (transparent == 0) break;
        if (transparent > output.size()-written) return Result::runOverflow;
        std::fill_n(output.data()+written,transparent,uint8_t{0});
        written += transparent;
    }
    if (written < output.size())
        std::fill(output.begin()+written,output.end(),uint8_t{0});
    return Result::ok;
}

bool equal(std::span<const uint8_t> encoded, std::size_t size, Copy copy)
{
    std::vector<uint8_t> a(size+8,0xa5), b=a;
    auto x = std::span(a).subspan(3,size);
    auto y = std::span(b).subspan(3,size);
    const auto expected = reference(encoded,x);
    const auto actual = decode(encoded,y,copy);
    if (expected != actual || a != b) return false;
    std::fill(b.begin(),b.end(),uint8_t{0xa5});
    return decode(encoded,y) == expected && a == b;
}

bool check(Copy copy)
{
    // All zero positions in a literal run around every vector boundary.
    for (std::size_t n=0; n<=257; ++n) {
        for (std::size_t zero=0; zero<=n; ++zero) {
            std::vector<uint8_t> src(n+2,7);
            src.back() = 0;
            if (zero<n) src[zero]=0;
            for (auto out : {n/2,n,n+8})
                if (!equal(std::span(src).subspan(1,n),out,copy))
                    return false;
        }
    }
    std::mt19937 rng(0xE457);
    for (unsigned i=0; i<20'000; ++i) {
        std::vector<uint8_t> src(rng()%300);
        for (auto& v : src)
            v = (rng()%4 == 0) ? 0 : static_cast<uint8_t>(rng());
        if (!equal(src,rng()%513,copy)) return false;
    }
    // A maximal transparent run, early end, trailing zero, and literal overflow.
    for (auto src : {std::vector<uint8_t>{0,255,1,0,0,99},
                     std::vector<uint8_t>{1,0}, std::vector<uint8_t>{1,2,3},
                     std::vector<uint8_t>{0,0,1,2,3}})
        for (std::size_t n : {0,1,2,254,255,256,257,512})
            if (!equal(src,n,copy)) return false;
    return true;
}

template<class F>
double measure(F f, std::size_t n)
{
    const auto rounds = std::max(std::size_t{1},std::size_t{8'000'000}/n);
    std::array<double,5> runs{};
    for (auto& t : runs) {
        const auto start = std::chrono::steady_clock::now();
        for (std::size_t i=0;i<rounds;++i) {
            if (f()!=Result::ok) std::abort();
#if defined(__GNUC__) || defined(__clang__)
            asm volatile("" ::: "memory");
#endif
        }
        t=std::chrono::duration<double,std::nano>(
            std::chrono::steady_clock::now()-start).count()/(rounds*n);
    }
    std::sort(runs.begin(),runs.end());
    return runs[2];
}

void bench()
{
    for (std::size_t literals : {1u,4u,8u,16u,32u,64u,256u}) {
        std::vector<uint8_t> stream;
        std::size_t size=0;
        while (size<16384) {
            for (std::size_t i=0;i<literals;++i) stream.push_back(static_cast<uint8_t>(i%255+1));
            stream.push_back(0);stream.push_back(5);
            size+=literals+5;
        }
        std::vector<uint8_t> a(size),b(size);
        const auto s=measure([&]{return reference(stream,a);},size);
        const auto v=measure([&]{return decode(stream,b);},size);
        if (a!=b) std::abort();
        std::printf("%zu literals, 5 transparent: %.3f/%.3f ns/pixel (%.2fx)\n",literals,s,v,s/v);
    }
}
}

int main(int argc,char** argv)
{
    if (argc==2 && std::string_view(argv[1])=="--bench") {bench();return 0;}
    if (!check(nullptr) || !check(selectCopy())) return 1;
#ifdef EASTWOOD_SIMD_X86_TARGETS
    const auto backend=eastwood::simd::selectedBackend();
    if ((backend==eastwood::simd::Backend::avx2 || backend==eastwood::simd::Backend::avx512)
        && !check(copyAvx2)) return 1;
    if (backend==eastwood::simd::Backend::avx512 && !check(copyAvx512)) return 1;
#endif
    std::puts("Format2 parity: all valid and malformed cases passed");
    return 0;
}
