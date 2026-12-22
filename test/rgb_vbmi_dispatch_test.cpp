#include "../src/RgbVbmiKernels.h"
#include <cstdio>
#include <cstring>

#ifdef EASTWOOD_RGB_VBMI_X86
namespace {
enum class Mode { allow, denyVbmi, denyF, denyBw, noCpu };
Mode mode = Mode::allow;
unsigned created = 0, destroyed = 0, vbmiChecks = 0;
alignas(void*) unsigned char token;
}

// Only the three API functions used by the shared dispatch are needed.
// No CPUinfo library is linked: exercise its negative answers deterministically.
extern "C" cpuinfo_t* cpuinfo_new(void)
{
    ++created;
    return mode == Mode::noCpu ? nullptr : reinterpret_cast<cpuinfo_t*>(&token);
}

extern "C" void cpuinfo_destroy(cpuinfo_t*)
{
    ++destroyed;
}

extern "C" int cpuinfo_can_use_feature(cpuinfo_t*, int feature)
{
    switch (feature) {
    case CPUINFO_FEATURE_X86_AVX512VBMI:
        ++vbmiChecks;
        return mode != Mode::denyVbmi;
    case CPUINFO_FEATURE_X86_AVX512F: return mode != Mode::denyF;
    case CPUINFO_FEATURE_X86_AVX512BW: return mode != Mode::denyBw;
    default: return 1;
    }
}
#endif

int main(int argc, char** argv)
{
#ifdef EASTWOOD_RGB_VBMI_X86
    if (argc != 2) return 1;
    if (!std::strcmp(argv[1], "deny-vbmi")) mode = Mode::denyVbmi;
    else if (!std::strcmp(argv[1], "deny-f")) mode = Mode::denyF;
    else if (!std::strcmp(argv[1], "deny-bw")) mode = Mode::denyBw;
    else if (!std::strcmp(argv[1], "no-cpu")) mode = Mode::noCpu;
    else if (std::strcmp(argv[1], "allow")) return 1;

    __builtin_cpu_init();
    const bool base512 = __builtin_cpu_supports("sse2") &&
                         __builtin_cpu_supports("avx2") &&
                         __builtin_cpu_supports("avx512f") &&
                         __builtin_cpu_supports("avx512bw");
    const bool baseVbmi = __builtin_cpu_supports("avx512vbmi") != 0;
    const bool want512 = base512 && mode != Mode::noCpu &&
                         mode != Mode::denyF && mode != Mode::denyBw;
    const bool wantVbmi = want512 && baseVbmi && mode != Mode::denyVbmi;
    const auto backend = eastwood::simd::selectedBackend();
    const bool vbmi = eastwood::rgb_vbmi::supported();
    if (vbmi != wantVbmi ||
        (backend == eastwood::simd::Backend::avx512) != want512 ||
        (mode == Mode::noCpu && backend != eastwood::simd::Backend::scalar) ||
        eastwood::rgb_vbmi::supported() != vbmi ||
        created != 1 || destroyed != (mode == Mode::noCpu ? 0u : 1u) ||
        vbmiChecks != (mode != Mode::noCpu && baseVbmi ? 1u : 0u)) {
        std::fprintf(stderr, "Unexpected CPUinfo dispatch for fixture %s\n", argv[1]);
        return 1;
    }
    std::printf("%s: AVX512=%d VBMI=%d\n", argv[1], want512, vbmi);
#else
    (void)argc;
    (void)argv;
    if (eastwood::simd::supportsAvx512Vbmi()) return 1;
#endif
    return 0;
}
