#include <eastwood/AdlFile.h>
#include <eastwood/adl/emuopl.h>

#include <algorithm>
#include <array>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr unsigned sampleRate = 48000;
constexpr unsigned ticks = 80;
constexpr unsigned refreshRate = 72;

std::string makeTrack(unsigned char note = 0x40, bool extraEntry = false)
{
    // V2 has 500 bytes of subsong entries, followed by the sound data.
    // Subsong 0 uses program 0. All remaining subsongs are unused.
    std::string trackEntries(500, static_cast<char>(0xff));
    trackEntries[0] = trackEntries[1] = 0;
    if (extraEntry)
        trackEntries[4] = trackEntries[5] = 0;

    std::string sound(1002, '\0');
    const auto putOffset = [&](std::size_t tableIndex, unsigned offset) {
        sound[tableIndex] = static_cast<char>(offset & 0xff);
        sound[tableIndex + 1] = static_cast<char>(offset >> 8);
    };
    const std::array<unsigned char, 10> program{
        0, 100,       // Channel 0 and program priority.
        0xab, 0,      // Set extra level 3 (also patched by the player).
        0x90, 0,      // Select instrument 0.
        note, 24,     // Start a note for 24 ticks.
        0x88, 0,      // Stop channel; include the fetched parameter byte.
    };
    putOffset(0, sound.size());
    sound.append(reinterpret_cast<const char*>(program.data()), program.size());
    putOffset(1000, sound.size()); // V2 instrument table starts at 1000.
    const std::array<unsigned char, 11> instrument{
        0x01, 0x01, 0x06, 0, 0, 0x20, 0, 0xf2, 0xf2, 0x77, 0x77,
    };
    sound.append(reinterpret_cast<const char*>(instrument.data()), instrument.size());
    return trackEntries + sound;
}

struct Playback {
    std::vector<short> pcm;
    bool ended;
};

bool load(eastwood::CadlPlayer &player, const std::string &input)
{
    std::istringstream stream(input, std::ios::binary);
    return player.load(stream);
}

Playback render(eastwood::CadlPlayer &player, eastwood::CEmuopl &opl, bool splitBlocks)
{
    player.rewind(0);

    Playback result{std::vector<short>(2 * (ticks * sampleRate / refreshRate)), false};
    for (unsigned tick = 0; tick < ticks; ++tick) {
        // Accumulate partial frames just as a fixed-rate game callback must.
        const auto start = tick * sampleRate / refreshRate;
        const auto end = (tick + 1) * sampleRate / refreshRate;
        short *destination = result.pcm.data() + 2 * start;
        const auto frames = end - start;
        if (splitBlocks) {
            opl.update(destination, frames / 3);
            opl.update(destination + 2 * (frames / 3), frames - frames / 3);
        } else {
            opl.update(destination, frames);
        }
        if (!player.update())
            result.ended = true;
    }
    return result;
}

Playback render(const std::string &input, bool splitBlocks)
{
    eastwood::CEmuopl opl(sampleRate, true, true);
    eastwood::CadlPlayer player(&opl, true);
    if (!load(player, input) || player.getrefresh() != refreshRate)
        return {};
    return render(player, opl, splitBlocks);
}

bool reloadMatchesFreshPlayback(const Playback &fresh)
{
    eastwood::CEmuopl opl(sampleRate, true, true);
    eastwood::CadlPlayer player(&opl, true);
    const auto otherTrack = makeTrack(0x47, true);
    if (!load(player, otherTrack) || player.getsubsongs() != 6)
        return false;
    player.rewind(0);
    if (!player.update() || load(player, "") || player.getsubsongs() != 6 ||
        !player.update())
        return false;

    if (!load(player, makeTrack()) || player.getsubsongs() != 2 || player.update())
        return false;
    const auto reloaded = render(player, opl, false);
    return fresh.ended && reloaded.ended && fresh.pcm == reloaded.pcm;
}

} // namespace

int main()
{
    const auto track = makeTrack();
    const auto full = render(track, false);
    const auto split = render(track, true);
    if (!full.ended || !split.ended || full.pcm != split.pcm || full.pcm.empty() ||
        std::none_of(full.pcm.begin(), full.pcm.end(), [](short sample) { return sample != 0; })) {
        std::cerr << "ADL playback was silent, did not end, or changed across block sizes\n";
        return 1;
    }
    if (!reloadMatchesFreshPlayback(full)) {
        std::cerr << "ADL reload retained old state or failed to preserve ongoing playback on read failure\n";
        return 1;
    }
}
