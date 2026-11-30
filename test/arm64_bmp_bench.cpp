#include "eastwood/Surface.h"

#include <chrono>
#include <cstdio>
#include <spanstream>
#include <utility>
#include <vector>

int main()
{
    for (const auto [w, h] : {std::pair{17, 256}, std::pair{320, 200}, std::pair{1281, 800}}) {
        eastwood::Surface image(w, h, 24, eastwood::Palette(0));
        auto pixels = image.pixels();
        for (std::size_t i = 0; i < pixels.size(); ++i)
            pixels[i] = (i * 233 + i / 17) & 255;
        std::vector<char> bmp(image.bmpSize());
        std::ospanstream output(bmp);
        const auto iterations = 64'000'000 / (w * h);
        auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < iterations; ++i) {
            output.seekp(0);
            if (!image.saveBMP(output) || output.span().size() != bmp.size())
                return 1;
        }
        auto elapsed = std::chrono::steady_clock::now() - start;
        uint64_t hash = 14695981039346656037ull;
        for (unsigned char value : bmp)
            hash = (hash ^ value) * 1099511628211ull;
        std::printf("%dx%d %.3f us/image %016llx\n", w, h,
                    std::chrono::duration<double, std::micro>(elapsed).count() / iterations,
                    static_cast<unsigned long long>(hash));
    }
}
