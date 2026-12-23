// Internal C-callable dispatch for the legacy FMOPL C renderer.
#include "../SimdDispatch.h"

#if defined(EASTWOOD_SIMD_X86_TARGETS) && !defined(_WIN32)
extern "C" __attribute__((visibility("hidden")))
int eastwood_opl_avx2_available() noexcept
{
    const auto backend=eastwood::simd::selectedBackend();
    return backend==eastwood::simd::Backend::avx2 ||
           backend==eastwood::simd::Backend::avx512;
}
extern "C" __attribute__((visibility("hidden")))
int eastwood_opl_avx512_available() noexcept
{
    return eastwood::simd::selectedBackend()==eastwood::simd::Backend::avx512;
}
#endif
