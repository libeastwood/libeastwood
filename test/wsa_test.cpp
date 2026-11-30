#include <eastwood/WsaFile.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

namespace {

std::string makeWsa(uint8_t first, uint8_t second)
{
    std::string bytes;
    constexpr std::array<uint16_t, 6> header{2, 4, 4, 1024, 24, 0};
    for (auto word : header) {
        bytes.push_back(static_cast<char>(word & 0xff));
        bytes.push_back(static_cast<char>(word >> 8));
    }
    bytes.append(12, '\0'); // Zero offsets; normal frames run consecutively.
    for (auto color : {first, second}) {
        // Format80 literal wrap around a single Format40 XOR pixel and terminator.
        bytes.append("\x85\x01", 2);
        bytes.push_back(static_cast<char>(color));
        bytes.append("\x80\x00\x00\x80", 4);
    }
    return bytes;
}

bool matchesFrame(const eastwood::Surface& surface, uint8_t first)
{
    if (surface.width() != 4 || surface.height() != 4 || surface.size() != 16)
        return false;
    const auto* pixels = static_cast<uint8_t*>(surface);
    return pixels && pixels[0] == first &&
           std::all_of(pixels + 1, pixels + 16, [](auto pixel) { return pixel == 0; });
}

} // namespace

int main()
{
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
}
