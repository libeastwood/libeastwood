#include <eastwood/VocFile.h>

#include <algorithm>
#include <initializer_list>
#include <iostream>
#include <sstream>
#include <string>

bool explicitRatePcm()
{
    std::string data("Creative Voice File\x1a", 20);
    data.append("\x1a\x00\x14\x01\x1f\x11", 6);
    data.append("\x09\x0f\x00\x00", 4); // Type 9, 12-byte header and 3 samples.
    data.append("\x22\x56\x00\x00\x08\x01\x00\x00\x00\x00\x00\x00", 12);
    data.append("\x10\x80\xf0", 3);
    // A marker and a NUL-terminated annotation must not change or end PCM.
    data.append("\x04\x02\x00\x00\x34\x12", 6);
    data.append("\x05\x08\x00\x00", 4);
    data.append("Take 12", 8);
    data.append("\x02\x01\x00\x00\x18\x00", 6); // Continue, then terminate.

    std::istringstream input(data, std::ios::binary);
    eastwood::VocFile file(input);
    const auto sound = file.getSound();
    if (sound.size() != 4 || sound.frequency() != 22050 ||
        sound.channels() != 1 || sound.format() != eastwood::FMT_U8)
        return false;
    const auto *samples = static_cast<uint8_t*>(sound);
    return samples && samples[0] == 0x10 && samples[1] == 0x80 && samples[2] == 0xf0 && samples[3] == 0x18;
}

bool wrappedPcm()
{
    std::string data("VTLK\x00\x00\x00\x00", 8);
    data.append("Creative Voice File\x1a", 20);
    data.append("\x1a\x00\x14\x01\x1f\x11", 6);
    data.append("\x01\x04\x00\x00\xa5\x00\x18\xe8", 8);
    // A final complete block without a terminator tests ordinary EOF
    // and rewinding the same reader for a second decode.
    std::istringstream input(data, std::ios::binary);
    eastwood::VocFile file(input);
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto sound = file.getSound();
        if (sound.size() != 2 || sound.channels() != 1 ||
            sound.frequency() != 11025 || sound.format() != eastwood::FMT_U8)
            return false;
        const auto *samples = static_cast<uint8_t*>(sound);
        if (!samples || samples[0] != 0x18 || samples[1] != 0xe8)
            return false;
    }
    return true;
}

bool pausesKeepDuration()
{
    std::string data("Creative Voice File\x1a", 20);
    data.append("\x1a\x00\x14\x01\x1f\x11", 6);
    data.append("\x03\x03\x00\x00\x01\x00\xa5", 7); // Two leading cycles at 11025 Hz.
    data.append("\x01\x03\x00\x00\xd2\x00\x10", 7); // PCM at 22050 Hz.
    data.append("\x03\x03\x00\x00\x03\x00\xa5", 7); // Four cycles at 11025 Hz.
    data.append("\x01\x03\x00\x00\xd2\x00\x40", 7);
    data.append("\x03\x03\x00\x00\x02\x00\xd2", 7); // Three cycles at 22050 Hz.
    data.append("\x01\x03\x00\x00\xd2\x00\xc0", 7);
    data.append("\x03\x03\x00\x00\x00\x00\xd2", 7); // One cycle, not zero.
    data.append("\x01\x03\x00\x00\xd2\x00\xf0\x00", 8);

    std::istringstream input(data, std::ios::binary);
    eastwood::VocFile file(input);
    const auto sound = file.getSound();
    const uint8_t expected[] = {
        0x80, 0x80, 0x80, 0x80,
        0x10, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
        0x40, 0x80, 0x80, 0x80, 0xc0, 0x80, 0xf0,
    };
    const auto *samples = static_cast<uint8_t *>(sound);
    return sound.size() == sizeof(expected) && sound.frequency() == 22050 &&
        sound.channels() == 1 && sound.format() == eastwood::FMT_U8 && samples &&
        std::equal(expected, expected + sizeof(expected), samples);
}

