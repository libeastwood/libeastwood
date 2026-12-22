// Feed an SDL3 output stream on the producer thread, outside the audio callback.
#include <eastwood/Exception.h>
#include <eastwood/XmidiOpl.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <array>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {

constexpr int rate = 44100;

void require(bool success)
{
    if (!success) throw std::runtime_error(SDL_GetError());
}

int queued(SDL_AudioStream* stream)
{
    const auto bytes = SDL_GetAudioStreamQueued(stream);
    require(bytes >= 0);
    return bytes;
}

void waitForQueue(SDL_AudioStream* stream, int limit)
{
    const auto start = SDL_GetTicks();
    while (queued(stream) > limit) {
        if (SDL_GetTicks() - start > 3000)
            throw std::runtime_error("Audio device stalled");
        SDL_Delay(2);
    }
}

std::array<eastwood::OplPatch, 128> loadBank(
    const char* path, std::array<eastwood::OplPatchSettings, 128>* settings)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open IBK bank");
    // Read one extra byte so the parser can reject oversized banks.
    std::array<uint8_t, 3205> data;
    input.read(reinterpret_cast<char*>(data.data()), data.size());
    if (input.bad()) throw std::runtime_error("Cannot read IBK bank");
    const std::span<const uint8_t> bytes(data.data(), static_cast<std::size_t>(input.gcount()));
    return settings ? eastwood::readOplIbk(bytes, *settings) : eastwood::readOplIbk(bytes);
}

void play(std::istream& source, const eastwood::OplBank& bank,
          const eastwood::OplBankSettings& settings)
{
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 1, rate};
    std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)> stream(
        SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr),
        SDL_DestroyAudioStream);
    require(stream != nullptr);
    auto* audio = stream.get();
    SDL_AudioSpec device{};
    int period = 0;
    require(SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(audio), &device, &period));

    // Prefill 50 ms, then keep at most 100 ms plus one block on the queue.
    constexpr int prefill = rate / 20 * sizeof(int16_t);
    bool playing = false;
    std::size_t frames = 0;
    const auto push = [&](std::span<const int16_t> block) {
        if (playing) waitForQueue(audio, 2 * prefill);
        require(SDL_PutAudioStreamData(audio, block.data(), static_cast<int>(block.size_bytes())));
        frames += block.size();
        if (!playing && queued(audio) >= prefill) {
            require(SDL_ResumeAudioStreamDevice(audio));
            playing = true;
        }
        return true;
    };
    if (!eastwood::streamXmidiOpl(source, bank, settings, push, 0, rate)) return;
    require(SDL_FlushAudioStream(audio));
    if (!playing) require(SDL_ResumeAudioStreamDevice(audio));
    waitForQueue(audio, 0);
    // The final block may still be in the device buffer after leaving SDL's queue.
    SDL_Delay(static_cast<Uint32>((2000LL * period + device.freq - 1) / device.freq));
    std::cout << "Played " << frames << " frames\n";
}

} // namespace

int main(int argc, char** argv)
{
    auto usage = [] {
        std::cerr << "Usage: eastwood-example-play track.xmi [programs.ibk] "
                     "[--drum-ibk drums.ibk] [--opl-metadata] [--opl-rhythm]\n";
        return 2;
    };
    if (argc < 2) return usage();
    const char *programs = nullptr, *drums = nullptr;
    bool metadata = false;
    eastwood::OplBankSettings settings;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--opl-metadata") metadata = true;
        else if (arg == "--opl-rhythm") {
            metadata = true;
            settings.rhythmMode = true;
        } else if (arg == "--drum-ibk" && i + 1 < argc && !drums) drums = argv[++i];
        else if (!arg.starts_with("--") && !programs) programs = argv[i];
        else return usage();
    }
    try {
        std::ifstream input(argv[1], std::ios::binary);
        if (!input) throw std::runtime_error("Cannot open XMI input");
        eastwood::OplBank bank;
        if (programs) bank.programs = loadBank(programs, metadata ? &settings.programs : nullptr);
        if (drums) bank.percussion = loadBank(drums, metadata ? &settings.percussion : nullptr);
        require(SDL_Init(SDL_INIT_AUDIO));
        play(input, bank, settings);
        SDL_Quit();
        return 0;
    } catch (const eastwood::Exception& e) {
        std::cerr << e.getMessage() << '\n';
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
    }
    SDL_Quit();
    return 1;
}
