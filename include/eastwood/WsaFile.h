#ifndef EASTWOOD_WSAFILE_H
#define EASTWOOD_WSAFILE_H
#include <mutex>
#include <sstream>
#include <vector>

#include "eastwood/Decode.h"

namespace eastwood {

class WsaFile : public Decode
{
public:
	WsaFile(std::istream &stream, Palette palette = Palette(),
                Surface firstFrame = Surface());

	~WsaFile();

	Surface getSurface(uint16_t frameNumber) const;

	auto size() const noexcept { return _frameCount; };
	auto getFramesPer1024ms() const noexcept { return _framesPer1024ms; };

private:
        std::vector<uint32_t> _frameOffsTable;
        uint16_t _frameCount = 0;
        Surface _firstFrame;
        mutable Surface _decodedFrame;
        mutable std::stringbuf _frameBuffer;
        mutable IStream _frames{&_frameBuffer};
        mutable uint32_t _nextFrame = 0;
        mutable std::mutex _frameMutex;

	uint32_t _deltaBufferSize,
		 _framesPer1024ms;
};

}
#endif // EASTWOOD_WSAFILE_H
