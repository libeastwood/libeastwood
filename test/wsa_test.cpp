#include <eastwood/WsaFile.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

namespace {

std::string makeWsa(uint8_t first, uint8_t second, uint16_t frames = 2,
                    uint16_t width = 4, uint16_t height = 4)
{
    std::string bytes;
    const std::array<uint16_t, 6> header{frames, width, height, 1024, 24, 0};
    for (auto word : header) {
        bytes.push_back(static_cast<char>(word & 0xff));
        bytes.push_back(static_cast<char>(word >> 8));
    }
    bytes.append((static_cast<std::size_t>(frames) + 1) * 4, '\0');
    for (unsigned i = 0; i < frames; ++i) {
        const auto color = i % 2 ? second : first;
        // Format80 literal wrap around a single Format40 XOR pixel and terminator.
        bytes.append("\x85\x01", 2);
        bytes.push_back(static_cast<char>(color));
        bytes.append("\x80\x00\x00\x80", 4);
    }
    return bytes;
}

bool matchesFrame(const eastwood::Surface& surface, uint8_t first, int width = 4, int height = 4)
{
    if (surface.width() != width || surface.height() != height || surface.size() != width * height)
        return false;
    const auto* pixels = static_cast<uint8_t*>(surface);
    return pixels && pixels[0] == first &&
           std::all_of(pixels + 1, pixels + surface.size(), [](auto pixel) { return pixel == 0; });
}

bool matchesEmbeddedPalette()
{
    const auto regular = makeWsa(0x11, 0x22);
    std::string bytes("\x02\x00\x00\x00\x00\x00\x04\x00\x04\x00"
                      "\x00\x04\x00\x00", 14);
    for (unsigned offset : {30, 37, 44, 0}) {
        bytes.push_back(static_cast<char>(offset));
        bytes.append(3, '\0');
    }
    for (unsigned i = 0; i < 256; ++i) {
        bytes.push_back(static_cast<char>(i % 32));
        bytes.push_back(2);
        bytes.push_back(3);
    }
    bytes += regular.substr(24);
    std::istringstream input(bytes, std::ios::binary);
    const eastwood::WsaFile animation(input);
    const auto frame = animation.getSurface(1);
    auto palette = frame.palette();
    const auto color = palette[0x33];
    return animation.size() == 2 && animation.getFramesPer1024ms() == 1 &&
           matchesFrame(frame, 0x33) && color.r == 76 && color.g == 8 && color.b == 12;
}

class DecodeProbe : public eastwood::Decode {
public:
    using eastwood::Decode::decode80;
    using eastwood::Decode::decode40;
};

bool matchesFormat80Commands()
{
    const std::string encoded(
        "\x82" "AB" "\x00\x02\xc0\x00\x00"
        "\xfe\x03\x00" "C" "\xff\x03\x00\x01\x00\x80", 18);
    std::istringstream input(encoded, std::ios::binary);
    std::array<uint8_t, 14> decoded{};
    DecodeProbe::decode80(input, std::span(decoded));
    return std::string(reinterpret_cast<const char *>(decoded.data()), decoded.size()) == "ABABAABACCCBAB";
}

bool matchesFormat40Commands()
{
    // Short fill, copy and skip, then long skip, copy and fill.
    constexpr std::array<uint8_t, 21> encoded{
        0x00, 2, 3, 0x01, 4, 0x81, 0x80, 2, 0x00,
        0x80, 2, 0x80, 0x05, 0x06, 0x80, 2, 0xc0, 0x07, 0x80, 0, 0,
    };
    std::array<uint8_t, 10> output;
    output.fill(0x10);
    constexpr std::array<uint8_t, 10> expected{
        0x13, 0x13, 0x14, 0x10, 0x10, 0x10, 0x15, 0x16, 0x17, 0x17,
    };
    return DecodeProbe::decode40(encoded, output) == output.size() && output == expected;
}

bool matchesWsaExport()
{
    class NonSeekableOutput : public std::stringbuf {
        pos_type seekoff(off_type, std::ios::seekdir, std::ios::openmode) override
        {
            return pos_type(off_type(-1));
        }

        pos_type seekpos(pos_type, std::ios::openmode) override
        {
            return pos_type(off_type(-1));
        }
    };

    eastwood::Palette palette;
    palette[5] = {11, 22, 33, 0};
    std::array frames{
        eastwood::Surface(33, 9, 8, palette),
        eastwood::Surface(33, 9, 8, palette),
        eastwood::Surface(33, 9, 8, palette),
    };
    // Force a first-frame delta larger than the 297-byte output image.
    for (std::size_t i = 0; i < frames[0].pixels().size(); ++i)
        frames[0].pixels()[i] = static_cast<uint8_t>(1 + i % 251);
    frames[1] = frames[0];
    frames[1].pixels()[0] = 5;
    frames[1].pixels().back() = 99;
    frames[2] = frames[1]; // Identical images still occupy distinct frames.

    NonSeekableOutput buffer;
    std::ostream output(&buffer);
    if (!eastwood::WsaFile::saveDuneWSA(output, frames))
        return false;
    const auto bytes = buffer.str();
    if (bytes.size() < 28)
        return false;
    const auto readWord = [&](std::size_t at) {
        return static_cast<uint32_t>(static_cast<unsigned char>(bytes[at])) |
            (static_cast<uint32_t>(static_cast<unsigned char>(bytes[at + 1])) << 8);
    };
    const auto readOffset = [&](std::size_t at) {
        return readWord(at) | (readWord(at + 2) << 16);
    };
    if (readWord(0) != 3 || readWord(2) != 33 || readWord(4) != 9 ||
        readWord(6) <= frames[0].pixels().size() || readOffset(8) != 28 ||
        !(readOffset(8) < readOffset(12) && readOffset(12) < readOffset(16)) ||
        readOffset(20) != bytes.size() || readOffset(24) != 0)
        return false;

    std::istringstream input(bytes, std::ios::binary);
    const eastwood::WsaFile animation(input, palette);
    if (animation.size() != frames.size())
        return false;
    for (const uint16_t index : {2, 0, 1, 2}) {
        const auto decoded = animation.getSurface(index);
        if (decoded.width() != 33 || decoded.height() != 9 ||
            !std::ranges::equal(decoded.pixels(), frames[index].pixels()))
            return false;
        auto colors = decoded.palette();
        if (colors[5].r != 11 || colors[5].g != 22 || colors[5].b != 33)
            return false;
    }
    return true;
}

} // namespace

