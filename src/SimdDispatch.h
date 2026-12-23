#ifndef EASTWOOD_SIMD_DISPATCH_H
#define EASTWOOD_SIMD_DISPATCH_H

#ifdef LIBEASTWOOD_HAVE_CPUINFO
#include <cpuinfo.h>
#endif

#if (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER) && \
    (defined(__i386__) || defined(__x86_64__))
#include <immintrin.h>
#define EASTWOOD_SIMD_X86_TARGETS 1
#endif

namespace eastwood::simd {

enum class Backend { scalar, sse2, avx2, avx512, standard };

struct Capabilities {
    Backend backend = Backend::scalar;
    bool avx512vbmi = false;
};

static inline const Capabilities& capabilities() noexcept
{
    // Initialization is thread-safe; no mutable dispatch state after selection.
    static const Capabilities result = []() -> Capabilities {
#ifdef EASTWOOD_SIMD_X86_TARGETS
        __builtin_cpu_init();
        bool sse2 = __builtin_cpu_supports("sse2") != 0;
        bool avx2 = __builtin_cpu_supports("avx2") != 0;
        bool avx512 = __builtin_cpu_supports("avx512f") != 0 &&
                      __builtin_cpu_supports("avx512bw") != 0;
        bool vbmi = __builtin_cpu_supports("avx512vbmi") != 0;
#ifdef LIBEASTWOOD_HAVE_CPUINFO
        // DrakXtools/cpuinfo, not the unrelated Google cpuinfo library.
        // Require the compiler's OS-aware feature check as an independent guard.
        auto* cpu = cpuinfo_new();
        if (!cpu)
            return {};
        sse2 = sse2 && cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_SSE2) == 1;
        avx2 = avx2 && cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_AVX2) == 1;
        avx512 = avx512 && cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_AVX512F) == 1 &&
                           cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_AVX512BW) == 1;
#ifdef LIBEASTWOOD_HAVE_CPUINFO_VBMI
        vbmi = vbmi && cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_AVX512VBMI) == 1;
#else
        // Do not bypass the explicitly requested CPUinfo security/OS-state
        // check with an older SDK that cannot report this feature.
        vbmi = false;
#endif
        cpuinfo_destroy(cpu);
#endif
        if (sse2 && avx2 && avx512) return {Backend::avx512, vbmi};
        if (sse2 && avx2) return {Backend::avx2, false};
        if (sse2) {
#ifdef EASTWOOD_PCM_STD_SIMD
            return {Backend::standard, false};
#else
            return {Backend::sse2, false};
#endif
        }
#elif defined(EASTWOOD_PCM_STD_SIMD)
        return {Backend::standard, false};
#endif
        return {};
    }();
    return result;
}

static inline Backend selectedBackend() noexcept
{
    return capabilities().backend;
}

static inline bool supportsAvx512Vbmi() noexcept
{
    return capabilities().avx512vbmi;
}

} // namespace eastwood::simd
#endif
