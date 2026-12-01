#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include "eastwood/StdDef.h"

#include "eastwood/Log.h"

#include "eastwood/Exception.h"
#include "eastwood/GraphicsCompression.h"
#include "eastwood/ShpFile.h"

namespace eastwood {

namespace {

constexpr std::size_t duneFrameHeaderBytes = 10;

uint16_t littleWord(std::span<const unsigned char> bytes, std::size_t offset)
{
    return static_cast<uint16_t>(bytes[offset] | (uint16_t{bytes[offset + 1]} << 8));
}

} // namespace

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

bool ShpFile::saveDuneSHP(std::ostream& output, std::span<const Surface> frames)
{
    // The first wide offset must have a zero high word so existing
    // readers can distinguish it from a 16-bit directory.
    constexpr std::size_t maxWord = std::numeric_limits<uint16_t>::max();
    if (frames.empty() || frames.size() > maxWord / 4 - 1)
        throw Exception(LOG_ERROR, "saveDuneSHP", "Unsupported Dune II SHP frame count");
    if (!output)
        return false;

    struct EncodedFrame {
        std::array<char, duneFrameHeaderBytes> header;
        std::vector<uint8_t> pixels;
    };
    const auto appendLE = [](auto& destination, uint32_t value, unsigned count) {
        for (unsigned i = 0; i < count; ++i)
            destination.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    };

    std::vector<EncodedFrame> encoded;
    encoded.reserve(frames.size());
    std::vector<char> index;
    index.reserve(2 + 4 * (frames.size() + 1));
    appendLE(index, frames.size(), 2);
    uint64_t offset = 2 + 4 * (frames.size() + 1);
    for (const auto& frame : frames) {
        if (frame.bpp() != 8 || frame.width() <= 0 || frame.width() > maxWord ||
            frame.height() <= 0 || frame.height() > 255 || frame.pixels().empty())
            throw Exception(LOG_ERROR, "saveDuneSHP", "Unsupported Dune II SHP frame geometry");
        auto format2 = encodeFormat2(frame.pixels());
        if (format2.size() > maxWord)
            throw Exception(LOG_ERROR, "saveDuneSHP", "Dune II SHP Format2 stream is too large");
        auto format80 = encodeFormat80(format2);
        const auto innerSize = format2.size();
        const bool compressed = format80.size() < innerSize;
        auto pixels = compressed ? std::move(format80) : std::move(format2);
        const auto frameBytes = duneFrameHeaderBytes + pixels.size();
        if (frameBytes > maxWord || offset + frameBytes > std::numeric_limits<uint32_t>::max())
            throw Exception(LOG_ERROR, "saveDuneSHP", "Dune II SHP file or frame is too large");
        appendLE(index, static_cast<uint32_t>(offset - 2), 4);
        offset += frameBytes;

        EncodedFrame entry{{}, std::move(pixels)};
        const auto put = [&](std::size_t position, uint32_t value, unsigned count) {
            for (unsigned i = 0; i < count; ++i)
                entry.header[position + i] = static_cast<char>((value >> (8 * i)) & 0xff);
        };
        put(0, compressed ? 0 : 2, 2);
        put(2, frame.height(), 1); // Slices.
        put(3, frame.width(), 2);
        put(5, frame.height(), 1);
        put(6, frameBytes, 2);
        put(8, innerSize, 2);
        encoded.push_back(std::move(entry));
    }
    appendLE(index, static_cast<uint32_t>(offset - 2), 4);

    if (!output.write(index.data(), index.size()))
        return false;
    for (const auto& frame : encoded) {
        if (!output.write(frame.header.data(), frame.header.size()) ||
            !output.write(reinterpret_cast<const char*>(frame.pixels.data()), frame.pixels.size()))
            return false;
    }
    return true;
}

void ShpFile::readDuneIndex()
{
    const auto fileSize = streamSize();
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
        if (!_stream || start < headerSize || start + duneFrameHeaderBytes > static_cast<uint64_t>(fileSize))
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
        if (next == boundaries.end() || *next - frame.startOffset < duneFrameHeaderBytes)
            throw Exception(LOG_ERROR, __FUNCTION__, "Incomplete SHP frame");
        frame.endOffset = *next - 1;
    }
}

