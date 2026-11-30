#include <algorithm>
#include <array>
#include <span>

#include "eastwood/Exception.h"
#include "eastwood/FntFile.h"
#include "eastwood/Log.h"

namespace eastwood {
namespace {

uint16_t fontWord(std::span<const uint8_t> bytes, std::size_t offset)
{
    return static_cast<uint16_t>(bytes[offset] | (uint16_t{bytes[offset + 1]} << 8));
}

void readFontBytes(std::istream &stream, std::span<uint8_t> bytes)
{
    if (!bytes.empty() &&
        !stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw(Exception(LOG_ERROR, "FntFile", "Incomplete font data"));
}

void readFontAt(std::istream &stream, uint16_t offset, std::span<uint8_t> bytes)
{
    if (!stream.seekg(offset, std::ios::beg))
        throw(Exception(LOG_ERROR, "FntFile", "Could not seek to font data"));
    readFontBytes(stream, bytes);
}

} // namespace

FntFile::FntFile(std::istream &stream) : _characters(), _height(0)
{
    std::array<uint8_t, 20> header;
    readFontBytes(stream, header);
    if (fontWord(header, 2) != 0x0500 || fontWord(header, 4) != 0x000e ||
        fontWord(header, 6) != 0x0014)
        throw(Exception(LOG_ERROR, __FUNCTION__, "Invalid header"));

    // The glyph count is stored minus one; 0xff encodes 256 glyphs.
    const auto count = std::size_t{header[17]} + 1;
    _height = header[18];
    std::vector<uint8_t> offsets(2 * count);
    std::vector<uint8_t> widths(count);
    std::vector<uint8_t> metrics(2 * count);
    readFontBytes(stream, offsets);
    readFontAt(stream, fontWord(header, 8), widths);
    readFontAt(stream, fontWord(header, 12), metrics);

    _characters.resize(count);
    for (std::size_t index = 0; index < count; ++index) {
        auto &glyph = _characters[index];
        glyph.width = static_cast<uint8_t>((widths[index] + 1) / 2);
        glyph.height = metrics[2 * index + 1];
        glyph.y_offset = metrics[2 * index];
        glyph.bitmap.resize(std::size_t{glyph.width} * glyph.height);
        if (!glyph.bitmap.empty())
            readFontAt(stream, fontWord(offsets, 2 * index), glyph.bitmap);
    }
}

FntFile::~FntFile()
{
}

void FntFile::extents(std::string text, uint16_t& w, uint16_t& h) const
{
    w = 0;
    h = _height;

    for (char character : text) {
        const auto index = static_cast<uint8_t>(character);
        if (index >= _characters.size())
            continue;
        const auto &ch = _characters[index];
	w += (2 * ch.width) + 1;
    };
}

void FntFile::render(std::string text, Surface &surface, uint16_t offx, uint16_t offy, uint8_t paloff) const
{
    if (surface.bpp() != 8 || surface.width() <= 0 || surface.height() <= 0)
        return;
    const auto width = static_cast<std::size_t>(surface.width());
    const auto height = static_cast<std::size_t>(surface.height());
    if (offy >= height)
        return;

    std::size_t x = offx;
    for (char character : text) {
        if (x >= width)
            break;
        const auto index = static_cast<uint8_t>(character);
        if (index >= _characters.size())
            continue;
        const auto &glyph = _characters[index];
        const auto top = std::size_t{offy} + glyph.y_offset;
        const auto columns = std::min(width - x, std::size_t{2} * glyph.width);
        const auto rows = top < height ? std::min(height - top, std::size_t{glyph.height}) : 0;

        for (std::size_t y = 0; y < rows; ++y) {
            auto row = surface.row(top + y).subspan(x, columns);
            const auto start = y * glyph.width;
            for (std::size_t col = 0; col < columns; col += 2) {
                const auto packed = glyph.bitmap[start + col / 2];
                const auto left = packed & 0x0f;
                const auto right = packed >> 4;
                if (left != 0)
                    row[col] = static_cast<uint8_t>(paloff + left);
                if (right != 0 && col + 1 < columns)
                    row[col + 1] = static_cast<uint8_t>(paloff + right);
            }
        }
        x += std::size_t{2} * glyph.width + 1;
    }
}

}
