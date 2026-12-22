#include <eastwood/adl/emuopl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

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
        if (block == 1)
            opl.write(0xc0, 0x08);  // Serial routing with feedback.
        if (block == 2) {
            opl.write(0xa0, 0xb4);  // Change pitch while the key is held.
            opl.write(0xc0, 0x09);  // Additive routing, same feedback.
        }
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
    eastwood::CEmuopl opl(44100, true, false);
    programVoice(opl, 6, 16, 0xa3);
    programVoice(opl, 7, 17, 0x95);
    programVoice(opl, 8, 18, 0xc2);
    opl.write(0xc6, 0x06);  // Give the bass drum modulator feedback.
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

struct TimerEvent {
    int channel;
    double interval;
};

std::array<TimerEvent, 16> timerEvents{};
std::size_t timerEventCount = 0;

void addTimerEvent(int channel, double interval)
{
    if (timerEventCount < timerEvents.size())
        timerEvents[timerEventCount] = {channel, interval};
    ++timerEventCount;
}

void addIrqEvent(int param, int active)
{
    addTimerEvent(param, active);
}

bool timerTraceMatches()
{
    constexpr int clock = 3579545;
    const double tick = 1.0 / (clock / 72.0);
    std::unique_ptr<FM_OPL, decltype(&OPLDestroy)> chip(OPLCreate(OPL_TYPE_YM3812, clock, 44100),
                                                     OPLDestroy);
    if (!chip)
        return false;
    timerEventCount = 0;
    OPLSetTimerHandler(chip.get(), addTimerEvent, 10);
    OPLSetIRQHandler(chip.get(), addIrqEvent, 20);
    const auto write = [&](int reg, int value) {
        OPLWrite(chip.get(), 0, reg);
        OPLWrite(chip.get(), 1, value);
    };

    write(0x02, 255);
    write(0x03, 254);
    write(0x04, 0x03);
    write(0x04, 0x03); // Repeated enables must not notify again.
    if (!OPLTimerOver(chip.get(), 0) || !OPLTimerOver(chip.get(), 1))
        return false;
    write(0x04, 0x80);
    write(0x04, 0x43); // Mask timer A without stopping it.
    if (OPLTimerOver(chip.get(), 0))
        return false;
    write(0x04, 0x03); // Unmask the overflow that is still pending.
    write(0x04, 0x80);
    write(0x04, 0x00);

    const std::array expected{
        TimerEvent{11, 32 * tick}, TimerEvent{10, 4 * tick},
        TimerEvent{20, 1}, TimerEvent{10, 4 * tick}, TimerEvent{11, 32 * tick},
        TimerEvent{20, 0}, TimerEvent{10, 4 * tick}, TimerEvent{20, 1},
        TimerEvent{20, 0}, TimerEvent{11, 0}, TimerEvent{10, 0},
    };
    if (timerEventCount != expected.size())
        return false;
    for (std::size_t i = 0; i < expected.size(); ++i)
        if (timerEvents[i].channel != expected[i].channel ||
            std::abs(timerEvents[i].interval - expected[i].interval) > 1e-12)
            return false;
    return true;
}

std::vector<short> renderMix(bool bit16, bool stereo, bool dual)
{
    eastwood::CEmuopl opl(44100, bit16, stereo);
    opl.settype(dual ? eastwood::Copl::TYPE_DUAL_OPL2 : eastwood::Copl::TYPE_OPL2);
    programVoice(opl, 0, 0, 0x98);
    opl.write(0xb0, 0x31);
    if (dual) {
        opl.setchip(1);
        programVoice(opl, 0, 0, 0xa9);
        opl.write(0xb0, 0x32);
    }

    // Use different sizes to exercise scratch growth and reuse.
    constexpr int first = 128, second = 512;
    const int channels = stereo ? 2 : 1;
    std::vector<short> output((first + second) * channels);
    auto *bytes = reinterpret_cast<unsigned char*>(output.data());
    opl.update(output.data(), first);
    opl.update(bit16 ? output.data() + first * channels
                     : reinterpret_cast<short*>(bytes + first * channels), second);
    return output;
}

bool mixingMatchesSampleConversion()
{
    for (bool dual : {false, true}) {
        for (bool stereo : {false, true}) {
            const auto pcm16 = renderMix(true, stereo, dual);
            const auto pcm8 = renderMix(false, stereo, dual);
            const auto *bytes = reinterpret_cast<const unsigned char*>(pcm8.data());
            if (std::all_of(pcm16.begin(), pcm16.end(), [](short sample) { return sample == 0; }))
                return false;
            for (std::size_t i = 0; i < pcm16.size(); ++i) {
                if (bytes[i] != static_cast<unsigned char>((pcm16[i] >> 8) ^ 0x80))
                    return false;
                if (!dual && stereo && i % 2 == 1 && pcm16[i] != pcm16[i - 1])
                    return false;
            }
        }
    }
    return true;
}

