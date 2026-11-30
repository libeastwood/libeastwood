#include <algorithm>
#include <initializer_list>
#include <iostream>
#include <sstream>
#include <stdexcept>

#include "eastwood/Sound.h"

namespace {

void require(bool success, const char *message)
{
    if (!success)
        throw std::runtime_error(message);
}

std::string encode(eastwood::AudioFormat format, uint8_t channels, uint32_t rate,
    std::initializer_list<uint8_t> samples)
{
    auto *bytes = new uint8_t[samples.size()];
    std::copy(samples.begin(), samples.end(), bytes);
    eastwood::Sound sound(static_cast<uint32_t>(samples.size()), bytes, channels, rate, format);
    std::stringbuf bytesOut;
    std::ostream out(&bytesOut);
    sound.saveWAV(out);
    require(out.good(), "writing to a plain std::ostream failed");
    require(bytesOut.view().size() == sound.wavSize(), "WAV size does not match encoded bytes");
    return bytesOut.str();
}

}

int main()
{
    try {
        const auto u8 = encode(eastwood::FMT_U8, 1, 11025, {0x00, 0x80, 0xff});
        const std::string expected(
            "RIFF\x28\x00\x00\x00" "WAVEfmt \x10\x00\x00\x00"
            "\x01\x00\x01\x00\x11\x2b\x00\x00\x11\x2b\x00\x00"
            "\x01\x00\x08\x00" "data\x03\x00\x00\x00\x00\x80\xff\x00", 48);
        require(u8 == expected, "plain stream WAV header or PCM bytes changed");

        const auto s8 = encode(eastwood::FMT_S8, 1, 8000, {0x80, 0x00, 0x7f});
        require(s8.substr(44) == std::string("\x00\x80\xff\x00", 4),
            "signed 8-bit conversion or alignment is incorrect");
        require(s8.substr(4, 4) == std::string("\x28\x00\x00\x00", 4),
            "RIFF size must include the pad byte");
        require(s8.substr(40, 4) == std::string("\x03\x00\x00\x00", 4),
            "PCM size must exclude the pad byte");

        const auto le = encode(eastwood::FMT_U16LE, 2, 16000, {0x34, 0x12, 0xcd, 0xab});
        require(le.substr(0, 4) == "RIFF" && le.substr(44) == std::string("\x34\x92\xcd\x2b", 4),
            "unsigned 16-bit little-endian conversion corrupted the sample");
        require(le.substr(28, 6) == std::string("\x00\xfa\x00\x00\x04\x00", 6),
            "stereo byte rate or frame size is incorrect");

        const auto be = encode(eastwood::FMT_U16BE, 1, 16000, {0x12, 0x34, 0xab, 0xcd});
        require(be.substr(0, 4) == "RIFX" && be.substr(44) == std::string("\x92\x34\x2b\xcd", 4),
            "unsigned 16-bit big-endian conversion corrupted the sample");
        require(be.substr(4, 4) == std::string("\x00\x00\x00\x28", 4),
            "RIFX container size is not big-endian");
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
