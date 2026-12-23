#include "../src/PaletteKernels.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

using namespace eastwood;
using namespace eastwood::palette_kernels;

namespace {
using Expand = void (*)(const uint8_t*, Color*, std::size_t) noexcept;
using Pack = void (*)(const Color*, uint8_t*, std::size_t) noexcept;
using Remap = bool (*)(uint8_t*, std::size_t, const std::array<uint8_t,16>&) noexcept;

bool colorsEqual(const std::vector<Color>& a, const std::vector<Color>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
        [](const Color& x, const Color& y) {
            return x.r == y.r && x.g == y.g && x.b == y.b && x.unused == y.unused;
        });
}

template<unsigned Shift>
bool checkPalette(Expand exp, Pack pk)
{
    const Color sentinel{0x12,0x34,0x56,0x78};
    for (std::size_t n = 0; n <= 513; ++n) {
        for (std::size_t off = 0; off < 4; ++off) {
            std::vector<uint8_t> rgb(3*n + off + 8, 0xcd);
            for (std::size_t i = 0; i < 3*n; ++i)
                rgb[off+i] = static_cast<uint8_t>(i*73 + n*19 + off);
            std::vector<Color> expected(n+off+4, sentinel), actual = expected;
            expandScalar<Shift>(rgb.data()+off, expected.data()+off, n);
            exp(rgb.data()+off, actual.data()+off, n);
            if (!colorsEqual(expected, actual))
                return false;
            // Arbitrary unused byte must not leak into the PAL output.
            for (std::size_t i = 0; i < n; ++i)
                actual[off+i].unused = static_cast<uint8_t>(i*61+n);
            std::vector<uint8_t> a(rgb.size(), 0xa5), b = a;
            packScalar<Shift>(actual.data()+off, a.data()+off, n);
            pk(actual.data()+off, b.data()+off, n);
            if (a != b)
                return false;
        }
    }
    return true;
}

bool checkRemap(Remap rem)
{
    std::array<uint8_t,16> table{};
    for (unsigned i = 0; i < 16; ++i)
        table[i] = static_cast<uint8_t>(17*i+3);
    for (std::size_t n = 0; n <= 257; ++n) {
        std::vector<uint8_t> orig(n+9, 0xff);
        for (std::size_t i = 0; i < n; ++i)
            orig[i+3] = static_cast<uint8_t>((i*13+n)%16);
        // All-valid plus an invalid index at every possible position.
        for (std::size_t bad = 0; bad <= n; ++bad) {
            auto a = orig;
            if (bad < n)
                a[3+bad] = static_cast<uint8_t>(16 + (n+bad)%240);
            auto b = a;
            const bool expected = remapScalar(a.data()+3,n,table);
            if (rem(b.data()+3,n,table) != expected ||
                expected != (bad == n) || a != b)
                return false;
        }
    }
    return true;
}

// Measure the same operations against the original optimizable scalar loops.
// Indirect calls and a compiler barrier keep every invocation observable.
template<class F>
double measure(F fn, std::size_t count)
{
    constexpr std::size_t work = 8'000'000;
    const auto rounds = std::max(std::size_t{1}, work/count);
    std::array<double,5> runs{};
    for (auto& t : runs) {
        const auto start = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i < rounds; ++i) {
            fn();
#if defined(__GNUC__) || defined(__clang__)
            asm volatile("" ::: "memory");
#endif
        }
        t = std::chrono::duration<double,std::nano>(
            std::chrono::steady_clock::now()-start).count()/(rounds*count);
    }
    std::sort(runs.begin(),runs.end());
    return runs[2];
}

void bench()
{
    for (std::size_t n : {16u,64u,256u,4096u}) {
        std::vector<uint8_t> rgb(3*n,0x9b), dst(3*n), pixels(n,3);
        std::vector<Color> colors(n);
        std::array<uint8_t,16> table{};
        for (unsigned i = 0; i < 16; ++i)
            table[i] = static_cast<uint8_t>((i+7)%16);
        const double es = measure([&]{expandScalar<2>(rgb.data(),colors.data(),n);},n);
        const double ev = measure([&]{expand<2>(rgb.data(),colors.data(),n);},n);
        const double ps = measure([&]{packScalar<2>(colors.data(),dst.data(),n);},n);
        const double pv = measure([&]{pack<2>(colors.data(),dst.data(),n);},n);
        const double rs = measure([&]{remapScalar(pixels.data(),n,table);},n);
        const double rv = measure([&]{remap(pixels.data(),n,table);},n);
        std::printf("%zu colors: expand %.3f/%.3f ns (%.2fx), pack %.3f/%.3f ns (%.2fx), remap %.3f/%.3f ns (%.2fx)\n",
            n,es,ev,es/ev,ps,pv,ps/pv,rs,rv,rs/rv);
    }
}
}

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--bench") {
        bench();
        return 0;
    }
    auto check = [](const char* name, Expand e0, Expand e2, Pack p0, Pack p2, Remap r) {
        if (!checkPalette<0>(e0,p0) || !checkPalette<2>(e2,p2) || !checkRemap(r)) {
            std::fprintf(stderr,"%s palette kernel mismatch\n",name);
            std::exit(1);
        }
        std::printf("%s: all expansion, packing and invalid-remap cases passed\n",name);
    };
    check("dispatch",expand<0>,expand<2>,pack<0>,pack<2>,remap);
#ifdef EASTWOOD_SIMD_X86_TARGETS
    const auto backend = simd::selectedBackend();
    if (backend == simd::Backend::avx2 || backend == simd::Backend::avx512)
        check("AVX2",expandAvx2<0>,expandAvx2<2>,packAvx2<0>,packAvx2<2>,remapAvx2);
    if (backend == simd::Backend::avx512)
        if (!checkRemap(remapAvx512)) return 1;
    if (simd::supportsAvx512Vbmi())
        check("VBMI",expandVbmi<0>,expandVbmi<2>,packVbmi<0>,packVbmi<2>,remapAvx512);
#endif
    return 0;
}