bool interleavedChipsMatchSoloPlayback()
{
    eastwood::CEmuopl left(44100, true, false), right(22050, true, false);
    const auto setup = [](eastwood::CEmuopl &chip, int pitch) {
        chip.settype(eastwood::Copl::TYPE_OPL2);
        programVoice(chip, 0, 0, pitch);
        chip.write(0xb0, 0x31);
    };
    setup(left, 0x98);
    setup(right, 0xbe);

    Trace leftSamples{}, rightSamples{}, soloLeft{}, soloRight{};
    for (int block = 0; block < 6; ++block) {
        left.update(leftSamples.data() + block * blockSize, blockSize);
        right.update(rightSamples.data() + block * blockSize, blockSize);
    }
    left.init();
    right.init();
    setup(left, 0x98);
    setup(right, 0xbe);
    left.update(soloLeft.data(), soloLeft.size());
    right.update(soloRight.data(), soloRight.size());

    return audible(leftSamples) && audible(rightSamples) &&
           leftSamples != rightSamples && leftSamples == soloLeft && rightSamples == soloRight;
}

Trace waveformTrace(bool closeOtherChip)
{
    eastwood::CEmuopl active(44100, true, false);
    active.settype(eastwood::Copl::TYPE_OPL2);
    programVoice(active, 0, 0, 0x98);
    active.write(0x01, 0x20); // Enable waveform selection.
    active.write(0xb0, 0x31);

    std::unique_ptr<eastwood::CEmuopl> other;
    if (closeOtherChip)
        other = std::make_unique<eastwood::CEmuopl>(22050, true, false);

    Trace samples{};
    for (int block = 0; block < 6; ++block) {
        active.write(0xe3, block % 4);
        active.update(samples.data() + block * blockSize, blockSize);
        if (block == 2)
            other.reset(); // The active chip still needs the shared tables.
    }
    return samples;
}

bool sharedTablesSurviveChipLifecycle()
{
    const auto baseline = waveformTrace(false);
    return audible(baseline) && baseline == waveformTrace(true) &&
           baseline == waveformTrace(false);
}

Trace modulationTrace(bool applyModulation)
{
    eastwood::CEmuopl chip(44100, true, false);
    chip.settype(eastwood::Copl::TYPE_OPL2);
    programVoice(chip, 0, 0, 0xa9);
    const int flags = applyModulation ? 0xc1 : 0x01;
    chip.write(0x20, flags);
    chip.write(0x23, flags);
    chip.write(0xbd, 0xc0); // Upper AM and vibrato depth, no percussion.
    chip.write(0xb0, 0x31);
    Trace samples{};
    chip.update(samples.data(), samples.size());
    return samples;
}

Trace compatibilityWaveformTrace(bool selectThenDisable)
{
    eastwood::CEmuopl chip(44100, true, false);
    chip.settype(eastwood::Copl::TYPE_OPL2);
    programVoice(chip, 0, 0, 0x98);
    if (selectThenDisable) {
        chip.write(0x01, 0x20);
        chip.write(0xe0, 0x01);
        chip.write(0xe3, 0x02);
        chip.write(0x01, 0x00); // Reset both operators to sine.
        chip.write(0xe0, 0x03); // Ignore waveform writes while disabled.
        chip.write(0xe3, 0x03);
    }
    chip.write(0xb0, 0x31);
    Trace samples{};
    chip.update(samples.data(), samples.size());
    return samples;
}

} // namespace

int main()
{
    const auto modulated = modulationTrace(true);
    if (!audible(modulated) || modulated == modulationTrace(false)) {
        std::cerr << "OPL amplitude modulation and vibrato did not affect the output\n";
        return 1;
    }
    if (compatibilityWaveformTrace(true) != compatibilityWaveformTrace(false)) {
        std::cerr << "OPL compatibility mode did not restore the default waveform\n";
        return 1;
    }
    if (!sharedTablesSurviveChipLifecycle()) {
        std::cerr << "OPL waveform output changed across chip creation and destruction\n";
        return 1;
    }
    if (!interleavedChipsMatchSoloPlayback()) {
        std::cerr << "OPL interleaved playback changed a chip's output\n";
        return 1;
    }
    if (!mixingMatchesSampleConversion()) {
        std::cerr << "OPL 8-bit output does not match 16-bit conversion\n";
        return 1;
    }
    if (!timerTraceMatches()) {
        std::cerr << "Unexpected OPL timer or IRQ callback sequence\n";
        return 1;
    }
    const auto melody = melodicTrace(false);
    // Rendering must not consume random numbers owned by the application.
    std::srand(42);
    const auto expected = std::rand();
    std::srand(42);
    const auto percussion = rhythmTrace(false);
    if (std::rand() != expected) {
        std::cerr << "OPL percussion consumed the application RNG\n";
        return 1;
    }
    if (!audible(melody) || !audible(percussion) ||
        melody != melodicTrace(true) || percussion != rhythmTrace(true)) {
        std::cerr << "OPL notes or percussion changed when key registers were rewritten\n";
        return 1;
    }
}
