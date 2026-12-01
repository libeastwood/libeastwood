#include <eastwood/TmpFile.h>

#include <algorithm>
#include <iostream>
#include <sstream>
#include <string>

namespace {

bool matchesTmp(bool redAlert)
{
    constexpr unsigned tileBytes = 24 * 24;
    const unsigned header = redAlert ? 40 : 32;
    const unsigned imageIndex = header + 2 * tileBytes;
    const unsigned end = imageIndex + (redAlert ? 12 : 8);
    std::string bytes(header, '\0');
    const auto put = [&](std::size_t offset, uint32_t value, unsigned count) {
        for (unsigned i = 0; i < count; ++i)
            bytes[offset + i] = static_cast<char>((value >> (8 * i)) & 0xff);
    };
    put(0, 24, 2);
    put(2, 24, 2);
    put(4, 4, 4);
    if (redAlert) {
        put(8, 2, 2);
        put(10, 2, 2);
        put(12, end, 4);
        put(16, header, 4);
        put(28, imageIndex + 4, 4);
        put(32, imageIndex + 8, 4);
        put(36, imageIndex, 4);
    } else {
        put(8, end, 4);
        put(12, header, 4);
        put(24, imageIndex + 4, 4);
        put(28, imageIndex, 4);
    }
    bytes.append(tileBytes, '\x07');
    bytes.append(tileBytes, '\xc1');
    bytes.append("\x01\xff\0\x01", 4);
    bytes.resize(end, '\0');

    std::istringstream input(bytes, std::ios::binary);
    const eastwood::TmpFile tmp(input);
    const auto atlas = tmp.getSurface(eastwood::Palette{});
    if (tmp.size() != 4 || tmp.widthInTiles() != (redAlert ? 2 : 4) ||
        tmp.heightInTiles() != (redAlert ? 2 : 1) ||
        atlas.width() != (redAlert ? 48 : 96) || atlas.height() != (redAlert ? 48 : 24))
        return false;
    constexpr uint8_t values[]{0xc1, 0, 7, 0xc1};
    for (std::size_t index = 0; index < tmp.size(); ++index) {
        const auto tile = tmp.getTile(index, eastwood::Palette{});
        const auto column = index % tmp.widthInTiles();
        const auto row = index / tmp.widthInTiles();
        for (unsigned y = 0; y < 24; ++y) {
            const auto blend = atlas.row(24 * row + y).subspan(24 * column, 24);
            if (!std::ranges::equal(blend, tile.row(y)) ||
                !std::ranges::all_of(blend, [&](auto pixel) { return pixel == values[index]; }))
                return false;
        }
    }
    return true;
}

} // namespace

int main()
{
    if (!matchesTmp(false) || !matchesTmp(true)) {
        std::cerr << "Unexpected TMP tile placement or pixels\n";
        return 1;
    }
}
