#include <eastwood/XmidiOpl.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Bytes=std::vector<uint8_t>;
void check(bool okay,const char* why)
{
    if (!okay) throw std::runtime_error(why);
}
void big(Bytes& out,uint32_t x)
{
    out.push_back(x>>24);out.push_back(x>>16);out.push_back(x>>8);out.push_back(x);
}
Bytes midi(const Bytes& track)
{
    Bytes out{'M','T','h','d',0,0,0,6,0,0,0,1,0,60,'M','T','r','k'};
    big(out,static_cast<uint32_t>(track.size()));
    out.insert(out.end(),track.begin(),track.end());
    return out;
}
bool audible(const std::vector<int16_t>& pcm)
{
    return std::any_of(pcm.begin(),pcm.end(),[](int16_t x){return x!=0;});
}
template<class F> bool rejects(F&& callback)
{
    try { callback(); } catch (const std::exception&) { return true; }
    return false;
}
}
int main() try
{
    constexpr uint32_t rate=16000;
    constexpr uint32_t tail=rate*160/1000;
    // 60 PPQN and 500000 us per quarter: 60 ticks = 8000 frames.
    const auto note=midi({0,0x90,60,100,60,0x80,60,0,0,0xff,0x2f,0});
    const auto solo=eastwood::renderMidiOpl(note,rate);
    check(solo.size()==8000+tail, "Single note timing");
    check(audible(solo), "OPL2 voice is silent");
    const auto repeat=eastwood::renderMidiOpl(note,rate);
    check(solo==repeat, "OPL2 rendering not deterministic");

    const auto tempo=midi({0,0xff,0x51,3,0x03,0xd0,0x90,
                           0,0x90,60,100,60,0x80,60,0,0,0xff,0x2f,0});
    const auto quick=eastwood::renderMidiOpl(tempo,rate);
    check(quick.size()==4000+tail, "Tempo conversion");

    // Running status: second note-on, then two velocity-zero note-offs.
    const auto running=midi({0,0x90,60,100,0,64,100,
                             60,60,0,0,64,0,0,0xff,0x2f,0});
    const auto runOutput=eastwood::renderMidiOpl(running,rate);
    check(runOutput.size()==8000+tail && audible(runOutput),
          "Running status and note-on velocity zero");

    const auto allOff=midi({0,0x90,60,100,60,0xb0,123,0,0,0xff,0x2f,0});
    check(eastwood::renderMidiOpl(allOff,rate).size()==8000+tail,
          "All-notes-off controller");

    Bytes poly;
    for(uint8_t n=48;n!=60;++n)
        poly.insert(poly.end(),{0,0x90,n,100});
    poly.insert(poly.end(),{60,0xb0,120,0,0,0xff,0x2f,0});
    check(audible(eastwood::renderMidiOpl(midi(poly),rate)),
          "Polyphony and voice stealing");

    // Direct conversion of the existing synthetic XMIDI track.
    constexpr char xmi[]=
        "FORM\x00\x00\x00\x20" "XMID"
        "EVNT\x00\x00\x00\x14"
        "\xff\x03\x03" "Dun" "\xc0\x05" "\x02\x90\x3c\x64\x04"
        "\x0a\x14\x1e\x1e\xff\x2f\x00";
    std::istringstream source(std::string(xmi,sizeof(xmi)-1),std::ios::binary);
    const auto xmiPcm=eastwood::renderXmidiOpl(source,0,rate);
    check(audible(xmiPcm) && xmiPcm.size()>tail,
          "Direct XMIDI to OPL output");
    std::istringstream invalidTrack(std::string(xmi,sizeof(xmi)-1),std::ios::binary);
    check(rejects([&]{(void)eastwood::renderXmidiOpl(invalidTrack,1,rate);}),
          "XMIDI track bounds");

    auto truncated=note;
    truncated.pop_back();
    check(rejects([&]{(void)eastwood::renderMidiOpl(truncated,rate);}),
          "Missing MIDI terminator");
    auto wrongTag=note;
    wrongTag[0]='X';
    check(rejects([&]{(void)eastwood::renderMidiOpl(wrongTag,rate);}),
          "Wrong header accepted");
    check(rejects([&]{(void)eastwood::renderMidiOpl(note,0);}),
          "Invalid sample rate accepted");
    const auto tooLong=midi({0,0x90,60,100,0x82,0x2c,0x80,60,0,
                              0,0xff,0x2f,0});
    check(rejects([&]{(void)eastwood::renderMidiOpl(tooLong,rate,1);}),
          "MIDI duration cap ignored");

    std::puts("XMIDI/MIDI -> OPL2 mono PCM renderer passed");
    return 0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"XMIDI OPL: %s\n",e.what());
    return 1;
}
