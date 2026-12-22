#include "eastwood/XmidiOpl.h"
#include "eastwood/XmiFile.h"
#include "eastwood/adl/emuopl.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace eastwood {
namespace {

class Bytes {
public:
    explicit Bytes(std::span<const uint8_t> bytes) : bytes_(bytes) {}
    std::size_t remaining() const noexcept { return bytes_.size() - at_; }
    uint8_t next()
    {
        if (!remaining()) throw std::invalid_argument("Truncated MIDI stream");
        return bytes_[at_++];
    }
    uint16_t be16() { const auto a = next(); return (uint16_t(a)<<8) | next(); }
    uint32_t be32()
    {
        const auto high = be16();
        return (uint32_t(high) << 16) | be16();
    }
    uint32_t vlq()
    {
        uint32_t n=0;
        for (unsigned i=0;i<4;++i) {
            const auto c=next();
            n=(n<<7)|(c&0x7fu);
            if (!(c&0x80)) return n;
        }
        throw std::invalid_argument("Oversized MIDI delta time");
    }
    void skip(std::size_t n)
    {
        if (n>remaining()) throw std::invalid_argument("Truncated MIDI event");
        at_+=n;
    }
    std::span<const uint8_t> sub(std::size_t n)
    {
        if (n>remaining()) throw std::invalid_argument("Truncated MIDI track");
        auto value=bytes_.subspan(at_,n);
        at_+=n;
        return value;
    }
    void tag(std::string_view word)
    {
        for(char c:word)
            if (next()!=static_cast<uint8_t>(c))
                throw std::invalid_argument("Unexpected MIDI chunk");
    }
private:
    std::span<const uint8_t> bytes_;
    std::size_t at_{0};
};

struct Voice {
    bool active{false};
    uint8_t note{0};
    uint8_t channel{0};
    uint8_t reg{0};
    uint64_t age{0};
};

constexpr OplBank defaultBank{};
constexpr OplBankSettings defaultSettings{};

struct Drum {
    uint8_t mask;
    uint8_t channel;
    uint8_t op; // 0 modulator, 1 carrier. Bass drum uses both.
};

// IBK voices 6..10, in order of descending bits in register BD.
constexpr std::array<Drum, 5> drums{{
    {0x10, 6, 0}, {0x08, 7, 1}, {0x04, 8, 0}, {0x02, 8, 1}, {0x01, 7, 0}
}};

class Opl {
public:
    Opl(uint32_t rate, const OplBank& bank, const OplBankSettings& settings)
        : synth_(static_cast<int>(rate), true, false), bank_(bank), settings_(settings),
          melodicVoices_(settings.rhythmMode ? 6 : 9)
    {
        if (&settings != &defaultSettings) {
            for (const auto& entry : settings.programs) entry.validate();
            for (const auto& entry : settings.percussion) entry.validate();
        }
        synth_.settype(Copl::TYPE_OPL2);
        synth_.init();
        synth_.write(0xbd, settings.rhythmMode ? 0x20 : 0);
        synth_.write(0x01, 0x20); // Enable waveform selection.
    }

    void programChange(uint8_t channel, uint8_t program)
    {
        programs_[channel] = program;
    }

    void noteOff(uint8_t channel, uint8_t note)
    {
        if (channel == 9 && activeDrums_) {
            for (std::size_t i = 0; i < drums.size(); ++i)
                if (drumNotes_[i] == note) releaseDrum(drums[i]);
        }
        for (unsigned v=0;v<melodicVoices_;++v) {
            auto& voice=voices_[v];
            if (voice.active && voice.note==note && voice.channel==channel) {
                synth_.write(0xb0+v,voice.reg);
                voice.active=false;
            }
        }
    }

    void allOff(int channel=-1)
    {
        if ((channel == -1 || channel == 9) && activeDrums_) {
            activeDrums_ = 0;
            synth_.write(0xbd, 0x20);
        }
        for (unsigned v=0;v<melodicVoices_;++v) {
            auto& voice=voices_[v];
            if (voice.active && (channel==-1 || channel==voice.channel)) {
                synth_.write(0xb0+v,voice.reg);
                voice.active=false;
            }
        }
    }