void ShpFile::readCnCIndex()
{
    constexpr std::streamsize headerBytes = 14;
    constexpr std::streamsize entryBytes = 8;
    constexpr std::streamsize trailerEntries = 2; // EOF marker and padding.
    const auto fileBytes = streamSize();
    std::array<unsigned char, headerBytes> header;
    if (!_stream.read(reinterpret_cast<char*>(header.data()), header.size()))
        throw Exception(LOG_ERROR, "ShpFile", "Incomplete C&C SHP header");

    _size = littleWord(header, 0);
    _width = littleWord(header, 6);
    _height = littleWord(header, 8);
    if (_size == 0)
        throw Exception(LOG_ERROR, "ShpFile", "There are no files in this SHP-File!");

    const auto entryCount = static_cast<std::streamsize>(_size) + trailerEntries;
    const auto dataStart = headerBytes + entryCount * entryBytes;
    if (fileBytes < dataStart)
        throw Exception(LOG_ERROR, "ShpFile", "Incomplete C&C SHP frame directory");

    _index.resize(_size);
    for (auto& entry : _index) {
        const auto packedOffset = readU32LE();
        entry.startOffset = packedOffset & 0x00ff'ffff;
        entry.imgFormat = static_cast<uint8_t>(packedOffset >> 24);
        entry.refOffset = readU16LE();
        entry.refFormat = static_cast<uint8_t>(readU16LE() >> 8);
    }
    const auto dataEnd = readU32LE() & 0x00ff'ffff;
    if (!_stream.ignore(2 * entryBytes - 4) || _stream.gcount() != 2 * entryBytes - 4)
        throw Exception(LOG_ERROR, "ShpFile", "Incomplete C&C SHP frame directory");
    if (dataEnd < dataStart || dataEnd > fileBytes)
        throw Exception(LOG_ERROR, "ShpFile", "Invalid C&C SHP end offset");
    std::vector<uint32_t> boundaries;
    boundaries.reserve(static_cast<std::size_t>(_size) + 1);
    for (const auto& frame : _index) {
        if (frame.startOffset < dataStart || frame.startOffset >= dataEnd)
            throw Exception(LOG_ERROR, "ShpFile", "Invalid C&C SHP frame offset");
        boundaries.push_back(frame.startOffset);
    }
    boundaries.push_back(dataEnd);
    // Directory order is animation order, not necessarily physical order.
    std::ranges::sort(boundaries);
    for (auto& frame : _index)
        frame.endOffset = *std::ranges::upper_bound(boundaries, frame.startOffset) - 1;
}

namespace {

void decodeDuneFormat2(std::span<const uint8_t> encoded, std::span<uint8_t> output)
{
    std::size_t read = 0;
    std::size_t written = 0;
    while (read < encoded.size()) {
        const auto pixel = encoded[read++];
        if (pixel != 0) {
            if (written == output.size())
                throw Exception(LOG_ERROR, "ShpFile", "Format2 data exceeds SHP image size");
            output[written++] = pixel;
            continue;
        }

        if (read == encoded.size())
            throw Exception(LOG_ERROR, "ShpFile", "Incomplete SHP Format2 run");
        const auto transparent = encoded[read++];
        if (transparent == 0)
            break; // End marker.
        if (transparent > output.size() - written)
            throw Exception(LOG_ERROR, "ShpFile", "Format2 run exceeds SHP image size");
        std::fill_n(output.data() + written, transparent, uint8_t{0});
        written += transparent;
    }

    // A stream may end before the last transparent pixel. Initialize the
    // rest instead of exposing uninitialized bytes from the image buffer.
    if (written < output.size())
        std::ranges::fill(output.subspan(written), uint8_t{0});
}

void remapDunePalette(const std::array<uint8_t, 16>& palette, std::span<uint8_t> pixels)
{
    for (auto& pixel : pixels) {
        if (pixel >= palette.size())
            throw Exception(LOG_ERROR, "ShpFile", "Pixel is outside the SHP palette remap");
        pixel = palette[pixel];
    }
}

} // namespace

Surface ShpFile::getSurface(uint16_t fileIndex)
{
    switch (_format) {
        case SHP_DUNE2:
            LOG_DEBUG("Decoding Dune2 format");
            return decodeDune(fileIndex);
        case SHP_CNC: {
            LOG_DEBUG("Decoding CnC format");
            Surface image(_width, _height, 8, _palette);
            decodeCnC(fileIndex, image.pixels().data());
            return image;
        }
        default:
            LOG_DEBUG("Format not currently handled");
            throw Exception(LOG_ERROR, "ShpFile", "Specified format not currently handled");
    }
}

