// Opt-in whole-operation timings. Validate output before recording paired samples.
#include "graphics_reference.h"
#include <eastwood/CpsFile.h>
#include <eastwood/Exception.h>
#include <eastwood/PcxFile.h>
#include <eastwood/WsaFile.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>

namespace {

template<class Before, class After>
bool measure(const char* name, const char* pattern, int batch, Before before, After after)
{
    if (before() != after()) {
        std::fprintf(stderr, "%s %s output mismatch\n", name, pattern);
        return false;
    }
    using Clock = std::chrono::steady_clock;
    constexpr int runs = 9;
    std::array<double, runs> a{}, b{};
    unsigned checksum = 0;
    unsigned sample = 0;
    const auto time = [&](auto& run) {
        const auto start = Clock::now();
        for (int i = 0; i < batch; ++i) {
            const auto& bytes = run();
            checksum += bytes[(++sample * 7919u) % bytes.size()];
        }
        return std::chrono::duration<double, std::micro>(Clock::now() - start).count() / batch;
    };
    for (int i = 0; i < runs; ++i) {
        if (i % 2 == 0) {
            a[i] = time(before);
            b[i] = time(after);
        } else {
            b[i] = time(after);
            a[i] = time(before);
        }
    }
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    const auto oldUs = a[runs / 2], newUs = b[runs / 2];
    std::printf("%-16s %-10s %9.2f %9.2f %6.2fx  %u\n",
                name, pattern, oldUs, newUs, oldUs / newUs, checksum);
    return true;
}

// Decode outside the timed region. For WSA, time all frames as one batch
// and supply the same precomputed Format40 deltas as the export path.
bool benchmarkImages(const char* name, const std::vector<eastwood::Surface>& frames)
{
    using Bytes = std::vector<uint8_t>;
    if (frames.empty())
        return false;
    const auto& first = frames.front();
    auto palette = first.palette();
    const bool animation = frames.size() > 1;
    Bytes blank(first.pixels().size());
    std::span<const uint8_t> previous(blank);
    std::vector<Bytes> payloads;
    for (const auto& frame : frames) {
        if (frame.width() != first.width() || frame.height() != first.height() || frame.bpp() != 8)
            return false;
        const auto pixels = frame.pixels();
        if (animation)
            payloads.push_back(eastwood::encodeFormat40(previous, pixels));
        else
            payloads.emplace_back(pixels.begin(), pixels.end());
        previous = pixels;
        if (eastwood::encodeFormat80ScalarReference(payloads.back()) !=
            eastwood::encodeFormat80(payloads.back()))
            return false;
    }
    const auto encode = [&](auto encoder) {
        if (!animation)
            return encoder(payloads.front());
        Bytes result;
        for (const auto& payload : payloads) {
            const auto stream = encoder(payload);
            result.insert(result.end(), stream.begin(), stream.end());
        }
        return result;
    };
    if (!measure(animation ? "format80-deltas" : "format80", name, animation ? 1 : 3,
                 [&] { return encode(eastwood::encodeFormat80ScalarReference); },
                 [&] { return encode(eastwood::encodeFormat80); }))
        return false;

    const auto stride = 12 * first.pixels().size();
    Bytes oldOutput(stride * frames.size()), newOutput(oldOutput.size());
    const auto scale = [&](auto scaler, Bytes& out) -> const Bytes& {
        for (std::size_t i = 0; i < frames.size(); ++i)
            scaler(frames[i].pixels().data(), out.data() + i * stride,
                   first.width(), first.height(), true, palette);
        return out;
    };
    return measure("superxbr-index", name, 1,
        [&]() -> const auto& { return scale(eastwood::superXbrScale2xReference, oldOutput); },
        [&]() -> const auto& { return scale(eastwood::superXbrScale2x, newOutput); });
}

bool benchmarkFixtures(const std::filesystem::path& directory)
{
    std::puts("Repository fixtures, median microseconds per still or complete WSA batch");
    for (const auto* name : {"sovpaper.cps", "palette.cps"}) {
        std::ifstream in(directory / name, std::ios::binary);
        if (!benchmarkImages(name, {eastwood::CpsFile(in).getSurface()}))
            return false;
    }
    std::ifstream pcx(directory / "alibackh.pcx", std::ios::binary);
    if (!benchmarkImages("alibackh.pcx", {eastwood::PcxFile(pcx).getSurface()}))
        return false;
    std::ifstream wsa(directory / "sov-tran.wsa", std::ios::binary);
    const eastwood::WsaFile animation(wsa);
    std::vector<eastwood::Surface> frames;
    for (uint16_t i = 0; i < animation.size(); ++i)
        frames.push_back(animation.getSurface(i));
    std::printf("sov-tran.wsa contains %zu frames\n", frames.size());
    return benchmarkImages("sov-tran.wsa", frames);
}

} // namespace

int main(int argc, char** argv) try
{
    constexpr int width = 320, height = 200;
    eastwood::Palette palette(256);
    for (unsigned i = 0; i < 256; ++i)
        palette[i] = {uint8_t(37*i), uint8_t(89*i), uint8_t(51*i), 0};
    std::mt19937 rng(20261221);
    std::puts("320x200 synthetic inputs, median microseconds per operation (9 alternating pairs)");
    std::puts("operation        pattern    reference  current   ratio   checksum");
    for (const int mode : {0, 1, 2, 3, 4}) {
        constexpr const char* patterns[]{"uniform", "tiles16", "stripes", "noise", "rows"};
        std::vector<uint8_t> input(width * height);
        std::vector<uint8_t> rgb(input.size() * 3);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                const auto i = y * width + x;
                input[i] = mode == 0 ? 78 : mode == 1 ? (x / 16 + y / 16) & 7 :
                           mode == 2 ? (y / 8) & 7 : mode == 3 ? uint8_t(rng()) : uint8_t(x);
                const auto& c = palette[input[i]];
                rgb[3*i] = c.r;
                rgb[3*i+1] = c.g;
                rgb[3*i+2] = c.b;
            }

        if (!measure("format80", patterns[mode], mode == 3 ? 2 : 16,
                     [&] { return eastwood::encodeFormat80ScalarReference(input); },
                     [&] { return eastwood::encodeFormat80(input); }))
            return 1;

        for (bool indexed : {true, false}) {
            const auto* src = indexed ? input.data() : rgb.data();
            std::vector<uint8_t> oldOutput(12 * input.size()), newOutput(oldOutput.size());
            if (!measure(indexed ? "superxbr-index" : "superxbr-rgb", patterns[mode], 1,
                [&]() -> const auto& {
                    eastwood::superXbrScale2xReference(src, oldOutput.data(), width, height, indexed, palette);
                    return oldOutput;
                }, [&]() -> const auto& {
                    eastwood::superXbrScale2x(src, newOutput.data(), width, height, indexed, palette);
                    return newOutput;
                }))
                return 1;
        }
    }
    if (argc > 1 && !benchmarkFixtures(argv[1])) {
        std::fputs("Fixture validation failed\n", stderr);
        return 1;
    }
    return 0;
} catch (const eastwood::Exception& e) {
    std::fprintf(stderr, "%s %s\n", e.getLocation().c_str(), e.getMessage().c_str());
    return 1;
}
