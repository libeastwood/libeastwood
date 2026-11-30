#include <eastwood/adl/emuopl.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>

namespace {

constexpr int blockSize = 512;
using Trace = std::array<short, 6 * blockSize>;

void programVoice(eastwood::CEmuopl &opl, int channel, int slot, int frequency)
{
    for (int operatorOffset : {slot, slot + 3}) {
        opl.write(0x20 + operatorOffset, 0x01);
        opl.write(0x40 + operatorOffset, operatorOffset == slot ? 0x20 : 0x00);
        opl.write(0x60 + operatorOffset, 0xf2);
        opl.write(0x80 + operatorOffset, 0x77);
    }
    opl.write(0xa0 + channel, frequency);
    opl.write(0xb0 + channel, 0x11);
}

Trace melodicTrace(bool repeatKeyWrites)
{
    eastwood::CEmuopl opl(44100, true, false);
    programVoice(opl, 0, 0, 0x98);
    Trace samples{};
    for (int block = 0; block < 6; ++block) {
        if (block == 0 || block == 5)
            opl.write(0xb0, 0x31);
        if (block == 2)
            opl.write(0xa0, 0xb4);  // Change pitch while the key is held.
        if (block == 4)
            opl.write(0xb0, 0x11);  // Release before retriggering.
        if (repeatKeyWrites)
            opl.write(0xb0, block == 4 ? 0x11 : 0x31);
        opl.update(samples.data() + block * blockSize, blockSize);
    }
    return samples;
}

Trace rhythmTrace(bool repeatKeyWrites)
{
    // The legacy percussion synth draws noise from the process RNG.
    std::srand(1);
    eastwood::CEmuopl opl(44100, true, false);
    programVoice(opl, 6, 16, 0xa3);
    programVoice(opl, 7, 17, 0x95);
    programVoice(opl, 8, 18, 0xc2);
    // Trigger bass, snare, tom, cymbal and hi-hat; finish with all keys off.
    constexpr std::array masks{0x10, 0x08, 0x04, 0x02, 0x01, 0x00};
    Trace samples{};
    for (int block = 0; block < 6; ++block) {
        const auto value = 0x20 | masks[block];
        opl.write(0xbd, value);
        if (repeatKeyWrites)
            opl.write(0xbd, value);
        opl.update(samples.data() + block * blockSize, blockSize);
    }
    return samples;
}

bool audible(const Trace &trace)
{
    return std::any_of(trace.begin(), trace.end(), [](short sample) { return sample != 0; });
}

} // namespace

int main()
{
    const auto melody = melodicTrace(false);
    const auto percussion = rhythmTrace(false);
    if (!audible(melody) || !audible(percussion) ||
        melody != melodicTrace(true) || percussion != rhythmTrace(true)) {
        std::cerr << "OPL notes or percussion changed when key registers were rewritten\n";
        return 1;
    }
}
