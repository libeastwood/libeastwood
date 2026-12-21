#include "eastwood/XmidiOpl.h"
#include "eastwood/XmiFile.h"
#include "eastwood/adl/emuopl.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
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
        return (uint32_t(next())<<24)|(uint32_t(next())<<16)|
               (uint32_t(next())<<8)|next();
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

class Opl {
public:
    explicit Opl(uint32_t rate): synth_(static_cast<int>(rate),true,false)
    {
        synth_.settype(Copl::TYPE_OPL2);
        synth_.init();
        synth_.write(0xbd,0);
        for (unsigned v=0;v<9;++v) {
            const int mod=operators_[v], car=mod+3;
            synth_.write(0x20+mod, 0x01);
            synth_.write(0x20+car, 0x01);
            synth_.write(0x40+mod, 0x3f);
            synth_.write(0x40+car, 0x00);
            synth_.write(0x60+mod, 0xf2);
            synth_.write(0x60+car, 0xf2);
            synth_.write(0x80+mod, 0x77);
            synth_.write(0x80+car, 0x77);
            synth_.write(0xe0+mod, 0x00);
            synth_.write(0xe0+car, 0x00);
            synth_.write(0xc0+v, 0x01); // Additive, muted modulator.
        }
    }

    void noteOff(uint8_t channel, uint8_t note)
    {
        for (unsigned v=0;v<9;++v) {
            auto& voice=voices_[v];
            if (voice.active && voice.note==note && voice.channel==channel) {
                synth_.write(0xb0+v,voice.reg);
                voice.active=false;
            }
        }
    }

    void allOff(int channel=-1)
    {
        for (unsigned v=0;v<9;++v) {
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
        unsigned v=0;
        for (;v<9;++v) if(!voices_[v].active)break;
        if(v==9) {
            v=0;
            for(unsigned i=1;i<9;++i)
                if(voices_[i].age<voices_[v].age) v=i;
            synth_.write(0xb0+v, voices_[v].reg);
        }
        constexpr double internalClock=3579545.0/72.0;
        const double hz=440.0*std::exp2((static_cast<int>(note)-69)/12.0);
        int block=0;
        double fnum=hz*1048576.0/internalClock;
        while(fnum>1023.0 && block<7) {
            fnum/=2.0;
            ++block;
        }
        const auto rounded=std::clamp(static_cast<int>(std::lround(fnum)),1,1023);
        const uint8_t low=static_cast<uint8_t>(rounded);
        const uint8_t hi=static_cast<uint8_t>(((block&7)<<2)|(rounded>>8));
        // Basic dynamics without a General MIDI instrument bank.
        synth_.write(0x40+operators_[v]+3,(127-velocity)/4);
        synth_.write(0xa0+v,low);
        synth_.write(0xb0+v,hi|0x20);
        voices_[v]={true,note,channel,hi,++generation_};
    }

    void render(std::vector<int16_t>& output,std::size_t frames)
    {
        std::array<short,1024> batch{};
        while(frames) {
            const auto n=std::min<std::size_t>(frames,batch.size());
            synth_.update(batch.data(),static_cast<int>(n));
            output.insert(output.end(),batch.data(),batch.data()+n);
            frames-=n;
        }
    }

private:
    static constexpr std::array<int,9> operators_{0,1,2,8,9,10,16,17,18};
    CEmuopl synth_;
    std::array<Voice,9> voices_{};
    uint64_t generation_{0};
};

void checkRate(uint32_t rate,uint32_t maxSeconds)
{
    if (rate<8000 || rate>96000 || !maxSeconds || maxSeconds>300)
        throw std::invalid_argument("Unsupported MIDI output rate or duration cap");
}

} // namespace

std::vector<int16_t> renderMidiOpl(std::span<const uint8_t> midi,
                                    uint32_t rate,uint32_t maxSeconds)
{
    checkRate(rate,maxSeconds);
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
    std::vector<int16_t> samples;
    Opl opl(rate);
    bool sawEnd=false;
    while(events.remaining()) {
        const uint32_t delta=events.vlq();
        const uint64_t multiplier=uint64_t(tempo)*rate;
        const uint64_t framesLeft=capacity-samples.size();
        // Checked before multiplication: prevents overflow even on hostile VLQ.
        if (uint64_t(delta) > (framesLeft*denominator)/multiplier)
            throw std::length_error("MIDI output exceeds duration cap");
        const uint64_t numerator=uint64_t(delta)*multiplier+remainder;
        const uint64_t frames=numerator/denominator;
        remainder=numerator%denominator;
        if (frames>framesLeft)
            throw std::length_error("MIDI output exceeds duration cap");
        opl.render(samples,static_cast<std::size_t>(frames));

        uint8_t status=events.next();
        if (status<0x80) {
            if (running<0x80 || running>=0xf0)
                throw std::invalid_argument("Invalid MIDI running status");
            // Reuse this data byte instead of rewinding (events owns the cursor).
            const auto first=status;
            status=running;
            const unsigned command=status&0xf0;
            const unsigned channel=status&0x0f;
            if (first>=0x80)
                throw std::invalid_argument("Invalid MIDI data");
            if (command==0xc0 || command==0xd0) continue; // One data byte.
            const auto second=events.next();
            if (second>=0x80) throw std::invalid_argument("Invalid MIDI data");
            if (command==0x90)
                opl.noteOn(channel,first,second);
            else if (command==0x80)
                opl.noteOff(channel,first);
            else if (command==0xb0 && (first==120 || first==123))
                opl.allOff(channel);
            continue;
        }
        if (status<0xf0) {
            running=status;
            const auto command=status&0xf0;
            const auto channel=status&0x0f;
            const auto first=events.next();
            if (first>=0x80) throw std::invalid_argument("Invalid MIDI data");
            if (command==0xc0 || command==0xd0) continue;
            const auto second=events.next();
            if (second>=0x80) throw std::invalid_argument("Invalid MIDI data");
            if (command==0x90) opl.noteOn(channel,first,second);
            else if (command==0x80) opl.noteOff(channel,first);
            else if (command==0xb0 && (first==120 || first==123))
                opl.allOff(channel);
            continue;
        }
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
    const auto tail=std::min<uint64_t>(capacity-samples.size(), uint64_t(rate)*160/1000);
    opl.render(samples,static_cast<std::size_t>(tail));
    return samples;
}

std::vector<int16_t> renderXmidiOpl(std::istream& xmi,std::size_t track,
                                     uint32_t rate,uint32_t maxSeconds)
{
    checkRate(rate,maxSeconds);
    const auto tracks=XmiFile::decodeMidi(xmi);
    if (track>=tracks.size())
        throw std::out_of_range("XMIDI track index out of range");
    const auto& midi=tracks[track];
    return renderMidiOpl(
        {reinterpret_cast<const uint8_t*>(midi.data()), midi.size()},
        rate,maxSeconds);
}

} // namespace eastwood
