#include <eastwood/ShpFile.h>

#include <array>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

namespace {

using Pixels = std::array<uint8_t, 4>;

std::string makeShp(const Pixels& first, const Pixels& second)
{
    std::string bytes;
    const auto word = [&](uint16_t value) {
        bytes.push_back(static_cast<char>(value & 0xff));
        bytes.push_back(static_cast<char>(value >> 8));
    };
    constexpr uint16_t firstOffset = 2 + 4 * 2;
    constexpr uint16_t frameSize = 10 + 4;
    word(3);
    word(firstOffset);
    word(firstOffset + frameSize);
    word(firstOffset); // Frame 2 reuses frame 0, after a different image.
    word(firstOffset + 2 * frameSize);

    const auto frame = [&](const Pixels& pixels) {
        word(2); // Format2 pixels without outer Format80 compression.
        bytes.push_back(2); // Slices.
        word(2); // Width.
        bytes.push_back(2); // Height.
        word(frameSize);
        word(pixels.size());
        for (auto pixel : pixels)
            bytes.push_back(static_cast<char>(pixel));
    };
    frame(first);
    frame(second);
    return bytes;
}

std::string makePalettedShp()
{
    // One 2x2 frame, flag 3: remap followed by literal Format2 pixels.
    std::string bytes("\x01\0\x06\0\x24\0\x03\0\x02\x02\0\x02\x1e\0\x04\0", 16);
    for (uint8_t i = 0; i < 16; ++i)
        bytes.push_back(static_cast<char>(32 + i));
    bytes.append("\x01\x02\x03\x04", 4);
    return bytes;
}

bool matchesFrame(const eastwood::Surface& surface, const Pixels& expected)
{
    if (surface.width() != 2 || surface.height() != 2 || surface.bpp() != 8)
        return false;
    const auto* pixels = static_cast<uint8_t*>(surface);
    if (!pixels)
        return false;
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            if (pixels[y * surface.pitch() + x] != expected[y * 2 + x])
                return false;
    return true;
}

} // namespace

int main()
{
    constexpr Pixels first{1, 2, 3, 4}, second{5, 0, 2, 8};
    constexpr Pixels expectedSecond{5, 0, 0, 8};
    std::istringstream input(makeShp(first, second), std::ios::binary);
    eastwood::ShpFile sprite(input, eastwood::Palette{});
    if (sprite.size() != 3 ||
        !matchesFrame(sprite.getSurface(2), first) ||
        !matchesFrame(sprite.getSurface(1), expectedSecond) ||
        !matchesFrame(sprite.getSurface(0), first) ||
        !matchesFrame(sprite.getSurface(2), first)) {
        std::cerr << "Unexpected pixels in shared or out-of-order SHP frames\n";
        return 1;
    }

    std::istringstream remappedInput(makePalettedShp(), std::ios::binary);
    eastwood::ShpFile remapped(remappedInput, eastwood::Palette{});
    if (!matchesFrame(remapped.getSurface(0), Pixels{33, 34, 35, 36})) {
        std::cerr << "Unexpected SHP literal palette remap\n";
        return 1;
    }

}
