#include <SDL.h>

#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>

#include "eastwood/SDL/Mixer/Sound.h"
#include "eastwood/Exception.h"

namespace {

using Sound = eastwood::SDL::Mixer::Sound;

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void checkPlayback()
{
    constexpr int rate = 22050;
    constexpr uint32_t size = 1024;
    auto *samples = new uint8_t[size];
    std::fill_n(samples, size, 0x80);

    Sound sound(size, samples, rate, 1, eastwood::FMT_U8);
    require(sound.frequency() == rate && sound.channels() == 1, "frequency or channels changed");

    auto *chunk = static_cast<Mix_Chunk *>(sound);
    require(chunk->abuf == samples && chunk->alen == size && !chunk->allocated,
        "mixer and wrapper must agree on the buffer and its owner");

    auto native = std::unique_ptr<Mix_Chunk, decltype(&Mix_FreeChunk)>(
        Mix_QuickLoad_RAW(samples, size), Mix_FreeChunk);
    require(native != nullptr, Mix_GetError());
    Mix_VolumeChunk(native.get(), 40);
    Sound imported(native.get());
    Sound assigned;
    assigned = native.get();
    native.reset();
    require(imported.frequency() == rate && imported.channels() == 1
        && imported.format() == eastwood::FMT_U8, "mixer PCM metadata changed");
    require(static_cast<Mix_Chunk *>(imported)->volume == 40, "chunk volume not copied");
    require(static_cast<uint8_t *>(assigned)[0] == 0x80, "assignment retained borrowed bytes");
    samples[0] = 0x37;
    require(static_cast<uint8_t *>(imported)[0] == 0x80, "import retained the borrowed buffer");
    {
        Sound copy(imported);
        static_cast<uint8_t *>(imported)[1] = 0x42;
        require(static_cast<uint8_t *>(copy)[1] == 0x80, "copy retained the source buffer");
        copy = static_cast<Mix_Chunk *>(copy);
        require(static_cast<uint8_t *>(copy)[1] == 0x80, "assignment from own chunk lost samples");
        const int channel = Mix_PlayChannel(0, static_cast<Mix_Chunk *>(copy), -1);
        require(channel == 0 && Mix_Playing(channel), "dummy audio didn't start playback");
        SDL_Delay(10); // Allow the dummy mixer to consume samples.
    }
    require(!Mix_Playing(0), "destroyed chunk still plays on the mixer channel");
    auto *slowSamples = new uint8_t[size];
    std::fill_n(slowSamples, size, 0x90);
    Sound slow(size, slowSamples, rate / 2, 1, eastwood::FMT_U8);
    Mix_VolumeChunk(static_cast<Mix_Chunk *>(slow), 50);
    const auto converted = slow.getResampled(eastwood::I_SINC_FASTEST);
    require(converted.frequency() == rate && converted.size() == 2 * size,
        "audio wasn't resampled to the dummy device's rate");
    require(static_cast<Mix_Chunk *>(converted)->volume == 50, "resampling changed the chunk volume");
    const auto convertedChannel = Mix_PlayChannel(0, static_cast<Mix_Chunk *>(converted), 0);
    require(convertedChannel == 0, "resampled audio did not queue on the dummy mixer");

}

}

int main(int, char **)
{
    if (SDL_Init(SDL_INIT_AUDIO) < 0) {
        std::cerr << SDL_GetError() << '\n';
        return 1;
    }
    if (Mix_OpenAudio(22050, AUDIO_U8, 1, 256) < 0) {
        std::cerr << Mix_GetError() << '\n';
        SDL_Quit();
        return 1;
    }
    int status = 0;
    try {
        checkPlayback();
    } catch (const eastwood::Exception &e) {
        std::cerr << e.getMessage() << '\n';
        status = 1;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        status = 1;
    }
    Mix_CloseAudio();
    SDL_Quit();
    return status;
}