    void noteOn(uint8_t channel, uint8_t note, uint8_t velocity)
    {
        if (velocity==0) { noteOff(channel,note); return; }
        noteOff(channel,note);
        const bool percussion = channel == 9;
        const auto program = programs_[channel];
        const auto& patch = percussion ? bank_.percussion[note] : bank_.programs[program];
        const auto& tuning = percussion ? settings_.percussion[note] : settings_.programs[program];
        const bool fixed = percussion && tuning.voice != 0;
        const int base = fixed ? tuning.pitch : note;
        const int pitch = std::clamp(base + tuning.transpose, 0, 127);
        if (fixed && settings_.rhythmMode) {
            triggerDrum(tuning.voice - 6, note, pitch, patch, velocity);
            return;
        }
        unsigned v=0;
        for (;v<melodicVoices_;++v) if(!voices_[v].active)break;
        if(v==melodicVoices_) {
            v=0;
            for(unsigned i=1;i<melodicVoices_;++i)
                if(voices_[i].age<voices_[v].age) v=i;
            synth_.write(0xb0+v, voices_[v].reg);
        }
        programVoice(v, patch, velocity);
        const auto hi = setPitch(v, pitch, true);
        // Releases and retriggers are always matched against the MIDI key.
        voices_[v]={true,note,channel,hi,++generation_};
    }

    bool render(const OplSampleSink& sink, std::size_t frames)
    {
        std::array<short,1024> batch{};
        while(frames) {
            const auto n=std::min<std::size_t>(frames,batch.size());
            synth_.update(batch.data(),static_cast<int>(n));
            if (!sink({batch.data(), n})) return false;
            frames-=n;
        }
        return true;
    }

private:
    static constexpr std::array<int,9> operators_{0,1,2,8,9,10,16,17,18};
    uint8_t setPitch(unsigned v, int pitch, bool keyOn)
    {
        constexpr double internalClock=3579545.0/72.0;
        const double hz=440.0*std::exp2((pitch-69)/12.0);
        int block=0;
        double fnum=hz*1048576.0/internalClock;
        while(fnum>1023.0 && block<7) {
            fnum/=2.0;
            ++block;
        }
        const auto rounded=std::clamp(static_cast<int>(std::lround(fnum)),1,1023);
        const uint8_t low=static_cast<uint8_t>(rounded);
        const uint8_t hi=static_cast<uint8_t>(((block&7)<<2)|(rounded>>8));
        synth_.write(0xa0+v, low);
        synth_.write(0xb0+v, hi | (keyOn ? 0x20 : 0));
        return hi;
    }

    void programOperator(unsigned voice, unsigned op, const OplPatch& patch,
                         uint8_t velocity, bool audible)
    {
        const auto& r = patch.registers;
        const int offset = operators_[voice] + 3 * op;
        // Only attenuate operators routed to the output. Keep the key-scale bits.
        const auto level = r[2 + op];
        const auto volume = (level & 0xc0) | std::min(63, (level & 63) + (127 - velocity) / 4);
        synth_.write(0x20 + offset, r[op]);
        synth_.write(0x40 + offset, audible ? volume : level);
        synth_.write(0x60 + offset, r[4 + op]);
        synth_.write(0x80 + offset, r[6 + op]);
        synth_.write(0xe0 + offset, r[8 + op] & 3);
    }

    void programVoice(unsigned voice, const OplPatch& patch, uint8_t velocity)
    {
        programOperator(voice, 0, patch, velocity, patch.registers[10] & 1);
        programOperator(voice, 1, patch, velocity, true);
        synth_.write(0xc0 + voice, patch.registers[10] & 15);
    }

    void releaseDrum(Drum drum)
    {
        if (!(activeDrums_ & drum.mask)) return;
        activeDrums_ &= ~drum.mask;
        synth_.write(0xbd, 0x20 | activeDrums_);
    }

    void triggerDrum(std::size_t index, uint8_t note, int pitch, const OplPatch& patch,
                     uint8_t velocity)
    {
        const auto drum = drums[index];
        // Two keys may share a drum. Give it a fresh rising edge and keep
        // its new owner so a late note-off cannot cut off the retrigger.
        releaseDrum(drum);
        if (drum.channel == 6)
            programVoice(drum.channel, patch, velocity);
        else
            programOperator(drum.channel, drum.op, patch, velocity, true);
        // Snare/hi-hat and tom/cymbal share frequency registers. Only the
        // selected operator is reprogrammed. The latest pitch wins.
        setPitch(drum.channel, pitch, false);
        drumNotes_[index] = note;
        activeDrums_ |= drum.mask;
        synth_.write(0xbd, 0x20 | activeDrums_);
    }

