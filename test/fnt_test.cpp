#include <eastwood/FntFile.h>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

namespace {

void writeWord(std::string &data, std::size_t at, uint16_t value)
{
    data[at] = static_cast<char>(value & 0xff);
    data[at + 1] = static_cast<char>(value >> 8);
}

bool renderLastGlyph(unsigned count)
{
    constexpr uint16_t offsets = 20;
    const auto widths = static_cast<uint16_t>(offsets + 2 * count);
    const auto metrics = static_cast<uint16_t>(widths + count);
    const auto bitmap = static_cast<uint16_t>(metrics + 2 * count);
    std::string data(bitmap + 4, '\0');
    writeWord(data, 0, static_cast<uint16_t>(data.size()));
    writeWord(data, 2, 0x0500);
    writeWord(data, 4, 0x000e);
    writeWord(data, 6, offsets);
    writeWord(data, 8, widths);
    writeWord(data, 10, bitmap);
    writeWord(data, 12, metrics);
    writeWord(data, 14, 0x1012);
    data[17] = static_cast<char>(count - 1);
    data[18] = 5;
    data[19] = 3;
    const auto last = count - 1;
    writeWord(data, offsets + 2 * last, bitmap);
    data[widths + last] = 3;
    data[metrics + 2 * last] = 1;
    data[metrics + 2 * last + 1] = 2;
    data[bitmap] = 0x21;
    data[bitmap + 1] = 0x03;
    data[bitmap + 2] = 0x54;
    data[bitmap + 3] = 0x76;

    std::istringstream input(data, std::ios::binary);
    eastwood::FntFile font(input);
    std::string text(1, static_cast<char>(last));
    if (count == 1) {
        // Missing bytes before and after the available glyph must not
        // displace its pixels or add to its measured width.
        text.insert(text.begin(), 'A');
        text.push_back(static_cast<char>(0xff));
    }
    uint16_t width, height;
    font.extents(text, width, height);
    eastwood::Surface surface(8, 5, 8, eastwood::Palette(0));
    font.render(text, surface, 1, 1, 8);
    const auto row = surface.row(2);
    if (!(width == 5 && height == 5 &&
          row[0] == 0 && row[1] == 9 && row[2] == 10 && row[3] == 11 &&
          row[4] == 0 && surface.row(1)[1] == 0 && surface.row(3)[4] == 15))
        return false;

    eastwood::Surface clipped(3, 3, 8, eastwood::Palette(0));
    font.render(text, clipped, 2, 1, 8);
    const auto lastRow = clipped.row(2);
    return lastRow[0] == 0 && lastRow[1] == 0 && lastRow[2] == 9 &&
           clipped.row(1)[2] == 0;
}

bool rendersLargeGlyph()
{
    constexpr unsigned rowBytes = 16;
    constexpr unsigned glyphRows = 17;
    constexpr unsigned bitmap = 25;
    std::string data(bitmap + rowBytes * glyphRows, '\0');
    writeWord(data, 0, static_cast<uint16_t>(data.size()));
    writeWord(data, 2, 0x0500);
    writeWord(data, 4, 0x000e);
    writeWord(data, 6, 20);
    writeWord(data, 8, 22);
    writeWord(data, 10, bitmap);
    writeWord(data, 12, 23);
    writeWord(data, 14, 0x1012);
    data[18] = glyphRows;
    data[19] = 2 * rowBytes;
    writeWord(data, 20, bitmap);
    data[22] = 2 * rowBytes;
    data[24] = glyphRows;
    data[bitmap] = 0x21;
    data[bitmap + 256] = 0x43;
    data.back() = 0x65;

    std::istringstream input(data, std::ios::binary);
    eastwood::FntFile font(input);
    const std::string text(1, '\0');
    eastwood::Surface surface(32, 17, 8, eastwood::Palette(0));
    font.render(text, surface, 0, 0, 0);
    const auto top = surface.row(0);
    const auto bottom = surface.row(16);
    return top[0] == 1 && top[1] == 2 && top[30] == 0 && top[31] == 0 &&
           bottom[0] == 3 && bottom[1] == 4 && bottom[2] == 0 &&
           bottom[30] == 5 && bottom[31] == 6;
}

bool emptyFontIgnoresText()
{
    const eastwood::FntFile font;
    uint16_t width = 1, height = 1;
    font.extents("text", width, height);
    eastwood::Surface surface(2, 2, 8, eastwood::Palette(0));
    surface.row(0)[0] = 42;
    font.render("text", surface, 0, 0, 0);
    return width == 0 && height == 0 &&
           surface.row(0)[0] == 42 && surface.row(0)[1] == 0 &&
           surface.row(1)[0] == 0 && surface.row(1)[1] == 0;
}

} // namespace

int main()
{
    if (!renderLastGlyph(1) || !renderLastGlyph(256) || !emptyFontIgnoresText() ||
        !rendersLargeGlyph()) {
        std::cerr << "FNT dimensions or rendered glyph pixels changed\n";
        return 1;
    }
}
