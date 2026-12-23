// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include "IndexedScaleKernels.h"
#include "eastwood/scaler/scalebit.h"
#include "eastwood/scaler/scale2x.h"
#include "eastwood/scaler/scale3x.h"

#include <new>

extern "C" {
#include "scale2x-upstream/scale2x.h"
#include "scale2x-upstream/scale3x.h"
#include "scale2x-upstream/scalebit.h"
}
#undef scale
#undef scale_precondition

namespace eastwood {
namespace {
unsigned upstreamScale(Scaler mode)
{
    switch (mode) {
    case Scale2X:  return 2;
    case Scale2X3: return 203;
    case Scale2X4: return 204;
    case Scale3X:  return 3;
    case Scale4X:  return 4;
    default:       return 0;
    }
}
}

bool scale_precondition(Scaler mode, uint8_t bpp, uint16_t width, uint16_t height)
{
    return eastwood_v41_scale_precondition(upstreamScale(mode), bpp, width, height) == 0;
}

void scale(Scaler mode, uint8_t* dst, uint16_t dstPitch, const uint8_t* src,
           uint16_t srcPitch, uint8_t bpp, uint16_t width, uint16_t height)
{
    if (!scale_precondition(mode, bpp, width, height))
        return;

#ifdef EASTWOOD_SIMD_X86_TARGETS
    // Wide unaligned row kernels for all supported pixel sizes.
    const auto accelerated=[&]<unsigned Bytes>() {
        if (mode == Scale2X) return indexed_scale::tryBitmap<2,Bytes>(dst, dstPitch, src, srcPitch, width, height);
        if (mode == Scale3X) return indexed_scale::tryBitmap<3,Bytes>(dst, dstPitch, src, srcPitch, width, height);
        return false;
    };
    if ((bpp == 1 && accelerated.template operator()<1>()) ||
        (bpp == 2 && accelerated.template operator()<2>()) ||
        (bpp == 4 && accelerated.template operator()<4>()))
        return;
#endif

    unsigned options = 0;
    // SIMD loads require both bitmap bases and every row to be aligned.
    const auto alignMask = SCALE2X_ALIGN_SIZE - 1;
    if (((reinterpret_cast<std::uintptr_t>(src) | reinterpret_cast<std::uintptr_t>(dst) |
          srcPitch | dstPitch) & alignMask) != 0)
        options |= SCALE2X_OPT_NOVECT;

    if (eastwood_v41_scale(upstreamScale(mode), dst, dstPitch, src, srcPitch,
                          bpp, width, height, options) != 0)
        throw std::bad_alloc();
}
}

