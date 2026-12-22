#include <eastwood/XmidiOpl.h>
#include <eastwood/adl/emuopl.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <future>
#include <stdexcept>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;
using Samples = std::vector<int16_t>;
constexpr unsigned rate = 16000;

void check(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

template<class F> void invalid(F f)
{
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Invalid patch metadata accepted");
}

Bytes midi(const Bytes& events)
{
    // Format 0, 60 PPQN at 120 BPM. Each 12 ticks lasts 100 ms.
    check(events.size() < 256, "Test track too long");
    Bytes score{'M','T','h','d',0,0,0,6,0,0,0,1,0,60,'M','T','r','k',
                0,0,0,static_cast<uint8_t>(events.size())};
    score.insert(score.end(), events.begin(), events.end());
    return score;
}

Bytes note(uint8_t key, uint8_t channel = 0)
{
    const auto on = static_cast<uint8_t>(0x90 | channel);
    return midi({0,on,key,127,12,on,key,0,12,0xff,0x2f,0});
}

void checkPitch()
{
    const auto patch = eastwood::OplPatch{};
    Bytes ibk{'I','B','K',0x1a};
    ibk.resize(3204);
    std::copy(patch.registers.begin(), patch.registers.end(), ibk.begin()+4);
    ibk[4+12] = 0xf4; // -12 semitones
    eastwood::OplBank bank;
    eastwood::OplBankSettings settings;
    bank.programs = eastwood::readOplIbk(ibk, settings.programs);
    const auto source = note(60);
    check(eastwood::renderMidiOpl(source, bank, settings, rate) ==
          eastwood::renderMidiOpl(note(48), rate), "Negative transpose or MIDI key release");
    check(eastwood::renderMidiOpl(source, bank, rate) ==
          eastwood::renderMidiOpl(source, rate), "Register-only bank changed");
    settings.programs[0].transpose = 12;
    check(eastwood::renderMidiOpl(source, bank, settings, rate) ==
          eastwood::renderMidiOpl(note(72), rate), "Positive transpose");
    settings.programs[0].transpose = -128;
    check(eastwood::renderMidiOpl(source, bank, settings, rate) ==
          eastwood::renderMidiOpl(note(0), rate), "Negative transpose wrapped");
    settings.programs[0].transpose = 127;
    check(eastwood::renderMidiOpl(source, bank, settings, rate) ==
          eastwood::renderMidiOpl(note(127), rate), "Positive transpose wrapped");

    ibk[4+127*16+11] = 5;
    invalid([&]{ (void)eastwood::readOplIbk(ibk, settings.programs); });
    check(settings.programs[0].transpose == 127, "IBK partially modified settings on failure");
    Bytes sbi{'S','B','I',0x1a};
    sbi.resize(36);
    sbi.insert(sbi.end(), patch.registers.begin(), patch.registers.end());
    sbi.insert(sbi.end(), {6, 0xf4, 60});
    bank.percussion[40] = eastwood::readOplSbi(sbi, settings.percussion[40]);
    check(eastwood::renderMidiOpl(note(40, 9), bank, settings, rate) ==
          eastwood::renderMidiOpl(note(48), rate), "Fixed pitch before transpose");
    sbi.back() = 128;
    invalid([&]{ (void)eastwood::readOplSbi(sbi, settings.percussion[40]); });
    sbi.pop_back();
    invalid([&]{ (void)eastwood::readOplSbi(sbi, settings.percussion[40]); });
    check(settings.percussion[40].pitch == 60, "SBI modified settings on failure");
    settings.percussion[40].voice = 11;
    invalid([&]{ (void)eastwood::renderMidiOpl(note(40, 9), bank, settings, rate); });
}

// Independent register trace. No MIDI parser, patch decoder, note-to-FNUM
// calculation or voice allocator from the renderer is used here.
Samples reference(uint8_t voice, unsigned hz)
{
    eastwood::CEmuopl chip(hz, true, false);
    chip.settype(eastwood::Copl::TYPE_OPL2);
    chip.init();
    chip.write(0xbd, 0x20);
    chip.write(1, 0x20);
    auto mod = [&](int offset) {
        chip.write(0x20 + offset, 0x21);
        chip.write(0x40 + offset, 0x10);
        chip.write(0x60 + offset, 0xf2);
        chip.write(0x80 + offset, 0x37);
    };
    auto car = [&](int offset) {
        chip.write(0x20 + offset, 0x22);
        chip.write(0x40 + offset, 0x06);
        chip.write(0x60 + offset, 0xf3);
        chip.write(0x80 + offset, 0x48);
    };
    int channel, trigger;
    switch (voice) {
    case 6: mod(16); car(19); chip.write(0xc6, 2); channel = 6; trigger = 0x30; break;
    case 7: car(20); channel = 7; trigger = 0x28; break;
    case 8: mod(18); channel = 8; trigger = 0x24; break;
    case 9: car(21); channel = 8; trigger = 0x22; break;
    case 10: mod(17); channel = 7; trigger = 0x21; break;
    default: throw std::logic_error("Unknown drum");
    }
    // Middle C, F-number 690 and block 3, no melodic key-on.
    chip.write(0xa0 + channel, 0xb2);
    chip.write(0xb0 + channel, 0x0e);
    chip.write(0xbd, trigger);
    Samples pcm(hz * 360 / 1000);
    chip.update(pcm.data(), hz / 10);
    chip.write(0xbd, 0x20);
    chip.update(pcm.data() + hz / 10, static_cast<int>(pcm.size() - hz / 10));
    return pcm;
}

void checkRhythm()
{
    eastwood::OplBank bank;
    eastwood::OplBankSettings settings;
    settings.rhythmMode = true;
    for (uint8_t voice = 6; voice <= 10; ++voice) {
        const auto key = static_cast<uint8_t>(30 + voice);
        bank.percussion[key].registers = {0x21,0x22,0x10,6,0xf2,0xf3,0x37,0x48,0,0,2};
        settings.percussion[key] = {voice, 0, 60};
        for (const auto hz : {8000u, 16000u, 44100u, 48000u, 96000u}) {
            const auto expected = reference(voice, hz);
            check(std::any_of(expected.begin(), expected.end(), [](auto x){ return x != 0; }),
                  "Silent reference drum");
            check(eastwood::renderMidiOpl(note(key, 9), bank, settings, hz) == expected,
                  "Rhythm playback differs from direct register writes");
        }
    }
    auto render = [&](const Bytes& events) {
        return eastwood::renderMidiOpl(midi(events), bank, settings, rate);
    };
    // Retrigger the snare on a different key, then release its former owner.
    bank.percussion[41] = bank.percussion[37];
    settings.percussion[41] = settings.percussion[37];
    const auto retrigger = render({0,0x99,37,127,12,0x99,41,127,12,0x89,37,0,12,0x89,41,0,0,0xff,0x2f,0});
    check(retrigger == render({0,0x99,37,127,12,0x99,41,127,24,0x89,41,0,0,0xff,0x2f,0}),
          "Old key released new drum");
    check(retrigger != render({0,0x99,37,127,36,0x89,37,0,0,0xff,0x2f,0}),
          "Missing rising edge on retrigger");

    // The two pairs share pitch registers but have independent gates.
    settings.percussion[38].pitch = 48;
    settings.percussion[40].pitch = 72;
    const Bytes mix{0,0x90,60,110,0,0x99,37,127,0,0x99,39,120,
                    12,0x99,40,100,0,0x99,38,96,12,0x89,37,0,0,0x89,39,0};
    const auto finish = [&](const Bytes& more) {
        Bytes track = mix;
        track.insert(track.end(), more.begin(), more.end());
        return render(track);
    };
    const auto together = finish({12,0xb0,123,0,12,0xb9,120,0,12,0xff,0x2f,0});
    check(together == finish({12,0x80,60,0,12,0x89,40,0,0,0x89,38,0,12,0xff,0x2f,0}),
          "Channel-local release changed other voices");
    check(together != finish({12,0xb0,123,0,0,0xb9,123,0,24,0xff,0x2f,0}),
          "Paired drums lost their independent gates");
    std::array<std::future<Samples>, 4> jobs;
    for (auto& job : jobs)
        job = std::async(std::launch::async, [&] {
            return finish({12,0xb0,123,0,12,0xb9,120,0,12,0xff,0x2f,0});
        });
    for (auto& job : jobs) check(job.get() == together, "Cross-chip percussion state");
}
} // namespace

int main() try
{
    checkPitch();
    checkRhythm();
    std::puts("OPL pitch and rhythm tests passed");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "OPL pitch and rhythm: %s\n", e.what());
    return 1;
}
