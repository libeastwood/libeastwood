// CPU Super-xBR 2x by Hyllian, adapted from Hanson Wang's JavaScript port.
// https://github.com/hansonw/super-xbr/blob/bb649175f1c7ed6acffb0763b9f1d3c6e7c61e38/index.js
/*
The MIT License (MIT)

Copyright (c) 2016 Hyllian - sergiogdb@gmail.com
Copyright (c) 2016 Hanson Wang

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include "eastwood/Palette.h"
#include "eastwood/Exception.h"
#include "SuperXbrKernels.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>

namespace eastwood {
namespace {

using Pixel = std::array<uint8_t, 3>;
using Block = std::array<std::array<Pixel, 4>, 4>;
using Weights = std::array<int, 6>;
constexpr Weights diagonalWeights{2, 1, -1, 4, -1, 1};
constexpr Weights crossWeights{2, 0, 0, 0, 0, 0};

// The cross pass has zero weights for five terms; specialize them away.
template<const Weights& w>
int edge(const Block& samples)
{
    int m[4][4];
    for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 4; ++y) {
            const auto& p = samples[x][y];
            m[x][y] = 2126 * p[0] + 7152 * p[1] + 722 * p[2];
        }
    const auto d = [](int a, int b) { return std::abs(a - b); };
    const int a = w[0] * (d(m[0][2], m[1][1]) + d(m[1][1], m[2][0]) +
                          d(m[1][3], m[2][2]) + d(m[2][2], m[3][1])) +
                  w[1] * (d(m[0][3], m[1][2]) + d(m[2][1], m[3][0])) +
                  w[2] * (d(m[0][3], m[2][1]) + d(m[1][2], m[3][0])) +
                  w[3] * d(m[1][2], m[2][1]) +
                  w[4] * (d(m[0][2], m[2][0]) + d(m[1][3], m[3][1])) +
                  w[5] * (d(m[0][1], m[1][0]) + d(m[2][3], m[3][2]));
    const int b = w[0] * (d(m[0][1], m[1][2]) + d(m[1][2], m[2][3]) +
                          d(m[1][0], m[2][1]) + d(m[2][1], m[3][2])) +
                  w[1] * (d(m[0][0], m[1][1]) + d(m[2][2], m[3][3])) +
                  w[2] * (d(m[0][0], m[2][2]) + d(m[1][1], m[3][3])) +
                  w[3] * d(m[1][1], m[2][2]) +
                  w[4] * (d(m[1][0], m[3][2]) + d(m[0][1], m[2][3])) +
                  w[5] * (d(m[0][2], m[1][3]) + d(m[2][0], m[3][1]));
    return a - b;
}

template<const Weights& weights, int weight>
Pixel interpolate(const Block& samples, const Block& limits)
{
    // Decimal coefficients represented exactly for stable edge ties and rounding.
    constexpr int unit = 1'000'000;
    const bool rising = edge<weights>(samples) <= 0;
    const int nearY = rising ? 2 : 1;
    const int farY = rising ? 3 : 0;
    Pixel result{};
    for (int c = 0; c < 3; ++c) {
        const auto [low, high] = std::minmax({limits[1][1][c], limits[1][2][c],
                                             limits[2][1][c], limits[2][2][c]});
        const int value = (unit / 2 + weight) * (samples[1][nearY][c] + samples[2][3 - nearY][c]) -
                          weight * (samples[0][farY][c] + samples[3][3 - farY][c]);
        const int clamped = std::clamp(value, low * unit, high * unit);
        result[c] = static_cast<uint8_t>((clamped + unit - 1) / unit);
    }
    return result;
}

template<class Sample>
Block gather(Sample sample)
{
    Block result;
    for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 4; ++y)
            result[x][y] = sample(x - 1, y - 1);
    return result;
}

}

void superXbrScale2x(const uint8_t* source, uint8_t* dest, int width, int height,
                     bool indexed, Palette& palette)
{
    constexpr int diagonalWeight = 129633;
    constexpr int crossWeight = 175068;
    const int outWidth = width * 2, outHeight = height * 2;
    const auto colorCount = palette.size();
    std::array<Pixel, 256> colors{};
    if (indexed)
        for (uint16_t i = 0; i < std::min<int>(colorCount, 256); ++i) {
            const auto& c = palette[i];
            colors[i] = {c.r, c.g, c.b};
        }
    const auto readInput = [&](int x, int y) -> Pixel {
        const auto pos = static_cast<std::size_t>(std::clamp(y, 0, height - 1)) * width +
                         std::clamp(x, 0, width - 1);
        if (indexed) {
            const auto index = source[pos];
            if (index >= colorCount)
                throw Exception(LOG_ERROR, "superXbrScale2x", "Missing palette color");
            return colors[index];
        }
        const auto* rgb = source + 3 * pos;
        return {rgb[0], rgb[1], rgb[2]};
    };
    const auto posOut = [outWidth](int x, int y) {
        return 3 * (static_cast<std::size_t>(y) * outWidth + x);
    };
    const auto readOutput = [&](int x, int y) -> Pixel {
        const auto* rgb = dest + posOut(std::clamp(x, 0, outWidth - 1),
                                       std::clamp(y, 0, outHeight - 1));
        return {rgb[0], rgb[1], rgb[2]};
    };
    const auto write = [&](int x, int y, const Pixel& pixel) {
        std::copy(pixel.begin(), pixel.end(), dest + posOut(x, y));
    };

    // Seed the grid and interpolate the center of each source cell.
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const auto center = readInput(x, y);
            write(2*x, 2*y, center);
            write(2*x + 1, 2*y, center);
            write(2*x, 2*y + 1, center);
            if (center == readInput(x + 1, y) && center == readInput(x, y + 1) &&
                center == readInput(x + 1, y + 1)) {
                write(2*x + 1, 2*y + 1, center);
            } else {
                const auto block = gather([&](int i, int j) { return readInput(x + i, y + j); });
                write(2*x + 1, 2*y + 1, interpolate<diagonalWeights, diagonalWeight>(block, block));
            }
        }

    // Fill the cross samples in reference order: the second sees the first.
    for (int y = 0; y < outHeight; y += 2)
        for (int x = 0; x < outWidth; x += 2) {
            // Both outputs use the horizontal clamp, sampled before either
            // write. Its four central pixels alone determine any flat pair.
            const auto center = readOutput(x, y);
            if (center == readOutput(x + 1, y - 1) && center == readOutput(x + 1, y + 1) &&
                center == readOutput(x + 2, y)) {
                write(x + 1, y, center);
                write(x, y + 1, center);
                continue;
            }
            const auto horizontal = gather([&](int i, int j) {
                return readOutput(x + i + j, y + i - j);
            });
            write(x + 1, y, interpolate<crossWeights, crossWeight>(horizontal, horizontal));
            const auto vertical = gather([&](int i, int j) {
                return readOutput(x + i + j - 1, y + i - j + 1);
            });
            // As in the CPU reference, the cross pair shares the first clamp window.
            write(x, y + 1, interpolate<crossWeights, crossWeight>(vertical, horizontal));
        }

    // A constant clamp that includes the pixel itself is a no-op. Only
    // bypass such pixels. Every other write must feed the next window.
    const auto backend = simd::selectedBackend();
    for (int y = outHeight - 1; y >= 0; --y) {
        const uint8_t* rows[4];
        for (int j = 0; j < 4; ++j)
            rows[j] = dest + posOut(0, std::clamp(y + j - 2, 0, outHeight - 1));
        for (int x = outWidth - 1; x >= 0;) {
            const auto bytes = 3 * (x + 1);
            const int skip = superxbr::flatTail(rows[2] + bytes, rows[1] + bytes, bytes, backend);
            if (skip) {
                x -= skip;
                continue;
            }
            Block block;
            for (int i = 0; i < 4; ++i) {
                const auto offset = 3 * std::clamp(x + i - 2, 0, outWidth - 1);
                for (int j = 0; j < 4; ++j) {
                    const auto* p = rows[j] + offset;
                    block[i][j] = {p[0], p[1], p[2]};
                }
            }
            write(x, y, interpolate<diagonalWeights, diagonalWeight>(block, block));
            --x;
        }
    }
}
}
