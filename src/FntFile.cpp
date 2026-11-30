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
    uint8_t* pixels = surface;

    for (char character : text) {
        const auto index = static_cast<uint8_t>(character);
        if (index >= _characters.size())
            continue;
        const auto &ch = _characters[index];
	const std::vector<uint8_t> &bitmap = ch.bitmap;

	for (std::size_t y = 0; y < ch.height; ++y) {
	    for (std::size_t pair = 0; pair < ch.width; ++pair) {
		const auto x = 2 * pair;
		uint8_t byte = bitmap[pair + y * ch.width];
		uint8_t lobyte = byte >> 4,
			hibyte = byte & 0x0F;

		if (hibyte!=0)
		    pixels[(offx + x) + ((ch.y_offset + y + offy) * surface.width())] = paloff + hibyte;

		if (lobyte!=0) //(2 < ch.width) lobyte!=0)
		    pixels[(offx + x + 1) + ((ch.y_offset + y + offy) * surface.width())] = paloff + lobyte;
	    };
	};
	offx += (2*ch.width) + 1;
    };
}

}