Surface ShpFile::getSurfaceArray(uint8_t tilesX, uint8_t tilesY, ...)
{
    std::vector<uint32_t> tiles(tilesX * tilesY);
    va_list args;
    va_start(args, tilesY);
    for (auto& tile : tiles)
        tile = va_arg(args, uint32_t);
    va_end(args);

    for (const auto tile : tiles)
        if (getIndex(tile) >= _size)
            throw Exception(LOG_ERROR, __FILE__, "getSurfaceArray(): There exist only %d files in this *.shp.", _size);
    return getSurfaceArray(tilesX, tilesY, tiles.data());
}

Surface ShpFile::getSurfaceArray(uint8_t tilesX, uint8_t tilesY, const uint32_t* tiles)
{
    if (!tilesX || !tilesY || !tiles)
        throw Exception(LOG_ERROR, __FUNCTION__, "A tile grid and indices are required");

    Surface first = getSurface(getIndex(tiles[0]));
    const int width = first.width();
    const int height = first.height();
    Surface picture(width * tilesX, height * tilesY, 8, _palette);

    for (int row = 0; row < tilesY; ++row) {
        for (int column = 0; column < tilesX; ++column) {
            const int index = row * tilesX + column;
            const uint32_t tile = tiles[index];
            const Surface image = index == 0 ? std::move(first) : getSurface(getIndex(tile));
            if (image.width() != width || image.height() != height)
                throw Exception(LOG_ERROR, __FUNCTION__, "SHP tiles have different dimensions");

            const auto type = getType(tile);
            if (type != 0 && type != TILE_NORMAL && type != TILE_FLIPH &&
                type != TILE_FLIPV && type != TILE_ROTATE)
                throw Exception(LOG_ERROR, __FUNCTION__, "Invalid SHP tile transform");

            // H/V refer to the reflection axis in the public API.
            const bool flipRows = type == TILE_FLIPH || type == TILE_ROTATE;
            const bool flipColumns = type == TILE_FLIPV || type == TILE_ROTATE;
            for (int y = 0; y < height; ++y) {
                const auto source = image.row(flipRows ? height - 1 - y : y).first(width);
                auto destination = picture.row(row * height + y).subspan(column * width, width);
                if (flipColumns)
                    std::ranges::reverse_copy(source, destination.begin());
                else
                    std::ranges::copy(source, destination.begin());
            }
        }
    }
    return picture;
}

Surface ShpFile::decodeDune(uint16_t fileIndex)
{
    std::vector<uint8_t> decodeDestination;

    const auto& frame = _index.at(fileIndex);
    const auto frameBytes = static_cast<std::size_t>(frame.endOffset - frame.startOffset) + 1;
    _stream.seekg(frame.startOffset, std::ios::beg);
    std::array<unsigned char, duneFrameHeaderBytes> header;
    if (!_stream.read(reinterpret_cast<char*>(header.data()), header.size()))
        throw Exception(LOG_ERROR, "ShpFile", "Incomplete Dune II SHP frame header");

    constexpr uint16_t hasPaletteRemap = 1;
    constexpr uint16_t storedWithoutFormat80 = 2;
    const auto flags = littleWord(header, 0);
    if (flags & ~(hasPaletteRemap | storedWithoutFormat80))
        throw Exception(LOG_ERROR, __FUNCTION__, "Type %d in SHP-Files not supported!", flags);

    std::array<uint8_t, 16> palOffsets;
    const auto nonImageBytes = duneFrameHeaderBytes + ((flags & hasPaletteRemap) ? palOffsets.size() : 0);
    if (frameBytes < nonImageBytes)
        throw Exception(LOG_ERROR, "ShpFile", "Incomplete SHP palette remap");
    const auto encodedBytes = frameBytes - nonImageBytes;

    const auto width = littleWord(header, 3);
    const auto height = header[5];
    const auto imageSize = littleWord(header, 8); // Format2 stream size.
    const auto imageOutSize = static_cast<std::size_t>(width) * height;
    auto pixels = std::make_unique_for_overwrite<uint8_t[]>(imageOutSize);
    const std::span imageOut(pixels.get(), imageOutSize);

    const auto readStored = [&](std::span<uint8_t> buffer) {
        if (buffer.size() > encodedBytes ||
            !_stream.read(reinterpret_cast<char*>(buffer.data()), buffer.size()))
            throw Exception(LOG_ERROR, "ShpFile", "Incomplete SHP frame data");
    };
    const auto decodeStored = [&] {
        // A same-sized payload without zero bytes is already literal.
        // If it contains Format2 runs, keep a copy while writing the image.
        if (imageSize != 0 && imageSize == imageOut.size()) {
            readStored(imageOut);
            if (!std::memchr(imageOut.data(), 0, imageOut.size()))
                return;
            decodeDestination.assign(imageOut.begin(), imageOut.end());
        } else {
            decodeDestination.resize(imageSize);
            readStored(decodeDestination);
        }
        decodeDuneFormat2(decodeDestination, imageOut);
    };

    LOG_DEBUG("File Nr.: %d (Size: %dx%d)", fileIndex, width, height);

    if ((flags & hasPaletteRemap) &&
        !_stream.read(reinterpret_cast<char*>(palOffsets.data()), palOffsets.size()))
        throw Exception(LOG_ERROR, "ShpFile", "Incomplete SHP palette remap");

    if (flags & storedWithoutFormat80) {
        decodeStored();
    } else {
        decodeDestination.resize(imageSize);
        const auto decodedBytes = decode80Size(_stream, decodeDestination, encodedBytes);
        if (decodedBytes != imageSize)
            LOG_WARNING("Checksum-Error in Shp-File: %d", flags);
        decodeDuneFormat2(std::span(decodeDestination).first(decodedBytes), imageOut);
    }

    if (flags & hasPaletteRemap)
        remapDunePalette(palOffsets, imageOut);

    return Surface(Surface::AdoptPixels{}, std::move(pixels), width, height, 8, _palette);
}