int main()
{
    if (!matchesWsaExport()) {
        std::cerr << "Dune II WSA export did not round-trip\n";
        return 1;
    }
    if (!matchesFormat40Commands()) {
        std::cerr << "Unexpected copy, fill, or skip output from Format40\n";
        return 1;
    }
    if (!matchesFormat80Commands()) {
        std::cerr << "Unexpected literal, copy, or fill output from Format80\n";
        return 1;
    }
    if (!matchesEmbeddedPalette()) {
        std::cerr << "Unexpected WSA embedded palette or frame data\n";
        return 1;
    }
    eastwood::Palette palette;
    std::istringstream first(makeWsa(0x11, 0x22), std::ios::binary);
    const eastwood::WsaFile animation(first, palette);
    const auto finalFrame = animation.getSurface(1);
    if (animation.size() != 2 ||
        !matchesFrame(finalFrame, 0x33) ||
        !matchesFrame(animation.getSurface(0), 0x11) ||
        !matchesFrame(animation.getSurface(1), 0x33)) {
        std::cerr << "Unexpected WSA frame during out-of-order lookup\n";
        return 1;
    }

    std::istringstream second(makeWsa(0x44, 0x88), std::ios::binary);
    const eastwood::WsaFile continuation(second, palette, finalFrame);
    if (!matchesFrame(continuation.getSurface(0), 0x77) ||
        !matchesFrame(continuation.getSurface(1), 0xff) ||
        !matchesFrame(finalFrame, 0x33)) {
        std::cerr << "Unexpected WSA continuation frame or modified seed frame\n";
        return 1;
    }
    std::istringstream wideInput(makeWsa(0x11, 0x22, 2, 48, 32), std::ios::binary);
    const eastwood::WsaFile wide(wideInput, palette);
    if (!matchesFrame(wide.getSurface(0), 0x11, 48, 32) ||
        !matchesFrame(wide.getSurface(1), 0x33, 48, 32) ||
        !matchesFrame(wide.getSurface(0), 0x11, 48, 32)) {
        std::cerr << "Large WSA workspace changed frame output\n";
        return 1;
    }
    constexpr uint16_t manyFrames = 6001; // Compressed payload crosses two 16 KiB boundaries.
    std::istringstream longInput(makeWsa(0x11, 0x22, manyFrames), std::ios::binary);
    const eastwood::WsaFile longAnimation(longInput, palette);
    if (longAnimation.size() != manyFrames || !longInput.good() ||
        longInput.rdbuf()->sgetc() != std::char_traits<char>::eof() ||
        !matchesFrame(longAnimation.getSurface(manyFrames - 1), 0x11) ||
        !matchesFrame(longAnimation.getSurface(manyFrames - 2), 0) ||
        !matchesFrame(longAnimation.getSurface(1), 0x33)) {
        std::cerr << "WSA block buffering changed frames or source stream state\n";
        return 1;
    }

}
