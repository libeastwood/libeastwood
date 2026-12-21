/*
 * Copyright (c) 2014 Clément Bœsch
 *
 * This file is part of FFmpeg.
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

// HQ4x was designed by Maxim Stepin. The interpolation rules below are
// adapted from FFmpeg n7.1.5 (ISC): libavfilter/vf_hqx.c.
// https://github.com/FFmpeg/FFmpeg/blob/n7.1.5/libavfilter/vf_hqx.c
#include "eastwood/Palette.h"
#include "eastwood/Exception.h"
#include "Hq4xFlatKernels.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <iterator>
#include <vector>

namespace eastwood {
namespace {

uint32_t rgbToYuv(uint32_t color)
{
    const int b = color & 255, g = (color >> 8) & 255, r = (color >> 16) & 255;
    const int bg = b - g, rg = r - g;
    // FFmpeg's table values, computed on demand rather than using 64 MiB
    // of shared mutable lookup data. Signed division matches the reference.
    const auto y = static_cast<uint32_t>((299 * rg + 1000 * g + 114 * bg) / 1000);
    const auto u = static_cast<uint32_t>((-169 * rg + 500 * bg) / 1000 + 128);
    const auto v = static_cast<uint32_t>((500 * rg - 81 * bg) / 1000 + 128);
    return (y << 16) | (u << 8) | v;
}

inline int yuv_diff(uint32_t yuv1, uint32_t yuv2)
{
#define YMASK 0xff0000
#define UMASK 0x00ff00
#define VMASK 0x0000ff
#define ABSDIFF(a,b) (std::abs(static_cast<int>(a) - static_cast<int>(b)))

    return ABSDIFF(yuv1 & YMASK, yuv2 & YMASK) > (48 << 16) ||
           ABSDIFF(yuv1 & UMASK, yuv2 & UMASK) > ( 7 <<  8) ||
           ABSDIFF(yuv1 & VMASK, yuv2 & VMASK) > ( 6 <<  0);
}

/* (c1*w1 + c2*w2) >> s */
inline uint32_t interp_2px(uint32_t c1, int w1, uint32_t c2, int w2, int s)
{
    return (((((c1 & 0xff00ff00) >> 8) * w1 + ((c2 & 0xff00ff00) >> 8) * w2) << (8 - s)) & 0xff00ff00) |
           (((((c1 & 0x00ff00ff)     ) * w1 + ((c2 & 0x00ff00ff)     ) * w2) >>      s ) & 0x00ff00ff);
}

/* (c1*w1 + c2*w2 + c3*w3) >> s */
inline uint32_t interp_3px(uint32_t c1, int w1, uint32_t c2, int w2, uint32_t c3, int w3, int s)
{
    return (((((c1 & 0xff00ff00) >> 8) * w1 + ((c2 & 0xff00ff00) >> 8) * w2 + ((c3 & 0xff00ff00) >> 8) * w3) << (8 - s)) & 0xff00ff00) |
           (((((c1 & 0x00ff00ff)     ) * w1 + ((c2 & 0x00ff00ff)     ) * w2 + ((c3 & 0x00ff00ff)     ) * w3) >>      s ) & 0x00ff00ff);
}

/* m is the mask of diff with the center pixel that matters in the pattern, and
 * r is the expected result (bit set to 1 if there is difference with the
 * center, 0 otherwise) */
#define P(m, r) ((k_shuffled & (m)) == (r))

/* adjust 012345678 to 01235678: the mask doesn't contain the (null) diff
 * between the center/current pixel and itself */
#define DROP4(z) ((z) > 4 ? (z)-1 : (z))

/* shuffle the input mask: move bit n (4-adjusted) to position stored in p<n> */
#define SHF(x, rot, n) (((x) >> ((rot) ? 7-DROP4(n) : DROP4(n)) & 1) << DROP4(p##n))

/* used to check if there is YUV difference between 2 pixels */
#define WDIFF(n1, n2) yuv_diff(yuv[p##n1], yuv[p##n2])

