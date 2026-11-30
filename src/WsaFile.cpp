#include <algorithm>
#include <vector>
#include <stdexcept>
#include <iostream>
#include <array>

#include "eastwood/StdDef.h"

#include "eastwood/WsaFile.h"
#include "eastwood/PalFile.h"

#include "eastwood/Exception.h"
#include "eastwood/Log.h"

namespace eastwood {

WsaFile::WsaFile(std::istream &stream, Palette palette,
	Surface firstFrame) :
    Decode(stream, 0, 0, palette), _deltaBufferSize(0), _framesPer1024ms(0)
{
    _frameCount = readU16LE();
    LOG_DEBUG("numframes = %u", _frameCount);

    _width = readU16LE();
    _height = readU16LE();

    // With the embedded-palette header, the first two words are X/Y,
    // both zero in the supported variant; dimensions follow them.
    const bool embeddedPalette = _width == 0 && _height == 0;
    if (embeddedPalette) {
        _width = readU16LE();
        _height = readU16LE();
    }
    LOG_DEBUG("WsaFile size %d x %d", _width, _height);

    if (embeddedPalette) {
        _deltaBufferSize = readU32LE();
        _frameOffsTable.resize(static_cast<std::size_t>(_frameCount) + 2);
        for (auto &offset : _frameOffsTable) {
            offset = readU32LE();
            if (offset)
                offset += 768; // Embedded palette precedes the frame bytes.
        }
        PalFile paletteFile(_stream);
        _palette = paletteFile.getPalette();
    } else {
        const auto skipOptionalPadding = [&] {
            // In the Dune II demo, these words belong to the next field.
            if (readU16LE() != 0)
                _stream.seekg(-2, std::ios::cur);
        };

        _deltaBufferSize = readU16LE();
        skipOptionalPadding();
        uint32_t frameDataOffset = readU16LE();
        skipOptionalPadding();
        if (frameDataOffset == 0) {
            // A continuation header has a leading zero offset.
            frameDataOffset = readU32LE();
            if (_frameCount > 0)
                --_frameCount;
        }

        _frameOffsTable.resize(static_cast<std::size_t>(_frameCount) + 2);
        for (auto offset = _frameOffsTable.begin() + 1; offset != _frameOffsTable.end(); ++offset) {
            *offset = readU32LE();
            if (*offset)
                *offset -= frameDataOffset;
        }
    }

    _framesPer1024ms = _deltaBufferSize / 1024.0f;
    LOG_DEBUG("WsaFile _framesPer1024ms = %u", _framesPer1024ms);

    if (!_stream || !_frameCount)
        throw Exception(LOG_ERROR, __FUNCTION__, "Invalid WSA header");

    if (firstFrame && (firstFrame.width() != _width || firstFrame.height() != _height ||
                       firstFrame.bpp() != 8))
        throw Exception(LOG_ERROR, __FUNCTION__, "WSA continuation frame dimensions do not match");

    _firstFrame = std::move(firstFrame);
    // Keep a private copy for deferred decoding. Use the stream buffer
    // directly, as before, so copying to EOF does not set input stream flags.
    auto* input = _stream.rdbuf();
    std::array<char, 16 * 1024> block;
    for (;;) {
        auto count = input->sgetn(block.data(), block.size());
        if (count == 0) {
            // A custom buffer may decline a block read but still have a byte.
            const auto value = input->sbumpc();
            if (std::char_traits<char>::eq_int_type(value, std::char_traits<char>::eof()))
                break;
            block[0] = std::char_traits<char>::to_char_type(value);
            count = 1;
        }
        if (_frameBuffer.sputn(block.data(), count) != count)
            throw Exception(LOG_ERROR, __FUNCTION__, "Unable to buffer WSA frame data");
    }
}

WsaFile::~WsaFile() = default;

Surface WsaFile::getSurface(uint16_t frameNumber) const
{
    if (frameNumber >= _frameCount)
        throw std::out_of_range("WSA frame index out of range");

    const std::lock_guard lock(_frameMutex);
    if (_nextFrame > static_cast<uint32_t>(frameNumber) + 1 || !_frames)
        _nextFrame = 0;
    if (_nextFrame == 0) {
        _frames.clear();
        _frames.seekg(0);
        _decodedFrame = _firstFrame ? _firstFrame : Surface(_width, _height, 8, _palette);
    }

    if (_nextFrame <= frameNumber) {
        // WSA stores deltas. Decode the necessary prefix and retain one frame
        // for subsequent forward requests, rewinding for older frames.
        const auto decodeFrames = [&](std::span<uint8_t> delta) {
            while (_nextFrame <= frameNumber) {
                const auto unpacked = decode80Size(_frames, delta);
                decode40(delta.first(unpacked), _decodedFrame.pixels());
                ++_nextFrame;
            }
        };

        const auto size = _decodedFrame.pixels().size();
        try {
            constexpr std::size_t smallCapacity = 1024;
            if (size <= smallCapacity) {
                std::array<uint8_t, smallCapacity> small;
                std::fill_n(small.data(), size, uint8_t{0});
                decodeFrames(std::span(small).first(size));
            } else {
                std::vector<uint8_t> delta(size);
                decodeFrames(delta);
            }
        } catch (...) {
            _nextFrame = 0;
            throw;
        }
    }
    return _decodedFrame;
}

}
