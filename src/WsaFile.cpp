#include <vector>
#include <stdexcept>
#include <iostream>
#include <iterator>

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
    uint32_t frameDataOffs = 0;
    int offsetadjust = 0;
    bool newformat = false;

    _frameCount = _stream.getU16LE();
    LOG_DEBUG("numframes = %u", _frameCount);

    _width = _stream.getU16LE();
    _height = _stream.getU16LE();
    
    //These shorts will be 0 if a new format wsa for x and y pos
    if(!_width && !_height){
        //following shorts are actual dimensions
        _width = _stream.getU16LE();
        _height = _stream.getU16LE();
        newformat = true;
    }
    
    LOG_DEBUG("WsaFile size %d x %d", _width, _height);
    
    if(newformat){
        _deltaBufferSize = _stream.getU32LE();
        
        _frameOffsTable.resize(static_cast<size_t>(_frameCount) + 2);
        for (uint32_t i = 0; i < _frameOffsTable.size(); ++i) {
            _frameOffsTable[i] = _stream.getU32LE();
            if (_frameOffsTable[i])
                _frameOffsTable[i] += 768; //offset to account for palette;
        }
        
    } else {
        
        _deltaBufferSize = _stream.getU16LE();
        
        // "Regular" WSA files shipped with the Dune 2 demo version does not have
        // 2 bytes padding here...
        if(_stream.getU16LE())
            _stream.seekg(-2, std::ios::cur);

        frameDataOffs = _stream.getU16LE();
        // "Continue" WSA files shipped with the Dune 2 demo version does not have
        // 2 bytes padding here...
        if(_stream.getU16LE())
            _stream.seekg(-2, std::ios::cur);
        
        if (frameDataOffs == 0) {
            frameDataOffs = _stream.getU32LE();
            if (_frameCount > 0)
                --_frameCount;
        }
    _frameOffsTable.resize(static_cast<size_t>(_frameCount) + 2);
    for (auto i = 1; i < _frameOffsTable.size(); ++i) {
	_frameOffsTable[i] = _stream.getU32LE() + offsetadjust;
	if (_frameOffsTable[i])
	    _frameOffsTable[i] -= frameDataOffs;
        }
    }
    
    _framesPer1024ms = _deltaBufferSize / 1024.0f;

    LOG_DEBUG("WsaFile _framesPer1024ms = %d", _framesPer1024ms);

    if(newformat){
        PalFile pal(_stream);
        _palette = pal.getPalette();
    }

    if (!_stream || !_frameCount)
        throw Exception(LOG_ERROR, __FUNCTION__, "Invalid WSA header");

    if (firstFrame && (firstFrame.width() != _width || firstFrame.height() != _height ||
                       firstFrame.bpp() != 8))
        throw Exception(LOG_ERROR, __FUNCTION__, "WSA continuation frame dimensions do not match");

    _firstFrame = std::move(firstFrame);
    _frameBuffer.str(std::string(std::istreambuf_iterator<char>(_stream), {}));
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
        std::vector<uint8_t> delta(_decodedFrame.size());
        try {
            while (_nextFrame <= frameNumber) {
                decode80(_frames, delta.data(), 0);
                decode40(delta.data(), _decodedFrame);
                ++_nextFrame;
            }
        } catch (...) {
            _nextFrame = 0;
            throw;
        }
    }
    return _decodedFrame;
}

}
