#ifndef EASTWOOD_SOUND_H
#define EASTWOOD_SOUND_H

#include <ostream>
#include <span>

#include "eastwood/Buffer.h"

namespace eastwood {

enum AudioFormat { 
    FMT_U8	= 0x0008,
    FMT_S8	= 0x8008,
    FMT_U16LE	= 0x0010,
    FMT_S16LE	= 0x8010,
    FMT_U16BE	= 0x1010,
    FMT_S16BE	= 0x9010,
    FMT_INVALID	= (1<<16)-1
};

enum Interpolator
{
    I_SINC_BEST_QUALITY		= 0,
    I_SINC_MEDIUM_QUALITY	= 1,
    I_SINC_FASTEST		= 2,
    I_ZERO_ORDER_HOLD		= 3,
    I_LINEAR			= 4,
    I_INVALID			= -1
};

class Sound
{
    public:
	Sound() : _size(0), _buffer(), _channels(0), _frequency(0), _format(FMT_INVALID) {};
	Sound(uint32_t size, uint8_t *buffer, uint8_t channels, uint32_t frequency, AudioFormat format);
    Sound(const Sound &sound);
	virtual ~Sound();

	virtual operator uint8_t*() const {
	    return _buffer ? static_cast<uint8_t *>(*_buffer) : nullptr;
	}
	virtual operator void*() const {
	    return _buffer ? static_cast<uint8_t *>(*_buffer) : nullptr;
	}
    virtual operator bool() const {
        return _size != 0;
    }

	uint32_t size() const noexcept { return _size; }
	uint8_t channels() const noexcept { return _channels; }
	uint32_t frequency() const noexcept { return _frequency; }
	AudioFormat format() const noexcept { return _format; }

        // Borrow packed, interleaved PCM bytes in the original format().
        // The view must not outlive the Sound or be kept across assignment.
        [[nodiscard]] std::span<const uint8_t> samples() const & noexcept;
        std::span<const uint8_t> samples() const && = delete;

	Sound getResampled(uint8_t channels, uint32_t frequency, AudioFormat format, Interpolator interpolator = I_LINEAR);
        // Byte count of the WAV header, samples, and alignment padding.
        [[nodiscard]] uint64_t wavSize() const noexcept;
        void saveWAV(std::ostream &output);

    protected:
   	uint32_t _size;
   	BytesPtr _buffer;
	uint8_t _channels;
	uint32_t _frequency;
	AudioFormat _format;
};

}
#endif // EASTWOOD_SOUND_H

