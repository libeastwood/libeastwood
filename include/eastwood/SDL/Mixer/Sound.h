#ifndef EASTWOOD_SDL_MIXER_SOUND_H
#define EASTWOOD_SDL_MIXER_SOUND_H

#include <SDL_mixer.h>

#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>

#include "eastwood/Sound.h"

namespace eastwood { namespace SDL { namespace Mixer {

inline std::shared_ptr<Mix_Chunk> createChunk(bool allocated, uint8_t *buffer, uint32_t length,
        uint8_t volume = MIX_MAX_VOLUME)
{
    auto *chunk = static_cast<Mix_Chunk *>(SDL_malloc(sizeof(Mix_Chunk)));
    if (!chunk)
        throw std::bad_alloc();
    *chunk = {allocated, buffer, length, volume};
    return std::shared_ptr<Mix_Chunk>(chunk, Mix_FreeChunk);
}

class Sound : public eastwood::Sound
{
    public:
        Sound() :
            eastwood::Sound(0, nullptr, 0, 0, FMT_INVALID),
            _chunk(createChunk(false, nullptr, 0)) {}

        // Like eastwood::Sound, this constructor takes ownership of a new[] buffer.
        Sound(uint32_t size, uint8_t *buffer, uint32_t frequency, uint8_t channels, AudioFormat format) :
            eastwood::Sound(size, checkedBuffer(size, buffer), channels, frequency, format),
            _chunk(createChunk(false, buffer, size)) {}

        Sound(const eastwood::Sound &sound) :
            eastwood::Sound(sound),
            _chunk(createChunk(false, static_cast<uint8_t *>(*this), _size)) {}

        Sound(const Sound &sound) :
            eastwood::Sound(static_cast<const eastwood::Sound &>(sound)),
            _chunk(createChunk(false, static_cast<uint8_t *>(*this), _size, sound._chunk->volume)) {}

        // Import a copy of a chunk in the current mixer's PCM format.
        // The caller remains responsible for the original Mix_Chunk.
        Sound(const Mix_Chunk *sound) : Sound(copyChunk(sound, deviceSpec())) {
            _chunk->volume = sound->volume;
        }

        virtual operator Mix_Chunk *() const noexcept {
            return _chunk.get();
        }

        Sound &operator=(const eastwood::Sound &sound) {
            Sound replacement(sound);
            swap(replacement);
            return *this;
        }

        Sound &operator=(const Sound &sound) {
            if (this != &sound) {
                Sound replacement(sound);
                swap(replacement);
            }
            return *this;
        }

        Sound &operator=(const Mix_Chunk *sound) {
            Sound replacement(sound);
            swap(replacement);
            return *this;
        }

        Sound getResampled(Interpolator interpolator = I_LINEAR) {
            const auto spec = deviceSpec();
            Sound converted(eastwood::Sound::getResampled(spec.channels, spec.frequency, spec.format, interpolator));
            converted._chunk->volume = _chunk->volume;
            return converted;
        }

    private:
        struct DeviceSpec {
            uint32_t frequency;
            uint8_t channels;
            AudioFormat format;
        };

        // SDL_mixer may use this chunk until Mix_FreeChunk stops playing it.
        // Destroy the chunk before destroying the base class's sample buffer.
        std::shared_ptr<Mix_Chunk> _chunk;

        static uint8_t *checkedBuffer(uint32_t size, uint8_t *buffer) {
            if (size && !buffer)
                throw std::invalid_argument("missing audio samples");
            return buffer;
        }

        static DeviceSpec deviceSpec() {
            int frequency = 0, channels = 0;
            Uint16 format = 0;
            if (!Mix_QuerySpec(&frequency, &format, &channels))
                throw std::runtime_error("SDL_mixer audio device is not open");
            if (frequency <= 0 || channels <= 0 || channels > (std::numeric_limits<uint8_t>::max)())
                throw std::runtime_error("unsupported SDL_mixer frequency or channel count");
            switch (format) {
            case AUDIO_U8: case AUDIO_S8:
            case AUDIO_U16LSB: case AUDIO_S16LSB:
            case AUDIO_U16MSB: case AUDIO_S16MSB:
                return {static_cast<uint32_t>(frequency), static_cast<uint8_t>(channels),
                    static_cast<AudioFormat>(format)};
            default:
                throw std::runtime_error("unsupported SDL_mixer PCM format");
            }
        }

        static eastwood::Sound copyChunk(const Mix_Chunk *chunk, DeviceSpec spec) {
            if (!chunk || (chunk->alen && !chunk->abuf))
                throw std::invalid_argument("missing SDL_mixer chunk or sample buffer");
            auto buffer = std::make_unique<uint8_t[]>(chunk->alen);
            if (chunk->alen)
                std::memcpy(buffer.get(), chunk->abuf, chunk->alen);
            // Release after the base object has taken ownership.
            eastwood::Sound sound(chunk->alen, buffer.get(), spec.channels, spec.frequency, spec.format);
            buffer.release();
            return sound;
        }

        void swap(Sound &other) noexcept {
            using std::swap;
            swap(_size, other._size);
            swap(_buffer, other._buffer);
            swap(_channels, other._channels);
            swap(_frequency, other._frequency);
            swap(_format, other._format);
            swap(_chunk, other._chunk);
        }
};

}}}
#endif // EASTWOOD_SDL_MIXER_SOUND_H