/* bootstrap template for every interpolation code. It defines the shuffled
 * masks and surrounding pixels. The rot flag is used to indicate if it's a
 * rotation; its basic effect is to shuffle k using p8..p0 instead of p0..p8 */
#define INTERP_BOOTSTRAP(rot)                                           \
    const int k_shuffled = SHF(k,rot,0) | SHF(k,rot,1) | SHF(k,rot,2)   \
                         | SHF(k,rot,3) |       0      | SHF(k,rot,5)   \
                         | SHF(k,rot,6) | SHF(k,rot,7) | SHF(k,rot,8);  \
                                                                        \
    const uint32_t w0 = w[p0], w1 = w[p1],                              \
                   w3 = w[p3], w4 = w[p4], w5 = w[p5],                  \
                               w7 = w[p7]

void hq4x_interp_2x2(uint32_t *dst, int dst_linesize,
                                             int k,
                                             const uint32_t *w, const uint32_t *yuv,
                                             int pos00, int pos01,
                                             int pos10, int pos11,
                                             int p0, int p1, int p2,
                                             int p3, int p4, int p5,
                                             int p6, int p7, int p8)
{
    INTERP_BOOTSTRAP(0);

    uint32_t *dst00 = &dst[dst_linesize*(pos00>>1) + (pos00&1)];
    uint32_t *dst01 = &dst[dst_linesize*(pos01>>1) + (pos01&1)];
    uint32_t *dst10 = &dst[dst_linesize*(pos10>>1) + (pos10&1)];
    uint32_t *dst11 = &dst[dst_linesize*(pos11>>1) + (pos11&1)];

    const int cond00 = (P(0xbf,0x37) || P(0xdb,0x13)) && WDIFF(1, 5);
    const int cond01 = (P(0xdb,0x49) || P(0xef,0x6d)) && WDIFF(7, 3);
    const int cond02 = (P(0x6f,0x2a) || P(0x5b,0x0a) || P(0xbf,0x3a) ||
                        P(0xdf,0x5a) || P(0x9f,0x8a) || P(0xcf,0x8a) ||
                        P(0xef,0x4e) || P(0x3f,0x0e) || P(0xfb,0x5a) ||
                        P(0xbb,0x8a) || P(0x7f,0x5a) || P(0xaf,0x8a) ||
                        P(0xeb,0x8a)) && WDIFF(3, 1);
    const int cond03 = P(0xdb,0x49) || P(0xef,0x6d);
    const int cond04 = P(0xbf,0x37) || P(0xdb,0x13);
    const int cond05 = P(0x1b,0x03) || P(0x4f,0x43) || P(0x8b,0x83) ||
                       P(0x6b,0x43);
    const int cond06 = P(0x4b,0x09) || P(0x8b,0x89) || P(0x1f,0x19) ||
                       P(0x3b,0x19);
    const int cond07 = P(0x0b,0x08) || P(0xf9,0x68) || P(0xf3,0x62) ||
                       P(0x6d,0x6c) || P(0x67,0x66) || P(0x3d,0x3c) ||
                       P(0x37,0x36) || P(0xf9,0xf8) || P(0xdd,0xdc) ||
                       P(0xf3,0xf2) || P(0xd7,0xd6) || P(0xdd,0x1c) ||
                       P(0xd7,0x16) || P(0x0b,0x02);
    const int cond08 = (P(0x0f,0x0b) || P(0x2b,0x0b) || P(0xfe,0x4a) ||
                        P(0xfe,0x1a)) && WDIFF(3, 1);
    const int cond09 = P(0x2f,0x2f);
    const int cond10 = P(0x0a,0x00);
    const int cond11 = P(0x0b,0x09);
    const int cond12 = P(0x7e,0x2a) || P(0xef,0xab);
    const int cond13 = P(0xbf,0x8f) || P(0x7e,0x0e);
    const int cond14 = P(0x4f,0x4b) || P(0x9f,0x1b) || P(0x2f,0x0b) ||
                       P(0xbe,0x0a) || P(0xee,0x0a) || P(0x7e,0x0a) ||
                       P(0xeb,0x4b) || P(0x3b,0x1b);
    const int cond15 = P(0x0b,0x03);

    if (cond00)
        *dst00 = interp_2px(w4, 5, w3, 3, 3);
    else if (cond01)
        *dst00 = interp_2px(w4, 5, w1, 3, 3);
    else if ((P(0x0b,0x0b) || P(0xfe,0x4a) || P(0xfe,0x1a)) && WDIFF(3, 1))
        *dst00 = w4;
    else if (cond02)
        *dst00 = interp_2px(w4, 5, w0, 3, 3);
    else if (cond03)
        *dst00 = interp_2px(w4, 3, w3, 1, 2);
    else if (cond04)
        *dst00 = interp_2px(w4, 3, w1, 1, 2);
    else if (cond05)
        *dst00 = interp_2px(w4, 5, w3, 3, 3);
    else if (cond06)
        *dst00 = interp_2px(w4, 5, w1, 3, 3);
    else if (P(0x0f,0x0b) || P(0x5e,0x0a) || P(0x2b,0x0b) || P(0xbe,0x0a) ||
             P(0x7a,0x0a) || P(0xee,0x0a))
        *dst00 = interp_2px(w1, 1, w3, 1, 1);
    else if (cond07)
        *dst00 = interp_2px(w4, 5, w0, 3, 3);
    else
        *dst00 = interp_3px(w4, 2, w1, 1, w3, 1, 2);

    if (cond00)
        *dst01 = interp_2px(w4, 7, w3, 1, 3);
    else if (cond08)
        *dst01 = w4;
    else if (cond02)
        *dst01 = interp_2px(w4, 3, w0, 1, 2);
    else if (cond09)
        *dst01 = w4;
    else if (cond10)
        *dst01 = interp_3px(w4, 5, w1, 2, w3, 1, 3);
    else if (P(0x0b,0x08))
        *dst01 = interp_3px(w4, 5, w1, 2, w0, 1, 3);
    else if (cond11)
        *dst01 = interp_2px(w4, 5, w1, 3, 3);
    else if (cond04)
        *dst01 = interp_2px(w1, 3, w4, 1, 2);
    else if (cond12)
        *dst01 = interp_3px(w1, 2, w4, 1, w3, 1, 2);
    else if (cond13)
        *dst01 = interp_2px(w1, 5, w3, 3, 3);
    else if (cond05)
        *dst01 = interp_2px(w4, 7, w3, 1, 3);
    else if (P(0xf3,0x62) || P(0x67,0x66) || P(0x37,0x36) || P(0xf3,0xf2) ||
             P(0xd7,0xd6) || P(0xd7,0x16) || P(0x0b,0x02))
        *dst01 = interp_2px(w4, 3, w0, 1, 2);
    else if (cond14)
        *dst01 = interp_2px(w1, 1, w4, 1, 1);
    else
        *dst01 = interp_2px(w4, 3, w1, 1, 2);

    if (cond01)
        *dst10 = interp_2px(w4, 7, w1, 1, 3);
    else if (cond08)
        *dst10 = w4;
    else if (cond02)
        *dst10 = interp_2px(w4, 3, w0, 1, 2);
    else if (cond09)
        *dst10 = w4;
    else if (cond10)
        *dst10 = interp_3px(w4, 5, w3, 2, w1, 1, 3);
    else if (P(0x0b,0x02))
        *dst10 = interp_3px(w4, 5, w3, 2, w0, 1, 3);
    else if (cond15)
        *dst10 = interp_2px(w4, 5, w3, 3, 3);
    else if (cond03)
        *dst10 = interp_2px(w3, 3, w4, 1, 2);
    else if (cond13)
        *dst10 = interp_3px(w3, 2, w4, 1, w1, 1, 2);
    else if (cond12)
        *dst10 = interp_2px(w3, 5, w1, 3, 3);
    else if (cond06)
        *dst10 = interp_2px(w4, 7, w1, 1, 3);
    else if (P(0x0b,0x08) || P(0xf9,0x68) || P(0x6d,0x6c) || P(0x3d,0x3c) ||
             P(0xf9,0xf8) || P(0xdd,0xdc) || P(0xdd,0x1c))
        *dst10 = interp_2px(w4, 3, w0, 1, 2);
    else if (cond14)
        *dst10 = interp_2px(w3, 1, w4, 1, 1);
    else
        *dst10 = interp_2px(w4, 3, w3, 1, 2);

    if ((P(0x7f,0x2b) || P(0xef,0xab) || P(0xbf,0x8f) || P(0x7f,0x0f)) &&
         WDIFF(3, 1))
        *dst11 = w4;
    else if (cond02)
        *dst11 = interp_2px(w4, 7, w0, 1, 3);
    else if (cond15)
        *dst11 = interp_2px(w4, 7, w3, 1, 3);
    else if (cond11)
        *dst11 = interp_2px(w4, 7, w1, 1, 3);
    else if (P(0x0a,0x00) || P(0x7e,0x2a) || P(0xef,0xab) || P(0xbf,0x8f) ||
             P(0x7e,0x0e))
        *dst11 = interp_3px(w4, 6, w3, 1, w1, 1, 3);
    else if (cond07)
        *dst11 = interp_2px(w4, 7, w0, 1, 3);
    else
        *dst11 = w4;
}

