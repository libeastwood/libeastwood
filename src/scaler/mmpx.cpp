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

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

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

struct Source {
    const uint8_t* pixels;
    int width;
    int height;
};

static uint8_t src(const Source* source, int x, int y)
{
    x = std::clamp(x, 0, source->width - 1);
    y = std::clamp(y, 0, source->height - 1);
    return source->pixels[static_cast<std::size_t>(y) * source->width + x];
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
    const Source meta{source, width, height};

    for (int srcY = 0; srcY < height; ++srcY)
    {
        int srcX = 0;

        // Inputs carried along rows
        uint8_t A = src(&meta, srcX - 1, srcY - 1);
        uint8_t B = src(&meta, srcX, srcY - 1);
        uint8_t C = src(&meta, srcX + 1, srcY - 1);

        uint8_t D = src(&meta, srcX - 1, srcY);
        uint8_t E = src(&meta, srcX, srcY);
        uint8_t F = src(&meta, srcX + 1, srcY);

        uint8_t G = src(&meta, srcX - 1, srcY + 1);
        uint8_t H = src(&meta, srcX, srcY + 1);
        uint8_t I = src(&meta, srcX + 1, srcY + 1);

        uint8_t Q = src(&meta, srcX - 2, srcY);
        uint8_t R = src(&meta, srcX + 2, srcY);

        for (srcX = 0; srcX < width; ++srcX)
        {
            // Outputs
            uint8_t J = E, K = E, L = E, M = E;

            if (((A ^ E) | (B ^ E) | (C ^ E) | (D ^ E) | (F ^ E) | (G ^ E) | (H ^ E) | (I ^ E)) != 0)
            {
                const uint8_t P = src(&meta, srcX, srcY - 2), S = src(&meta, srcX, srcY + 2);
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
                    if ((E != F && all_eq4(E, C, I, D, Q) && all_eq2(F, B, H)) && (F != src(&meta, srcX + 3, srcY))) K = M = F;
                    if ((E != D && all_eq4(E, A, G, F, R) && all_eq2(D, B, H)) && (D != src(&meta, srcX - 3, srcY))) J = L = D;
                    if ((E != H && all_eq4(E, G, I, B, P) && all_eq2(H, D, F)) && (H != src(&meta, srcX, srcY + 3))) L = M = H;
                    if ((E != B && all_eq4(E, A, C, H, S) && all_eq2(B, D, F)) && (B != src(&meta, srcX, srcY - 3))) J = K = B;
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
                            if (all_eq3(H, G, F, R) && none_eq2(H, D, src(&meta, srcX + 2, srcY - 1))) L = M;
                            if (all_eq3(H, I, D, Q) && none_eq2(H, F, src(&meta, srcX - 2, srcY - 1))) M = L;
                        }

                        if (B != I && B != G && B != E)
                        {
                            if (all_eq3(B, A, F, R) && none_eq2(B, D, src(&meta, srcX + 2, srcY + 1))) J = K;
                            if (all_eq3(B, C, D, Q) && none_eq2(B, F, src(&meta, srcX - 2, srcY + 1))) K = J;
                        }
                    } // H !== B

                    if (F != D)
                    {
                        if (D != I && D != E && D != C)
                        {
                            if (all_eq3(D, A, H, S) && none_eq2(D, B, src(&meta, srcX + 1, srcY + 2))) J = L;
                            if (all_eq3(D, G, B, P) && none_eq2(D, H, src(&meta, srcX + 1, srcY - 2))) L = J;
                        }

                        if (F != E && F != A && F != G)
                        {
                            if (all_eq3(F, C, H, S) && none_eq2(F, B, src(&meta, srcX - 1, srcY + 2))) K = M;
                            if (all_eq3(F, I, B, P) && none_eq2(F, H, src(&meta, srcX - 1, srcY - 2))) M = K;
                        }
                    } // F !== D
                } // 2:1 slope
            }

            const auto stride = static_cast<std::size_t>(width) * 2;
            auto* top = destination + static_cast<std::size_t>(srcY) * 2 * stride + srcX * 2;
            auto* bottom = top + stride;
            top[0] = J;
            top[1] = K;
            bottom[0] = L;
            bottom[1] = M;

            A = B; B = C; C = src(&meta, srcX + 2, srcY - 1);
            Q = D; D = E; E = F; F = R; R = src(&meta, srcX + 3, srcY);
            G = H; H = I; I = src(&meta, srcX + 2, srcY + 1);
        } // X
    } // Y
}

} // namespace eastwood
