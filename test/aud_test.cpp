#include <eastwood/AudFile.h>

#include <algorithm>
#include <array>
#include <iostream>
#include <initializer_list>
#include <sstream>
#include <string>

namespace {

bool matchesIma(bool stereo)
{
    const uint8_t channels = stereo ? 2 : 1;
    std::string bytes;
    const auto little = [&](uint32_t value, unsigned count) {
        for (unsigned i = 0; i < count; ++i)
            bytes.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    };
    little(11025, 2);
    little(2 * (8 + channels), 4);
    little(8 * channels, 4);
    little(stereo ? 3 : 2, 1);
    little(99, 1);
    for (unsigned chunk = 0; chunk < 2; ++chunk) {
        little(channels, 2);
        little(4 * channels, 2);
        little(0x0000deaf, 4);
        little(chunk == 0 ? 0x11 : 0xf6, 1);
        if (stereo)
            little(chunk == 0 ? 0x99 : 0, 1);
    }

    std::istringstream input(bytes, std::ios::binary);
    const eastwood::AudFile file(input);
    const auto sound = file.getSound();
    constexpr std::array<uint8_t, 8> mono{2, 0, 4, 0, 15, 0, 247, 255};
    constexpr std::array<uint8_t, 16> stereoPcm{
        2, 0, 254, 255, 4, 0, 252, 255,
        15, 0, 252, 255, 247, 255, 252, 255,
    };
    const auto expected = stereo ? std::span<const uint8_t>(stereoPcm) : std::span<const uint8_t>(mono);
    return sound.frequency() == 11025 && sound.channels() == channels &&
           sound.format() == eastwood::FMT_S16LE && std::ranges::equal(sound.samples(), expected);
}

bool matchesSnd1()
{
    std::string bytes;
    const auto little = [&](uint32_t value, unsigned count) {
        for (unsigned i = 0; i < count; ++i)
            bytes.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    };
    const auto chunk = [&](unsigned samples, std::initializer_list<uint8_t> packed) {
        little(packed.size(), 2);
        little(samples, 2);
        little(0x0000deaf, 4);
        for (const auto byte : packed)
            little(byte, 1);
    };
    little(22050, 2);
    little(37, 4);
    little(19, 4);
    little(0, 1);
    little(1, 1);
    // Packed low-to-high deltas, PCM copy, clamping and both signs of the
    // single-sample delta, then repeat. Next chunk starts again at 128.
    chunk(14, {0x00, 0xe4, 0x40, 0xf0, 0x81, 200, 250, 0xa9, 0xb0, 0xc3});
    chunk(3, {0xc2});
    chunk(2, {0, 255});

    std::istringstream input(bytes, std::ios::binary);
    const auto sound = eastwood::AudFile(input).getSound();
    constexpr std::array<uint8_t, 19> expected{
        126, 125, 125, 126, 117, 125, 200, 250, 255, 239, 239, 239, 239, 239,
        128, 128, 128, 0, 255,
    };
    return sound.frequency() == 22050 && sound.channels() == 1 &&
           sound.format() == eastwood::FMT_U8 && std::ranges::equal(sound.samples(), expected);
}

} // namespace

int main()
{
    if (!matchesSnd1()) {
        std::cerr << "Unexpected Westwood AUD SND1 samples\n";
        return 1;
    }
    if (!matchesIma(false) || !matchesIma(true)) {
        std::cerr << "Unexpected Westwood AUD IMA samples\n";
        return 1;
    }
}
