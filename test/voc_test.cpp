#include <eastwood/VocFile.h>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <iostream>
#include <sstream>
#include <string>

int main()
{
    std::string data("Creative Voice File\x1a", 20);
    // Standard 26-byte VOC header, version 1.20 and its checksum.
    data.append("\x1a\x00\x14\x01\x1f\x11", 6);

    const auto addPcm = [&](std::initializer_list<unsigned char> samples) {
        data.push_back(1); // Legacy uncompressed PCM block.
        data.push_back(static_cast<char>(samples.size() + 2));
        data.append("\0\0\xa5\0", 4); // Remaining size bytes, rate, codec.
        for (auto sample : samples)
            data.push_back(static_cast<char>(sample));
    };
    addPcm({0x00, 0x40});
    addPcm({0x80});
    addPcm({0xc0, 0xff});
    data.push_back(0); // Terminator.

    std::istringstream input(data, std::ios::binary);
    eastwood::VocFile file(input);
    const auto sound = file.getSound();
    constexpr std::array<uint8_t, 5> expected{0x00, 0x40, 0x80, 0xc0, 0xff};
    if (sound.size() != expected.size() || sound.channels() != 1 ||
        sound.frequency() != 11025 || sound.format() != eastwood::FMT_U8) {
        std::cerr << "Unexpected decoded VOC PCM metadata\n";
        return 1;
    }
    const auto* samples = static_cast<uint8_t*>(sound);
    if (!samples || !std::equal(expected.begin(), expected.end(), samples)) {
        std::cerr << "Unexpected PCM samples from consecutive VOC blocks\n";
        return 1;
    }
}
