#include <algorithm>
#include <cstdarg>
#include <cstring>
#include <limits>
#include <memory>
#include "eastwood/StdDef.h"

#include "eastwood/Log.h"

#include "eastwood/Exception.h"
#include "eastwood/ShpFile.h"

namespace eastwood {

static inline uint32_t getIndex(const uint32_t x) {
    return (x & (TILE_NORMAL-1));
}

static inline TileType getType(const uint32_t x) {
    return static_cast<TileType>(x & static_cast<uint32_t>(TILE_NORMAL-1)<<16);
}

ShpFile::ShpFile(std::istream &stream, Palette palette, ShpFormat format) :
    Decode(stream, 0, 0, palette), _index(1), _size(0), _format(format)
{
    LOG_DEBUG("Reading file as %d", _format);
    if(_format == SHP_DUNE2) {
        readDuneIndex();
    } else if (_format == SHP_CNC) {
        readCnCIndex();
    } else {
        LOG_DEBUG("Format not currently handled");
        throw(Exception(LOG_ERROR, "ShpFile", "Specified format not currently handled"));
    }
}

ShpFile::~ShpFile()
{
}

void ShpFile::readDuneIndex()
{
    const auto fileSize = streamSize();
    constexpr int frameHeaderSize = 10;
    if (fileSize < 6)
        throw Exception(LOG_ERROR, __FUNCTION__, "Incomplete SHP index");

    _size = readU16LE();
    if (!_size)
        throw Exception(LOG_ERROR, __FUNCTION__, "SHP has no frames");

    // The original variant stores 16-bit offsets from the start of the file.
    // The later variant stores 32-bit offsets relative to the frame count.
    _stream.ignore(2);
    const bool wideOffsets = readU16LE() == 0;
    const uint32_t headerSize = 2u + (_size + 1u) * (wideOffsets ? 4u : 2u);
    if (fileSize < headerSize)
        throw Exception(LOG_ERROR, __FUNCTION__, "Incomplete SHP index");

    _stream.seekg(2, std::ios::beg);
    const auto readOffset = [&]() -> uint64_t {
        return wideOffsets ? 2ull + readU32LE() : readU16LE();
    };

    if (fileSize > std::numeric_limits<uint32_t>::max())
        throw Exception(LOG_ERROR, __FUNCTION__, "SHP file is too large");

    _index.resize(_size);
    std::vector<uint32_t> boundaries;
    boundaries.reserve(_size + 1u);
    for (auto &frame : _index)
    {
        const auto start = readOffset();
        if (!_stream || start < headerSize || start + frameHeaderSize > static_cast<uint64_t>(fileSize))
            throw Exception(LOG_ERROR, __FUNCTION__, "Invalid SHP frame offset");
        frame.startOffset = static_cast<uint32_t>(start);
        boundaries.push_back(frame.startOffset);
    }

    const auto end = readOffset();
    if (!_stream || end > static_cast<uint64_t>(fileSize))
        throw Exception(LOG_ERROR, __FUNCTION__, "Invalid SHP end offset");
    boundaries.push_back(static_cast<uint32_t>(end));

    // Frames in retail SHP files can reuse an earlier image out of order.
    std::sort(boundaries.begin(), boundaries.end());
    for (auto &frame : _index)
    {
        const auto next = std::upper_bound(boundaries.begin(), boundaries.end(), frame.startOffset);
        if (next == boundaries.end() || *next - frame.startOffset < frameHeaderSize)
            throw Exception(LOG_ERROR, __FUNCTION__, "Incomplete SHP frame");
        frame.endOffset = *next - 1;
    }
}

void ShpFile::readCnCIndex()
{
    uint32_t fileSize = streamSize();
    uint16_t offset = 0;
    uint32_t tmpint;
    uint32_t lrgframe = 0;
    uint32_t fmt20count = 0;
    uint32_t fmt40count = 0;
    uint32_t fmt80count = 0;

    // First get number of files in shp-file
    _size = readU16LE();
    LOG_DEBUG("Size read from file was %d", _size);
    
    if(_size == 0)
	throw(Exception(LOG_ERROR, "ShpFile", "There are no files in this SHP-File!"));


    if(fileSize < static_cast<uint32_t>((_size * 4) + 2 + 2)) {
        LOG_DEBUG("Shp not the expected size");
	throw(Exception(LOG_ERROR, "ShpFile", "SHP file header is incomplete! Header should be %d bytes big, but file is only %d bytes long.",(_size * 4) + 2 + 2, fileSize));
    }
    
    //skip 2 unknown int16
    _stream.ignore(4);
    
    _width = readU16LE();
    _height = readU16LE();
    
    //another unknown int32
    _stream.ignore(4);
    
    _index.resize(_size + 2);

    // now fill Index with start and end-offsets
    for(uint16_t i = 0; i < _size + 2; i++) {
        tmpint = readU32LE();
        _index.at(i).startOffset = tmpint & 0x00FFFFFF;
        _index.at(i).imgFormat = tmpint >> 24;
        tmpint = readU32LE();
        _index.at(i).refOffset = tmpint & 0x00FFFFFF;
        _index.at(i).refFormat = tmpint >> 24;
        //LOG_DEBUG("Frame %d Offset %d, format %d", i, _index.at(i).startOffset, _index.at(i).imgFormat);
        #ifndef NDEBUG
        switch(_index.at(i).imgFormat){
        case 0x20:
            fmt20count++;
            break;
        case 0x40:
            fmt40count++;
            break;
        case 0x80:
            fmt80count++;
            break;
        default:
            break;
        }
        #endif
    }
    
    LOG_DEBUG("\nFMT20:%d\nFMT40:%d\nFMT80:%d", fmt20count, fmt40count, fmt80count);
}

static void apply_pal_offsets(const std::vector<uint8_t> &offsets, uint8_t *data, uint16_t length)
{
    for (uint16_t i = 0; i < length; i++)
	data[i] = offsets[data[i]];
}

Surface ShpFile::getSurface(uint16_t fileIndex)
{
    uint8_t* imageOut = NULL;
    switch(_format){
    case SHP_DUNE2:
        LOG_DEBUG("Decoding Dune2 format");
        return decodeDune(fileIndex);
        break;
    case SHP_CNC:
        imageOut = new uint8_t[_width * _height];
        LOG_DEBUG("Decoding CnC format");
        decodeCnC(fileIndex, imageOut);
        return Surface(imageOut, _width, _height, 8, _palette);
        break;
    default:
        LOG_DEBUG("Format not currently handled");
        throw(Exception(LOG_ERROR, "ShpFile", "Specified format not currently handled"));
        break;
    }
}

Surface ShpFile::getSurfaceArray(uint8_t tilesX, uint8_t tilesY, ...) {
    std::vector<uint32_t> tiles(tilesX*tilesY);

    va_list arg_ptr;
    va_start(arg_ptr, tilesY);

    for(auto i = 0; i < tilesX*tilesY; i++) {
	tiles[i] = va_arg( arg_ptr, uint32_t );
	if(getIndex(tiles[i]) >= _size)
	    throw(Exception(LOG_ERROR, __FILE__, "getSurfaceArray(): There exist only %d files in this *.shp.",_size));
    }

    va_end(arg_ptr);
    return getSurfaceArray(tilesX, tilesY, tiles.data());
}

Surface ShpFile::getSurfaceArray(const uint8_t tilesX, const uint8_t tilesY, const uint32_t *tiles) {
    if (!tilesX || !tilesY || !tiles)
        throw Exception(LOG_ERROR, __FUNCTION__, "A tile grid and indices are required");

    Surface first = getSurface(getIndex(tiles[0]));
    const int width = first.width();
    const int height = first.height();
    Surface pic(width * tilesX, height * tilesY, 8, _palette);

    for (int row = 0; row < tilesY; ++row)
        for (int column = 0; column < tilesX; ++column)
        {
            const int index = row * tilesX + column;
            const uint32_t tile = tiles[index];
            const Surface image = index == 0 ? std::move(first) : getSurface(getIndex(tile));
            if (image.width() != width || image.height() != height)
                throw Exception(LOG_ERROR, __FUNCTION__, "SHP tiles have different dimensions");

            const auto type = getType(tile);
            if (type != 0 && type != TILE_NORMAL && type != TILE_FLIPH &&
                type != TILE_FLIPV && type != TILE_ROTATE)
                throw Exception(LOG_ERROR, __FUNCTION__, "Invalid SHP tile transform");

            const bool flipRows = type == TILE_FLIPH || type == TILE_ROTATE;
            const bool flipColumns = type == TILE_FLIPV || type == TILE_ROTATE;
            const auto *pixels = static_cast<uint8_t*>(image);
            for (int y = 0; y < height; ++y)
            {
                const auto *source = pixels + (flipRows ? height - 1 - y : y) * width;
                auto *dest = static_cast<uint8_t*>(pic) + (row * height + y) * pic.pitch() + column * width;
                if (flipColumns)
                    std::reverse_copy(source, source + width, dest);
                else
                    std::copy_n(source, width, dest);
            }
        }

    return pic;
}

Surface ShpFile::decodeDune(uint16_t fileIndex)
{
    std::vector<uint8_t>
	palOffsets,
	decodeDestination;

    _stream.seekg(_index.at(fileIndex).startOffset, std::ios::beg);
    auto flags = readU16LE();

    GNUC_ATTRIBUTE(unused) auto slices = _stream.get();
    auto width = readU16LE();
    auto height = _stream.get();

    GNUC_ATTRIBUTE(unused) auto fileSize = readU16LE();
    /* size and also checksum */
    auto imageSize = readU16LE();
    const auto imageOutSize = width * height;
    auto pixels = std::make_unique_for_overwrite<uint8_t[]>(imageOutSize);
    auto* imageOut = pixels.get();

    const auto decodeStored = [&] {
        // If the packed length equals the pixel count, this frame may
        // already be a sequence of literal pixels. Read it once into the
        // final surface buffer; zero bytes still require Format2 decoding.
        if (imageSize != 0 && imageSize == imageOutSize) {
            const auto start = _stream.tellg();
            if (!_stream.read(reinterpret_cast<char*>(imageOut), imageSize))
                throw Exception(LOG_ERROR, "ShpFile", "Incomplete SHP frame data");
            if (!std::memchr(imageOut, 0, imageSize))
                return;
            _stream.seekg(start);
        }
        decodeDestination.resize(imageSize);
        if (!_stream.read(reinterpret_cast<char*>(decodeDestination.data()), imageSize))
            throw Exception(LOG_ERROR, "ShpFile", "Incomplete SHP frame data");
        decode2(decodeDestination, imageOut);
    };

    LOG_DEBUG("File Nr.: %d (Size: %dx%d)",fileIndex,width,height);

    switch(flags) {
	case 0:
	    decodeDestination.resize(imageSize);
	    
	    if(decode80(&decodeDestination.front(), imageSize) == -1)
		LOG_WARNING("Checksum-Error in Shp-File: %d", flags);

	    decode2(decodeDestination, imageOut);
	    break;

	case 1:
	    decodeDestination.resize(imageSize);
	    palOffsets.resize(16);

	    _stream.read(reinterpret_cast<char*>(&palOffsets.front()), palOffsets.size());

	    if(decode80(&decodeDestination.front(), imageSize) == -1)
		LOG_WARNING("Checksum-Error in Shp-File: %d", flags);
	    
	    decode2(decodeDestination, imageOut);

	    apply_pal_offsets(palOffsets,imageOut, imageOutSize);
	    break;

	case 2:
            decodeStored();
	    break;

	case 3:
	    palOffsets.resize(16);
	    _stream.read(reinterpret_cast<char*>(palOffsets.data()), palOffsets.size());
            decodeStored();
            apply_pal_offsets(palOffsets, imageOut, imageOutSize);
	    break;

	default:
	    throw(Exception(LOG_ERROR, __FUNCTION__,"Type %d in SHP-Files not supported!", flags));
    }

    return Surface(Surface::AdoptPixels{}, std::move(pixels), width, height, 8, _palette);
}

void ShpFile::decodeCnC(uint16_t fileIndex, uint8_t* imageOut)
{
    if (fileIndex >= _size)
    {
        throw(Exception(LOG_ERROR, "ShpFile", "Requested frame out of range"));
    }
    
    LOG_DEBUG("Frame %d Offset %d, format %d", fileIndex, _index.at(fileIndex).startOffset, _index.at(fileIndex).imgFormat);
    
    _stream.seekg(_index.at(fileIndex).startOffset, std::ios_base::beg);
    
    uint32_t len;
    std::vector<uint8_t> source;
    
    switch (_index.at(fileIndex).imgFormat) {
        case 0x80:
            decode80(imageOut, 0);
            break;
        case 0x40:{
            uint32_t refimage = getCnCIndex(_index.at(fileIndex).refOffset);
            decodeCnC(refimage, imageOut);
            len = _index.at(fileIndex + 1).startOffset - _index.at(fileIndex).startOffset;
            source.resize(len);
            source.clear();
            _stream.read(reinterpret_cast<char*>(&source.front()), len);
            decode40(reinterpret_cast<uint8_t*>(&source.front()), imageOut);
            break;
        }
        case 0x20:
            decodeCnC(fileIndex - 1, imageOut);
            len = _index.at(fileIndex + 1).startOffset - _index.at(fileIndex).startOffset;
            source.resize(len);
            source.clear();
            _stream.read(reinterpret_cast<char*>(&source.front()), len);
            decode40(reinterpret_cast<uint8_t*>(&source.front()), imageOut);
            break;
        default:
            throw(Exception(LOG_ERROR, "ShpFile", "Image format not recognized"));
    }
    //return Surface(imageOut, _width, _height, 8, _palette);
}

uint32_t ShpFile::getCnCIndex(uint32_t offset)
{
    for(uint32_t i = 0; i < _index.size(); i++) {
        if(offset == _index.at(i).startOffset){
            return i;
        }
    }
    throw(Exception(LOG_ERROR, "ShpFile", "A required offset (%u) not indexed", offset));
}

}
