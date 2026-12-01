#include <eastwood/AudFile.h>

#include <algorithm>
#include <array>
#include <sstream>
#include <string>

int main()
{
    // Minimal C++ API smoke test for builds without Python. Codec behavior
    // and sound ownership are exercised by the Python test suite.
    constexpr std::array<uint8_t, 22> aud{
        0x22, 0x56, 10, 0, 0, 0, 2, 0, 0, 0, 0, 1,
        2, 0, 2, 0, 0xaf, 0xde, 0, 0, 0x00, 0xff,
    };
    std::istringstream input(std::string(reinterpret_cast<const char*>(aud.data()), aud.size()),
                             std::ios::binary);
    const auto sound = eastwood::AudFile(input).getSound();
    constexpr std::array<uint8_t, 2> expected{0x00, 0xff};
    return (sound.frequency() == 22050 && sound.channels() == 1 &&
            sound.format() == eastwood::FMT_U8 && std::ranges::equal(sound.samples(), expected))
               ? 0 : 1;
}