    CEmuopl synth_;
    const OplBank& bank_;
    const OplBankSettings& settings_;
    const unsigned melodicVoices_;
    std::array<uint8_t, drums.size()> drumNotes_{};
    uint8_t activeDrums_{};
    std::array<uint8_t, 16> programs_{};
    std::array<Voice,9> voices_{};
    uint64_t generation_{0};
};

void checkRate(uint32_t rate,uint32_t maxSeconds)
{
    if (rate<8000 || rate>96000 || !maxSeconds || maxSeconds>300)
        throw std::invalid_argument("Unsupported MIDI output rate or duration cap");
}

OplSampleSink collectSamples(std::vector<int16_t>& samples)
{
    return [&samples](std::span<const int16_t> block) {
        samples.insert(samples.end(), block.begin(), block.end());
        return true;
    };
}

} // namespace

std::vector<int16_t> renderMidiOpl(std::span<const uint8_t> midi,
                                    uint32_t rate,uint32_t maxSeconds)
{
    return renderMidiOpl(midi, defaultBank, rate, maxSeconds);
}

std::vector<int16_t> renderMidiOpl(std::span<const uint8_t> midi, const OplBank& bank,
                                   uint32_t rate, uint32_t maxSeconds)
{
    return renderMidiOpl(midi, bank, defaultSettings, rate, maxSeconds);
}

std::vector<int16_t> renderMidiOpl(
    std::span<const uint8_t> midi, const OplBank& bank, const OplBankSettings& settings,
    uint32_t rate, uint32_t maxSeconds)
{
    std::vector<int16_t> samples;
    (void)streamMidiOpl(midi, bank, settings, collectSamples(samples), rate, maxSeconds);
    return samples;
}

bool streamMidiOpl(std::span<const uint8_t> midi, const OplBank& bank,
                   const OplSampleSink& sink, uint32_t rate, uint32_t maxSeconds)
{
    return streamMidiOpl(midi, bank, defaultSettings, sink, rate, maxSeconds);
}