#undef YMASK
#undef UMASK
#undef VMASK
#undef ABSDIFF
#undef P
#undef DROP4
#undef SHF
#undef WDIFF
#undef INTERP_BOOTSTRAP

uint32_t rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
}

}

void hq4xScale(const uint8_t* source, uint8_t* destination,
               int width, int height, bool indexed, Palette& palette)
{
    using Sample = hq4x::Sample;
    const auto sample = [](uint32_t color) { return Sample{color, rgbToYuv(color)}; };
    const auto flatBackend = width >= 4 ? hq4x::selectedFlatBackend()
                                        : hq4x::FlatBackend::scalar;
    const auto colorCount = palette.size();
    std::array<Sample, 256> colors{};
    if (indexed)
        for (uint16_t i = 0; i < std::min<int>(colorCount, 256); ++i) {
            const auto& c = palette[i];
            colors[i] = sample(rgb(c.r, c.g, c.b));
        }

    // Cache at most three source rows, padded with the edge pixels. Each RGB
    // pixel is converted once; indexed images reuse the palette's YUV values.
    const auto stride = static_cast<std::size_t>(width) + 2;
    std::vector<Sample> scanlines(3 * stride);
    const auto rowAt = [&](int y) { return scanlines.data() + (y % 3) * stride; };
    const auto loadRow = [&](int y) {
        auto* row = rowAt(y);
        const auto* input = source + static_cast<std::size_t>(y) * width * (indexed ? 1 : 3);
        if (indexed) {
            for (int x = 0; x < width; ++x) {
                const auto index = input[x];
                if (index >= colorCount)
                    throw Exception(LOG_ERROR, "hq4xScale", "Missing palette color");
                row[x + 1] = colors[index];
            }
        } else {
            for (int x = 0; x < width; ++x) {
                row[x + 1] = sample(rgb(input[0], input[1], input[2]));
                input += 3;
            }
        }
        row[0] = row[1];
        row[width + 1] = row[width];
    };
    loadRow(0);
    const std::size_t pitch = 12 * static_cast<std::size_t>(width);
    for (int y = 0; y < height; ++y) {
        if (y + 1 < height)
            loadRow(y + 1);
        const auto* prev = rowAt(std::max(y - 1, 0));
        const auto* center = rowAt(y);
        const auto* next = rowAt(std::min(y + 1, height - 1));
        for (int x = 0; x < width;) {
            // This is the existing pixel-local HQ4x flat test, hoisted so
            // that a whole 3x3-uniform block can take the SIMD fast path.
            const auto centerSample = center[x + 1];
            const auto v = centerSample.rgb;
            const bool flatHere =
                prev[x].rgb == v && prev[x + 1].rgb == v && prev[x + 2].rgb == v &&
                center[x].rgb == v && center[x + 2].rgb == v &&
                next[x].rgb == v && next[x + 1].rgb == v && next[x + 2].rgb == v;

            if (flatHere && flatBackend != hq4x::FlatBackend::scalar) {
                const auto count = hq4x::flatBlock(
                    prev, center, next, x, width, centerSample, flatBackend);
                if (count) {
                    // Every 3x3 neighbourhood is the same RGB/YUV value.
                    // Therefore all 16 HQ4x pixels per source pixel are
                    // exactly this RGB triple. Do not evaluate any rules.
                    std::array<uint8_t, 96> repeated{};
                    for (std::size_t col = 0; col < 4 * count; ++col) {
                        repeated[3 * col] = static_cast<uint8_t>(v >> 16);
                        repeated[3 * col + 1] = static_cast<uint8_t>(v >> 8);
                        repeated[3 * col + 2] = static_cast<uint8_t>(v);
                    }
                    for (std::size_t row = 0; row < 4; ++row) {
                        auto* out = destination +
                            (4 * static_cast<std::size_t>(y) + row) * pitch +
                            12 * static_cast<std::size_t>(x);
                        std::memcpy(out, repeated.data(), 12 * count);
                    }
                    x += static_cast<int>(count);
                    continue;
                }
            }

            const uint32_t w[9] = {
                prev[x].rgb, prev[x + 1].rgb, prev[x + 2].rgb,
                center[x].rgb, center[x + 1].rgb, center[x + 2].rgb,
                next[x].rgb, next[x + 1].rgb, next[x + 2].rgb
            };
            uint32_t block[16];
            if (flatHere) {
                // A flat neighborhood cannot be changed by any interpolation rule.
                std::fill(std::begin(block), std::end(block), w[4]);
            } else {
                const uint32_t yuv[9] = {
                    prev[x].yuv, prev[x + 1].yuv, prev[x + 2].yuv,
                    center[x].yuv, center[x + 1].yuv, center[x + 2].yuv,
                    next[x].yuv, next[x + 1].yuv, next[x + 2].yuv
                };
                int pattern = 0;
                for (int i = 0; i < 9; ++i)
                    if (yuv_diff(yuv[4], yuv[i]))
                        pattern |= 1 << (i < 4 ? i : i - 1);

                // Interpolate the four mirrored quadrants using the same rules.
                hq4x_interp_2x2(block,      4, pattern, w, yuv, 0,1,2,3, 0,1,2,3,4,5,6,7,8);
                hq4x_interp_2x2(block + 2,  4, pattern, w, yuv, 1,0,3,2, 2,1,0,5,4,3,8,7,6);
                hq4x_interp_2x2(block + 8,  4, pattern, w, yuv, 2,3,0,1, 6,7,8,3,4,5,0,1,2);
                hq4x_interp_2x2(block + 10, 4, pattern, w, yuv, 3,2,1,0, 8,7,6,5,4,3,2,1,0);
            }
            for (std::size_t row = 0; row < 4; ++row) {
                auto* out = destination + (4 * static_cast<std::size_t>(y) + row) * pitch +
                            12 * static_cast<std::size_t>(x);
                for (std::size_t col = 0; col < 4; ++col) {
                    const auto value = block[4 * row + col];
                    *out++ = static_cast<uint8_t>(value >> 16);
                    *out++ = static_cast<uint8_t>(value >> 8);
                    *out++ = static_cast<uint8_t>(value);
                }
            }
            ++x;
        }
    }
}
}