// Keep the former row symbols available to existing binaries even though only
// the bitmap API is installed. The legacy MMX names now use the scalar kernel.
#undef scale2x_8_def
void scale2x_8_def(uint8_t* dst0, uint8_t* dst1, const uint8_t* src0, const uint8_t* src1, const uint8_t* src2, uint32_t count)
{
    eastwood_v41_scale2x_8_def(dst0, dst1, src0, src1, src2, count);
}
#undef scale2x_16_def
void scale2x_16_def(uint16_t* dst0, uint16_t* dst1, const uint16_t* src0, const uint16_t* src1, const uint16_t* src2, uint32_t count)
{
    eastwood_v41_scale2x_16_def(dst0, dst1, src0, src1, src2, count);
}
#undef scale2x_32_def
void scale2x_32_def(uint32_t* dst0, uint32_t* dst1, const uint32_t* src0, const uint32_t* src1, const uint32_t* src2, uint32_t count)
{
    eastwood_v41_scale2x_32_def(dst0, dst1, src0, src1, src2, count);
}
#undef scale2x3_8_def
void scale2x3_8_def(uint8_t* dst0, uint8_t* dst1, uint8_t* dst2, const uint8_t* src0, const uint8_t* src1, const uint8_t* src2, uint32_t count)
{
    eastwood_v41_scale2x3_8_def(dst0, dst1, dst2, src0, src1, src2, count);
}
#undef scale2x3_16_def
void scale2x3_16_def(uint16_t* dst0, uint16_t* dst1, uint16_t* dst2, const uint16_t* src0, const uint16_t* src1, const uint16_t* src2, uint32_t count)
{
    eastwood_v41_scale2x3_16_def(dst0, dst1, dst2, src0, src1, src2, count);
}
#undef scale2x3_32_def
void scale2x3_32_def(uint32_t* dst0, uint32_t* dst1, uint32_t* dst2, const uint32_t* src0, const uint32_t* src1, const uint32_t* src2, uint32_t count)
{
    eastwood_v41_scale2x3_32_def(dst0, dst1, dst2, src0, src1, src2, count);
}
#undef scale2x4_8_def
void scale2x4_8_def(uint8_t* dst0, uint8_t* dst1, uint8_t* dst2, uint8_t* dst3, const uint8_t* src0, const uint8_t* src1, const uint8_t* src2, uint32_t count)
{
    eastwood_v41_scale2x4_8_def(dst0, dst1, dst2, dst3, src0, src1, src2, count);
}
#undef scale2x4_16_def
void scale2x4_16_def(uint16_t* dst0, uint16_t* dst1, uint16_t* dst2, uint16_t* dst3, const uint16_t* src0, const uint16_t* src1, const uint16_t* src2, uint32_t count)
{
    eastwood_v41_scale2x4_16_def(dst0, dst1, dst2, dst3, src0, src1, src2, count);
}
#undef scale2x4_32_def
void scale2x4_32_def(uint32_t* dst0, uint32_t* dst1, uint32_t* dst2, uint32_t* dst3, const uint32_t* src0, const uint32_t* src1, const uint32_t* src2, uint32_t count)
{
    eastwood_v41_scale2x4_32_def(dst0, dst1, dst2, dst3, src0, src1, src2, count);
}
#if defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
void scale2x_8_mmx(uint8_t* dst0, uint8_t* dst1, const uint8_t* src0, const uint8_t* src1, const uint8_t* src2, uint32_t count)
{
    eastwood_v41_scale2x_8_def(dst0, dst1, src0, src1, src2, count);
}
#endif
#if defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
void scale2x_16_mmx(uint16_t* dst0, uint16_t* dst1, const uint16_t* src0, const uint16_t* src1, const uint16_t* src2, uint32_t count)
{
    eastwood_v41_scale2x_16_def(dst0, dst1, src0, src1, src2, count);
}
#endif
#if defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
void scale2x_32_mmx(uint32_t* dst0, uint32_t* dst1, const uint32_t* src0, const uint32_t* src1, const uint32_t* src2, uint32_t count)
{
    eastwood_v41_scale2x_32_def(dst0, dst1, src0, src1, src2, count);
}
#endif
#if defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
void scale2x3_8_mmx(uint8_t* dst0, uint8_t* dst1, uint8_t* dst2, const uint8_t* src0, const uint8_t* src1, const uint8_t* src2, uint32_t count)
{
    eastwood_v41_scale2x3_8_def(dst0, dst1, dst2, src0, src1, src2, count);
}
#endif
#if defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
void scale2x3_16_mmx(uint16_t* dst0, uint16_t* dst1, uint16_t* dst2, const uint16_t* src0, const uint16_t* src1, const uint16_t* src2, uint32_t count)
{
    eastwood_v41_scale2x3_16_def(dst0, dst1, dst2, src0, src1, src2, count);
}
#endif
#if defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
void scale2x3_32_mmx(uint32_t* dst0, uint32_t* dst1, uint32_t* dst2, const uint32_t* src0, const uint32_t* src1, const uint32_t* src2, uint32_t count)
{
    eastwood_v41_scale2x3_32_def(dst0, dst1, dst2, src0, src1, src2, count);
}
#endif
#if defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
void scale2x4_8_mmx(uint8_t* dst0, uint8_t* dst1, uint8_t* dst2, uint8_t* dst3, const uint8_t* src0, const uint8_t* src1, const uint8_t* src2, uint32_t count)
{
    eastwood_v41_scale2x4_8_def(dst0, dst1, dst2, dst3, src0, src1, src2, count);
}
#endif
#if defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
void scale2x4_16_mmx(uint16_t* dst0, uint16_t* dst1, uint16_t* dst2, uint16_t* dst3, const uint16_t* src0, const uint16_t* src1, const uint16_t* src2, uint32_t count)
{
    eastwood_v41_scale2x4_16_def(dst0, dst1, dst2, dst3, src0, src1, src2, count);
}
#endif
#if defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
void scale2x4_32_mmx(uint32_t* dst0, uint32_t* dst1, uint32_t* dst2, uint32_t* dst3, const uint32_t* src0, const uint32_t* src1, const uint32_t* src2, uint32_t count)
{
    eastwood_v41_scale2x4_32_def(dst0, dst1, dst2, dst3, src0, src1, src2, count);
}
#endif
#undef scale3x_8_def
void scale3x_8_def(uint8_t* dst0, uint8_t* dst1, uint8_t* dst2, const uint8_t* src0, const uint8_t* src1, const uint8_t* src2, unsigned count)
{
    eastwood_v41_scale3x_8_def(dst0, dst1, dst2, src0, src1, src2, count);
}
#undef scale3x_16_def
void scale3x_16_def(uint16_t* dst0, uint16_t* dst1, uint16_t* dst2, const uint16_t* src0, const uint16_t* src1, const uint16_t* src2, unsigned count)
{
    eastwood_v41_scale3x_16_def(dst0, dst1, dst2, src0, src1, src2, count);
}
#undef scale3x_32_def
void scale3x_32_def(uint32_t* dst0, uint32_t* dst1, uint32_t* dst2, const uint32_t* src0, const uint32_t* src1, const uint32_t* src2, unsigned count)
{
    eastwood_v41_scale3x_32_def(dst0, dst1, dst2, src0, src1, src2, count);
}