bool streamMidiOpl(
    std::span<const uint8_t> midi, const OplBank& bank, const OplBankSettings& settings,
    const OplSampleSink& sink, uint32_t rate, uint32_t maxSeconds)
{
    checkRate(rate,maxSeconds);
    if (!sink) throw std::invalid_argument("Missing OPL sample sink");
    Bytes file(midi);
    file.tag("MThd");
    const auto headerSize=file.be32();
    if (headerSize<6 || headerSize>file.remaining())
        throw std::invalid_argument("Unsupported MIDI header");
    const auto header=file.sub(headerSize);
    Bytes h(header);
    const auto format=h.be16(), tracks=h.be16(), division=h.be16();
    if (format!=0 || tracks!=1 || (division&0x8000u) || !division)
        throw std::invalid_argument("Expected format-0 MIDI with PPQN timebase");
    file.tag("MTrk");
    const auto trackBytes=file.be32();
    Bytes events(file.sub(trackBytes));

    const uint64_t capacity=uint64_t(rate)*maxSeconds;
    const uint64_t denominator=uint64_t(division)*1000000u;
    uint64_t remainder=0;
    uint32_t tempo=500000;
    uint8_t running=0;
    uint64_t emitted = 0;
    Opl opl(rate, bank, settings);
    bool sawEnd=false;
    while(events.remaining()) {
        const uint32_t delta=events.vlq();
        const uint64_t multiplier=uint64_t(tempo)*rate;
        const uint64_t framesLeft=capacity-emitted;
        // At most 96000 * 300 * 32767 * 1e6, which fits in uint64_t.
        // Account for fractional time carried across tempo changes before
        // multiplying a potentially large delta by the new tempo.
        const uint64_t available = framesLeft * denominator;
        if (remainder > available || delta > (available - remainder) / multiplier)
            throw std::length_error("MIDI output exceeds duration cap");
        const uint64_t numerator=uint64_t(delta)*multiplier+remainder;
        const uint64_t frames=numerator/denominator;
        remainder=numerator%denominator;
        if (!opl.render(sink, static_cast<std::size_t>(frames))) return false;
        emitted += frames;

        const auto byte = events.next();
        if (byte < 0xf0) {
            // Under running status the first byte is already event data.
            if (byte >= 0x80) running = byte;
            if (!running)
                throw std::invalid_argument("Invalid MIDI running status");
            const auto first = byte < 0x80 ? byte : events.next();
            if (first >= 0x80) throw std::invalid_argument("Invalid MIDI data");
            const auto command = running & 0xf0;
            const auto channel = running & 0x0f;
            if (command == 0xc0) {
                opl.programChange(channel, first);
                continue;
            }
            if (command == 0xd0) continue;
            const auto second = events.next();
            if (second >= 0x80) throw std::invalid_argument("Invalid MIDI data");
            if (command == 0x90) opl.noteOn(channel, first, second);
            else if (command == 0x80) opl.noteOff(channel, first);
            else if (command == 0xb0 && (first == 120 || first == 123))
                opl.allOff(channel);
            continue;
        }
        const auto status = byte;
        running=0;
        if (status==0xff) {
            const auto type=events.next();
            const auto count=events.vlq();
            const auto bytes=events.sub(count);
            if (type==0x51) {
                if (count!=3) throw std::invalid_argument("Invalid MIDI tempo");
                tempo=(uint32_t(bytes[0])<<16)|(uint32_t(bytes[1])<<8)|bytes[2];
                if (!tempo) throw std::invalid_argument("Zero MIDI tempo");
            }
            if (type==0x2f) {
                if (count) throw std::invalid_argument("Invalid end-of-track");
                sawEnd=true;
                break;
            }
        } else if (status==0xf0 || status==0xf7) {
            events.skip(events.vlq());
        } else {
            throw std::invalid_argument("Unsupported MIDI system event");
        }
    }
    if (!sawEnd)
        throw std::invalid_argument("Missing MIDI end-of-track");
    opl.allOff();
    const auto tail=std::min<uint64_t>(capacity-emitted, uint64_t(rate)*160/1000);
    return opl.render(sink, static_cast<std::size_t>(tail));
}

std::vector<int16_t> renderXmidiOpl(std::istream& xmi,std::size_t track,
                                     uint32_t rate,uint32_t maxSeconds)
{
    return renderXmidiOpl(xmi, defaultBank, track, rate, maxSeconds);
}

std::vector<int16_t> renderXmidiOpl(std::istream& xmi, const OplBank& bank,
                                    std::size_t track, uint32_t rate, uint32_t maxSeconds)
{
    return renderXmidiOpl(xmi, bank, defaultSettings, track, rate, maxSeconds);
}

std::vector<int16_t> renderXmidiOpl(
    std::istream& xmi, const OplBank& bank, const OplBankSettings& settings,
    std::size_t track, uint32_t rate, uint32_t maxSeconds)
{
    std::vector<int16_t> samples;
    (void)streamXmidiOpl(xmi, bank, settings, collectSamples(samples), track, rate, maxSeconds);
    return samples;
}

bool streamXmidiOpl(std::istream& xmi, const OplBank& bank, const OplSampleSink& sink,
                    std::size_t track, uint32_t rate, uint32_t maxSeconds)
{
    return streamXmidiOpl(xmi, bank, defaultSettings, sink, track, rate, maxSeconds);
}

bool streamXmidiOpl(
    std::istream& xmi, const OplBank& bank, const OplBankSettings& settings,
    const OplSampleSink& sink, std::size_t track, uint32_t rate, uint32_t maxSeconds)
{
    checkRate(rate,maxSeconds);
    if (!sink) throw std::invalid_argument("Missing OPL sample sink");
    const auto tracks=XmiFile::decodeMidi(xmi);
    if (track>=tracks.size())
        throw std::out_of_range("XMIDI track index out of range");
    const auto& midi=tracks[track];
    return streamMidiOpl(
        {reinterpret_cast<const uint8_t*>(midi.data()), midi.size()},
        bank, settings, sink, rate, maxSeconds);
}

} // namespace eastwood
