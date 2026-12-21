// SPDX-License-Identifier: MIT
// Copyright 2020 Morgan McGuire & Mara Gagiu.
// MMPX: https://jcgt.org/published/0010/02/04/
// Adapted from the MIT-licensed C port at
// https://github.com/ITotalJustice/mmpx/tree/cce39009dbccfab8b70cb1c3bdcbf30a38ea351b
// The rules operate on palette indices and use palette RGB for luminance.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

#include "eastwood/Palette.h"
#include "MmpxFlatKernels.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace eastwood {

static inline bool all_eq2(uint8_t B, uint8_t A0, uint8_t A1)
{
    return ((B ^ A0) | (B ^ A1)) == 0;
}

static inline bool all_eq3(uint8_t B, uint8_t A0, uint8_t A1, uint8_t A2)
{
    return ((B ^ A0) | (B ^ A1) | (B ^ A2)) == 0;
}

static inline bool all_eq4(uint8_t B, uint8_t A0, uint8_t A1, uint8_t A2, uint8_t A3)
{
    return ((B ^ A0) | (B ^ A1) | (B ^ A2) | (B ^ A3)) == 0;
}

static inline bool any_eq3(uint8_t B, uint8_t A0, uint8_t A1, uint8_t A2)
{
    return B == A0 || B == A1 || B == A2;
}

static inline bool none_eq2(uint8_t B, uint8_t A0, uint8_t A1)
{
    return (B != A0) && (B != A1);
}

static inline bool none_eq4(uint8_t B, uint8_t A0, uint8_t A1, uint8_t A2, uint8_t A3)
{
    return B != A0 && B != A1 && B != A2 && B != A3;
}

