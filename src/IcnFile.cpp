#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <string>

#include "eastwood/StdDef.h"

#include "eastwood/Exception.h"
#include "eastwood/IcnFile.h"
#include "eastwood/IffFile.h"
#include "eastwood/Log.h"

namespace eastwood {

namespace {

struct TileLayout {
    std::size_t columns;
    std::size_t rows;
    std::size_t frames;
};

TileLayout tileLayout(std::size_t count, bool frameByFrame)
{
    if (!frameByFrame)
        return {1, 1, count};
    if (count == 24) // Radar station and light factory.
        return {2, 2, 6};
    if (count % 9 == 0)
        return {3, 3, count / 9};
    if (count % 6 == 0)
        return {3, 2, count / 6};
    if (count % 4 == 0)
        return {2, 2, count / 4};
    if (count >= 40 && count % 5 == 0)
        return {count / 5, 5, 1};
    return {1, 1, count};
}

void readRows(std::istream &input, std::vector<std::vector<uint8_t>> &rows,
              std::size_t count, std::size_t width)
{
    rows.reserve(count);
    std::array<uint8_t, 4096> block;
    const auto read = [&](uint8_t *bytes, std::size_t size) {
        if (!input.read(reinterpret_cast<char *>(bytes), static_cast<std::streamsize>(size)))
            throw Exception(LOG_ERROR, "IcnFile", "Incomplete ICN tile or palette data");
    };
    if (width > block.size()) {
        for (std::size_t i = 0; i < count; ++i)
            read(rows.emplace_back(width).data(), width);
        return;
    }
    const auto rowsPerBlock = block.size() / width;
    while (count) {
        const auto n = std::min(count, rowsPerBlock);
        read(block.data(), n * width);
        auto *first = block.data();
        for (std::size_t i = 0; i < n; ++i, first += width)
            rows.emplace_back(first, first + width);
        count -= n;
    }
}

IffChunk requireChunk(IffChunk chunk, IFF_ID expected, const char *name)
{
    if (!chunk || chunk->id != expected)
        throw Exception(LOG_ERROR, "readHeader",
                        std::string("Invalid ICN-File: No ") + name + " chunk found");
    return chunk;
}

struct TileGeometry {
    uint16_t width;
    uint16_t height;
    uint16_t packedBytes;
    uint8_t bits;
};

TileGeometry readGeometry(std::istream &input)
{
    std::array<uint8_t, 4> fields;
    if (!input.read(reinterpret_cast<char *>(fields.data()), fields.size()))
        throw Exception(LOG_ERROR, "readHeader", "Incomplete ICN SINF header");

    const auto [widthUnits, heightUnits, shift, bits] = fields;
    constexpr auto maxField = std::numeric_limits<uint16_t>::max();
    if (widthUnits == 0 || heightUnits == 0 || shift >= 16 || bits > 8)
        throw Exception(LOG_ERROR, "readHeader", "Invalid ICN tile geometry");
    const auto width = uint32_t{widthUnits} << shift;
    const auto height = uint32_t{heightUnits} << shift;
    // Keep the original SINF size conversion, using wide arithmetic until
    // we know that all three values fit the stored geometry.
    const auto packedBytes = ((uint64_t{width} * height) << shift) >> bits;
    if (width > maxField || height > maxField || packedBytes == 0 || packedBytes > maxField)
        throw Exception(LOG_ERROR, "readHeader", "Invalid ICN tile geometry");

    return {static_cast<uint16_t>(width), static_cast<uint16_t>(height),
            static_cast<uint16_t>(packedBytes), bits};
}

} // namespace

IcnFile::IcnFile(std::istream &stream, const Palette &palette, const MapFile &map) :
    _palette(palette), _map(map), _SSET(), _RPAL(), _RTBL(), _bpp(0), _tileSize(0), _width(0), _height(0)
{
    readHeader(stream);
}

IcnFile::IcnFile(std::istream &stream, const Palette &palette) :
    _palette(palette), _map(), _SSET(), _RPAL(), _RTBL(), _bpp(0), _tileSize(0), _width(0), _height(0)
{
    readHeader(stream);
}

IcnFile::IcnFile(std::istream &stream) :
    _palette(), _map(), _SSET(), _RPAL(), _RTBL(), _bpp(0), _tileSize(0), _width(0), _height(0)
{
    readHeader(stream);
}

void IcnFile::readHeader(std::istream &stream)
{
    IffFile iff(stream);
    if (!iff.getLevels() || iff.getGroupType() != ID_ICON)
        throw Exception(LOG_ERROR, __FUNCTION__, "Invalid ICN-File: No ICON chunk found");

    auto chunk = requireChunk(iff.getChunk(), ID_SINF, "SINF");
    const auto geometry = readGeometry(*chunk);
    _width = geometry.width;
    _height = geometry.height;
    _tileSize = geometry.packedBytes;
    _bpp = geometry.bits;

    chunk = requireChunk(iff.next(), ID_SSET, "SSET");
    if (chunk->size < 8)
        throw Exception(LOG_ERROR, __FUNCTION__, "Incomplete ICN SSET header");
    const auto reserved = chunk->getU16LE();
    const auto tileBytes = chunk->getU16LE();
    if (reserved != 0 || chunk->getU32LE() != ID_FILLER)
        throw Exception(LOG_WARNING, __FUNCTION__, "Suspicious ICN-File: Found non-null bytes where null bytes expected");
    readRows(*chunk, _SSET, tileBytes / _tileSize, _tileSize);

    chunk = requireChunk(iff.next(), ID_RPAL, "RPAL");
    const auto colors = std::size_t{1} << _bpp;
    readRows(*chunk, _RPAL, chunk->size / colors, colors);

    chunk = requireChunk(iff.next(), ID_RTBL, "RTBL");
    _RTBL.resize(chunk->size);
    if (!_RTBL.empty() && !chunk->read(reinterpret_cast<char *>(_RTBL.data()), _RTBL.size()))
        throw Exception(LOG_ERROR, __FUNCTION__, "Incomplete ICN reference table");
}

IcnFile::~IcnFile()
{
}

void IcnFile::createImage(uint16_t index, uint8_t *dest, uint16_t pitch)
{
    const std::vector<uint8_t>
	&palette = _RPAL.at(_RTBL.at(index)),
	&file = _SSET.at(index);

    if (_bpp == 4 && _width % 2 == 0) {
        // Each packed byte contributes two pixels through the tile's remap.
        // Start each output row at its own pitch, including in a tile sheet.
        const auto* packed = file.data();
        const auto* colors = palette.data();
        for (unsigned y = 0; y < _height; ++y) {
            auto* row = dest + static_cast<std::size_t>(y) * pitch;
            for (unsigned x = 0; x < _width; x += 2) {
                const auto pair = *packed++;
                row[x] = colors[pair >> 4];
                row[x + 1] = colors[pair & 0x0f];
            }
        }
        return;
    }

    for(auto y = 0, i = 0; y < _height; y++, dest += pitch)
	for(auto x = 0; x < _width; x++) {
	    dest[x++] = palette[file[i] >> _bpp];
	    dest[x] = palette[file[i++] & ((1<<_bpp)-1)];
	}
}

Surface IcnFile::getSurface(uint16_t index)
{
    if(!_palette)
	throw(Exception(LOG_ERROR, __FUNCTION__, "Object initialized without required Palette"));

    Surface pic(_width, _height, 8, _palette);

    createImage(index, pic, pic.pitch());

    LOG_INFO("File Nr.: %d (Size: %dx%d)", index, _width, _height);

    return pic;
}

Surface IcnFile::getTiles(uint16_t index, bool frameByFrame)
{
    if (!_map)
        throw Exception(LOG_ERROR, __FUNCTION__, "Object initialized without required MapFile");
    const auto &tiles = _map[index];
    const auto layout = tileLayout(tiles.size(), frameByFrame);

    // Surface uses a 16-bit pitch. Check before multiplying tile counts.
    constexpr auto maxPitch = std::numeric_limits<uint16_t>::max();
    if (!_width || layout.columns > static_cast<std::size_t>(maxPitch / _width) ||
        layout.frames > static_cast<std::size_t>(maxPitch / _width) / layout.columns)
        throw Exception(LOG_ERROR, "Surface", "Unsupported surface dimensions");

    const auto frameWidth = layout.columns * _width;
    Surface picture(static_cast<int32_t>(frameWidth * layout.frames),
                    static_cast<int32_t>(layout.rows * _height), 8, _palette);
    const auto pitch = picture.pitch();
    const auto tileRowStep = static_cast<std::size_t>(pitch) * _height;
    auto *pixels = static_cast<uint8_t *>(picture);

    auto tile = tiles.begin();
    for (std::size_t frame = 0; frame < layout.frames; ++frame) {
        for (std::size_t y = 0; y < layout.rows; ++y) {
            auto *row = pixels + y * tileRowStep + frame * frameWidth;
            for (std::size_t x = 0; x < layout.columns; ++x)
                createImage(*tile++, row + x * _width, pitch);
        }
    }
    return picture;
}

}
