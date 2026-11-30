#include <limits>
#include <memory>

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

    if(iff.getGroupType() != ID_ICON)
	throw(Exception(LOG_ERROR, __FUNCTION__, "Invalid ICN-File: No ICON chunk found"));

    std::shared_ptr<IFFChunk> chunk = iff.getChunk();
    // Session Information
    if(chunk->id != ID_SINF)
	throw(Exception(LOG_ERROR, __FUNCTION__, "Invalid ICN-File: No SINF chunk found "));

    _width = chunk->get();
    _height = chunk->get();
    auto shift = chunk->get();
    _width <<= shift;
    _height <<= shift;
    _bpp = chunk->get();
    _tileSize = ((_width*_height)<<shift)>>_bpp;

    chunk = iff.next();

    // Structure Set
    if(chunk->id != ID_SSET)
	throw(Exception(LOG_ERROR, __FUNCTION__, "Invalid ICN-File: No SSET chunk found"));

    auto tmp = chunk->getU16LE();
    _SSET.resize(chunk->getU16LE()/_tileSize, std::vector<uint8_t>(_tileSize));

    if(tmp != 0 || chunk->getU32LE() != ID_FILLER)
	throw(Exception(LOG_WARNING, __FUNCTION__, "Suspicious ICN-File: Found non-null bytes where null bytes expected"));
    for(std::vector<std::vector<uint8_t> >::iterator file = _SSET.begin(); file != _SSET.end(); file++)
    	chunk->read(reinterpret_cast<char*>(&file->front()), file->size());

    chunk = iff.next();

    // RIFF Palette
    if(chunk->id != ID_RPAL)
	throw(Exception(LOG_ERROR, __FUNCTION__, "Invalid ICN-File: No RPAL chunk found"));
    _RPAL.resize(chunk->size >> _bpp, std::vector<uint8_t>(1<<_bpp));
    for(std::vector<std::vector<uint8_t> >::iterator pal = _RPAL.begin(); pal != _RPAL.end(); pal++)
    	chunk->read(reinterpret_cast<char*>(&pal->front()), pal->size());
    
    chunk = iff.next();

    // Reference table
    if(chunk->id != ID_RTBL)
	throw(Exception(LOG_ERROR, __FUNCTION__, "Invalid ICN-File: No RTBL chunk found"));
    _RTBL.resize(chunk->size);

    chunk->read(reinterpret_cast<char*>(&_RTBL.front()), _RTBL.size());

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