void mmpxScale2x(const uint8_t* source, uint8_t* destination, int width, int height,
                 const eastwood::Palette& palette)
{
    auto colors = palette;
    std::array<unsigned, 256> luminance{};
    for (uint16_t i = 0; i < colors.size() && i < luminance.size(); ++i) {
        const auto& color = colors[i];
        luminance[i] = unsigned(color.r) + color.g + color.b;
    }
    const auto luma = [&](uint8_t index) { return luminance[index]; };
    const auto stride = static_cast<std::size_t>(width) * 2;
    const auto flatBackend = width > 9 ? mmpx::selectedFlatBackend()
                                        : mmpx::FlatBackend::scalar;

    for (int srcY = 0; srcY < height; ++srcY)
    {
        // Every rule uses one of seven adjacent rows. Resolve their addresses
        // once rather than clamping y and multiplying by the width per sample.
        std::array<const uint8_t*, 7> rows;
        for (int delta = -3; delta <= 3; ++delta)
            rows[delta + 3] = source + static_cast<std::size_t>(
                std::clamp(srcY + delta, 0, height - 1)) * width;
        const auto pixel = [&](int x, int delta) {
            return rows[delta + 3][std::clamp(x, 0, width - 1)];
        };
        auto* top = destination + static_cast<std::size_t>(srcY) * 2 * stride;
        auto* bottom = top + stride;
        int srcX = 0;

        // Inputs carried along rows
        uint8_t A = pixel(srcX - 1, -1);
        uint8_t B = pixel(srcX, -1);
        uint8_t C = pixel(srcX + 1, -1);

        uint8_t D = pixel(srcX - 1, 0);
        uint8_t E = pixel(srcX, 0);
        uint8_t F = pixel(srcX + 1, 0);

        uint8_t G = pixel(srcX - 1, 1);
        uint8_t H = pixel(srcX, 1);
        uint8_t I = pixel(srcX + 1, 1);

        uint8_t Q = pixel(srcX - 2, 0);
        uint8_t R = pixel(srcX + 2, 0);

        for (srcX = 0; srcX < width;)
        {
            const bool hasEdge =
                ((A ^ E) | (B ^ E) | (C ^ E) | (D ^ E) |
                 (F ^ E) | (G ^ E) | (H ^ E) | (I ^ E)) != 0;

            // Keep the original ordered 1:1, intersection and 2:1 rules
            // untouched for every nonuniform pixel.
            uint8_t J = E, K = E, L = E, M = E;
            if (hasEdge)
            {
                const uint8_t P = pixel(srcX, -2), S = pixel(srcX, 2);
                const unsigned Bl = luma(B), Dl = luma(D), El = luma(E), Fl = luma(F), Hl = luma(H);

                // 1:1 slope rules
                {
                    if ((D == B && D != H && D != F) && (El >= Dl || E == A) && any_eq3(E, A, C, G) && ((El < Dl) || A != D || E != P || E != Q)) J = D;
                    if ((B == F && B != D && B != H) && (El >= Bl || E == C) && any_eq3(E, A, C, I) && ((El < Bl) || C != B || E != P || E != R)) K = B;
                    if ((H == D && H != F && H != B) && (El >= Hl || E == G) && any_eq3(E, A, G, I) && ((El < Hl) || G != H || E != S || E != Q)) L = H;
                    if ((F == H && F != B && F != D) && (El >= Fl || E == I) && any_eq3(E, C, G, I) && ((El < Fl) || I != H || E != R || E != S)) M = F;
                }

                // Intersection rules
                {
                    if ((E != F && all_eq4(E, C, I, D, Q) && all_eq2(F, B, H)) && (F != pixel(srcX + 3, 0))) K = M = F;
                    if ((E != D && all_eq4(E, A, G, F, R) && all_eq2(D, B, H)) && (D != pixel(srcX - 3, 0))) J = L = D;
                    if ((E != H && all_eq4(E, G, I, B, P) && all_eq2(H, D, F)) && (H != pixel(srcX, 3))) L = M = H;
                    if ((E != B && all_eq4(E, A, C, H, S) && all_eq2(B, D, F)) && (B != pixel(srcX, -3))) J = K = B;
                    if (Bl < El && all_eq4(E, G, H, I, S) && none_eq4(E, A, D, C, F)) J = K = B;
                    if (Hl < El && all_eq4(E, A, B, C, P) && none_eq4(E, D, G, I, F)) L = M = H;
                    if (Fl < El && all_eq4(E, A, D, G, Q) && none_eq4(E, B, C, I, H)) K = M = F;
                    if (Dl < El && all_eq4(E, C, F, I, R) && none_eq4(E, B, A, G, H)) J = L = D;
                }

                // 2:1 slope rules
                {
                    if (H != B)
                    {
                        if (H != A && H != E && H != C)
                        {
                            if (all_eq3(H, G, F, R) && none_eq2(H, D, pixel(srcX + 2, -1))) L = M;
                            if (all_eq3(H, I, D, Q) && none_eq2(H, F, pixel(srcX - 2, -1))) M = L;
                        }

                        if (B != I && B != G && B != E)
                        {
                            if (all_eq3(B, A, F, R) && none_eq2(B, D, pixel(srcX + 2, 1))) J = K;
                            if (all_eq3(B, C, D, Q) && none_eq2(B, F, pixel(srcX - 2, 1))) K = J;
                        }
                    } // H !== B

                    if (F != D)
                    {
                        if (D != I && D != E && D != C)
                        {
                            if (all_eq3(D, A, H, S) && none_eq2(D, B, pixel(srcX + 1, 2))) J = L;
                            if (all_eq3(D, G, B, P) && none_eq2(D, H, pixel(srcX + 1, -2))) L = J;
                        }

                        if (F != E && F != A && F != G)
                        {
                            if (all_eq3(F, C, H, S) && none_eq2(F, B, pixel(srcX - 1, 2))) K = M;
                            if (all_eq3(F, I, B, P) && none_eq2(F, H, pixel(srcX - 1, -2))) M = K;
                        }
                    } // F !== D
                } // 2:1 slope
            } else {
                // Early eight-pixel halo probe rejects noisy tiles cheaply,
                // while still allowing a SIMD skip *within* 16x16 tile art.
                // Any larger uniform block must also cover this right halo.
                if (flatBackend != mmpx::FlatBackend::scalar &&
                    srcX > 0 && srcX + 8 < width &&
                    rows[2][srcX + 8] == E &&
                    rows[3][srcX + 8] == E &&
                    rows[4][srcX + 8] == E) {
                    const auto block = mmpx::flatBlock(
                        rows[2], rows[3], rows[4], srcX, width, E, flatBackend);
                    if (block) {
                        // The 3x3 halo is uniform for every pixel in the block.
                        // No MMPX edge rule can modify any of these four outputs.
                        std::memset(top, E, 2 * block);
                        std::memset(bottom, E, 2 * block);
                        top += 2 * block;
                        bottom += 2 * block;
                        srcX += static_cast<int>(block);

                        // The original loop carries A..I, Q and R between
                        // pixels. Reconstruct them for the first *unprocessed*
                        // column; do not carry stale values across a SIMD skip.
                        if (srcX < width) {
                            A = pixel(srcX - 1, -1);
                            B = pixel(srcX, -1);
                            C = pixel(srcX + 1, -1);
                            Q = pixel(srcX - 2, 0);
                            D = pixel(srcX - 1, 0);
                            E = pixel(srcX, 0);
                            F = pixel(srcX + 1, 0);
                            R = pixel(srcX + 2, 0);
                            G = pixel(srcX - 1, 1);
                            H = pixel(srcX, 1);
                            I = pixel(srcX + 1, 1);
                        }
                        continue;
                    }
                }
            }

            top[0] = J;
            top[1] = K;
            bottom[0] = L;
            bottom[1] = M;
            top += 2;
            bottom += 2;

            A = B; B = C; C = pixel(srcX + 2, -1);
            Q = D; D = E; E = F; F = R; R = pixel(srcX + 3, 0);
            G = H; H = I; I = pixel(srcX + 2, 1);
            ++srcX;
        } // X
    } // Y
}

} // namespace eastwood