bool explicitStereo16()
{
    std::string data("Creative Voice File\x1a", 20);
    data.append("\x1a\x00\x14\x01\x1f\x11", 6);
    data.append("\x09\x10\x00\x00", 4);
    data.append("\x22\x56\x00\x00\x10\x02\x04\x00\x00\x00\x00\x00", 12);
    data.append("\x00\x80\xff\x7f", 4); // Left minimum, right maximum.
    data.append("\x03\x03\x00\x00\x00\x00\xd2", 7); // One silent stereo frame.
    data.append("\x02\x04\x00\x00\x01\x00\xff\xff\x00", 9);

    std::istringstream input(data, std::ios::binary);
    eastwood::VocFile file(input);
    const auto sound = file.getSound();
    const uint8_t expected[] = {0x00, 0x80, 0xff, 0x7f, 0, 0, 0, 0, 1, 0, 0xff, 0xff};
    const auto *samples = static_cast<uint8_t *>(sound);
    return sound.size() == sizeof(expected) && sound.frequency() == 22050 &&
        sound.channels() == 2 && sound.format() == eastwood::FMT_S16LE && samples &&
        std::equal(expected, expected + sizeof(expected), samples);
}

bool extendedStereo()
{
    std::string data("Creative Voice File\x1a", 20);
    data.append("\x1a\x00\x14\x01\x1f\x11", 6);
    data.append("\x08\x04\x00\x00\x00\xe7\x00\x01", 8); // 20000 Hz stereo.
    data.append("\x01\x04\x00\x00\xa5\x01\x10\xf0", 8); // Ignore the legacy attributes.
    data.append("\x02\x02\x00\x00\x40\xc0\x00", 7);

    std::istringstream input(data, std::ios::binary);
    eastwood::VocFile file(input);
    const auto sound = file.getSound();
    const uint8_t expected[] = {0x10, 0xf0, 0x40, 0xc0};
    const auto *samples = static_cast<uint8_t *>(sound);
    return sound.size() == sizeof(expected) && sound.frequency() == 20000 &&
        sound.channels() == 2 && sound.format() == eastwood::FMT_U8 && samples &&
        std::equal(expected, expected + sizeof(expected), samples);
}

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
    addPcm({}); // A zero-sample block must not require a buffer.
    addPcm({0x00, 0x40});
    data.append("\x02\x01\x00\x00\x80", 5); // Continue legacy PCM.
    addPcm({0xc0, 0xff});
    std::string allSamples("\x00\x40\x80\xc0\xff", 5);
    // Decode enough ordinary blocks to exercise repeated buffer growth.
    for (unsigned block = 0; block < 430; ++block) {
        const auto first = static_cast<unsigned char>(block);
        const auto second = static_cast<unsigned char>(block >> 1);
        addPcm({first, second, 0x80});
        allSamples.push_back(static_cast<char>(first));
        allSamples.push_back(static_cast<char>(second));
        allSamples.push_back(static_cast<char>(0x80));
    }
    data.push_back(0); // Terminator.

    std::istringstream input(data, std::ios::binary);
    eastwood::VocFile file(input);
    const auto sound = file.getSound();
    if (sound.size() != allSamples.size() || sound.channels() != 1 ||
        sound.frequency() != 11025 || sound.format() != eastwood::FMT_U8) {
        std::cerr << "Unexpected decoded VOC PCM metadata\n";
        return 1;
    }
    const auto* samples = static_cast<uint8_t*>(sound);
    if (!samples || !std::equal(allSamples.begin(), allSamples.end(), reinterpret_cast<const char*>(samples))) {
        std::cerr << "Unexpected PCM samples from consecutive VOC blocks\n";
        return 1;
    }
    if (!explicitRatePcm()) {
        std::cerr << "Unexpected explicit-rate VOC PCM output\n";
        return 1;
    }
    if (!wrappedPcm()) {
        std::cerr << "Unexpected wrapped VOC PCM output\n";
        return 1;
    }
    if (!pausesKeepDuration()) {
        std::cerr << "Unexpected VOC silence duration\n";
        return 1;
    }
    if (!explicitStereo16()) {
        std::cerr << "Unexpected explicit VOC stereo output\n";
        return 1;
    }
    if (!extendedStereo()) {
        std::cerr << "Unexpected extended VOC stereo output\n";
        return 1;
    }
}
