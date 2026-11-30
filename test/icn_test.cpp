#include <eastwood/IcnFile.h>

#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

namespace {

std::string chunk(const char* tag, const std::string& payload)
{
    std::string bytes(tag, 4);
    const auto size = static_cast<uint32_t>(payload.size());
    for (int shift : {24, 16, 8, 0})
        bytes.push_back(static_cast<char>((size >> shift) & 0xff));
    return bytes + payload;
}

std::string makeIcn()
{
    // Each 8x8 tile has 32 bytes of paired four-bit color indices.
    std::string tiles("\0\0\x40\0\0\0\0\0", 8);
    for (unsigned pair = 0; pair < 32; ++pair)
        tiles.push_back(static_cast<char>(((pair % 16) << 4) | (15 - pair % 16)));
    for (unsigned pair = 0; pair < 32; ++pair)
        tiles.push_back(static_cast<char>(((15 - pair % 16) << 4) | (pair % 16)));
    std::string remaps;
    for (unsigned index = 0; index < 16; ++index)
        remaps.push_back(static_cast<char>(index));
    for (unsigned index = 0; index < 16; ++index)
        remaps.push_back(static_cast<char>(32 + index));

    return chunk("FORM", "ICON" +
        chunk("SINF", std::string("\x01\x01\x03\x04", 4)) +
        chunk("SSET", tiles) + chunk("RPAL", remaps) +
        chunk("RTBL", std::string("\0\x01", 2)));
}

bool checkRectangularTile()
{
    // SINF dimensions are in 8-pixel units for this ordinary 4-bit tile.
    const auto data = chunk("FORM", "ICON" +
        chunk("SINF", std::string("\x02\x01\x03\x04", 4)) +
        chunk("SSET", std::string("\0\0\x40\0\0\0\0\0", 8) +
              std::string(64, '\x12')) +
        chunk("RPAL", std::string("\0\x07\x0b", 3) + std::string(13, '\0')) +
        chunk("RTBL", std::string(2, '\0')));
    std::istringstream input(data, std::ios::binary);
    eastwood::IcnFile icon(input, eastwood::Palette{});
    const auto tile = icon.getSurface(0);
    const auto *pixels = static_cast<uint8_t *>(tile);
    if (icon.size() != 1 || tile.width() != 16 || tile.height() != 8 || !pixels)
        return false;
    for (unsigned i = 0; i < 128; ++i)
        if (pixels[i] != (i % 2 == 0 ? 7 : 11))
            return false;
    return true;
}

} // namespace

int main()
{
    if (!checkRectangularTile()) {
        std::cerr << "Unexpected rectangular ICN tile geometry\n";
        return 1;
    }
    std::istringstream input(makeIcn(), std::ios::binary);
    // One MAP row; display the second tile before the first.
    std::istringstream mapInput(std::string("\x01\0\x01\0\0\0", 6), std::ios::binary);
    const eastwood::MapFile map(mapInput);
    eastwood::IcnFile icon(input, eastwood::Palette{}, map);
    const auto single = icon.getSurface(0);
    const auto row = icon.getTiles(0, false);
    if (icon.size() != 2 || single.width() != 8 || single.height() != 8 ||
        row.width() != 16 || row.height() != 8) {
        std::cerr << "Unexpected ICN tile layout\n";
        return 1;
    }

    const auto* singlePixels = static_cast<uint8_t*>(single);
    const auto* rowPixels = static_cast<uint8_t*>(row);
    if (!singlePixels || !rowPixels)
        return 1;
    for (unsigned y = 0; y < 8; ++y) {
        for (unsigned x = 0; x < 8; ++x) {
            const auto pair = (4 * y + x / 2) % 16;
            const auto first = x % 2 ? 15 - pair : pair;
            const auto second = 32 + (15 - first);
            if (singlePixels[y * single.pitch() + x] != first ||
                rowPixels[y * row.pitch() + x] != second ||
                rowPixels[y * row.pitch() + 8 + x] != first) {
                std::cerr << "Unexpected ICN palette index or MAP tile order\n";
                return 1;
            }
        }
    }
}