void ShpFile::decodeCnC(uint16_t fileIndex, uint8_t* imageOut)
{
    constexpr uint8_t previousFrameDelta = 0x20;
    constexpr uint8_t referencedFrameDelta = 0x40;
    constexpr uint8_t keyframe = 0x80;
    const std::span pixels(imageOut, static_cast<std::size_t>(_width) * _height);

    // Resolve the chain before reading pixels, then apply deltas in order
    // from the keyframe back to the requested frame.
    std::vector<uint16_t> chain;
    uint32_t current = fileIndex;
    for (;;) {
        if (current >= _size)
            throw Exception(LOG_ERROR, "ShpFile", "Requested frame out of range");
        const auto& entry = _index[current];
        if (entry.imgFormat == keyframe) {
            _stream.seekg(entry.startOffset, std::ios::beg);
            const auto frameBytes = static_cast<std::size_t>(entry.endOffset - entry.startOffset) + 1;
            if (decode80Size(_stream, pixels, frameBytes) != pixels.size())
                throw Exception(LOG_ERROR, "ShpFile", "Incorrect C&C SHP keyframe size");
            break;
        }
        if (chain.size() >= _size)
            throw Exception(LOG_ERROR, "ShpFile", "Circular C&C SHP frame reference");
        chain.push_back(static_cast<uint16_t>(current));
        switch (entry.imgFormat) {
            case previousFrameDelta:
                if (current == 0)
                    throw Exception(LOG_ERROR, "ShpFile", "C&C SHP delta has no previous frame");
                --current;
                break;
            case referencedFrameDelta:
                current = getCnCIndex(entry.refOffset);
                break;
            default:
                throw Exception(LOG_ERROR, "ShpFile", "Image format not recognized");
        }
    }

    std::vector<uint8_t> delta;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        const auto& entry = _index[*it];
        delta.resize(static_cast<std::size_t>(entry.endOffset - entry.startOffset) + 1);
        _stream.seekg(entry.startOffset, std::ios::beg);
        if (!_stream.read(reinterpret_cast<char*>(delta.data()), delta.size()))
            throw Exception(LOG_ERROR, "ShpFile", "Incomplete C&C SHP delta data");
        decode40(delta, pixels);
    }
}

uint32_t ShpFile::getCnCIndex(uint32_t offset)
{
    for(uint32_t i = 0; i < _size; i++) {
        if(offset == _index.at(i).startOffset){
            return i;
        }
    }
    throw(Exception(LOG_ERROR, "ShpFile", "A required offset (%u) not indexed", offset));
}

}
