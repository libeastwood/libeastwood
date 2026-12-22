#include <eastwood/XmidiOpl.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <future>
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
template<class F> void expectInvalid(F&& callback)
{
    try { callback(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Invalid instrument data accepted");
}

void testBankReaders()
{
    const std::array<uint8_t, 11> registers{1,2,3,4,5,6,7,8,9,10,11};
    Bytes ibk{'I','B','K',0x1a};
    ibk.resize(3204, 0);
    for (unsigned i = 0; i < 128; ++i) {
        std::copy(registers.begin(), registers.end(), ibk.begin() + 4 + i * 16);
        ibk[4 + i * 16] = static_cast<uint8_t>(i);
    }
    const auto patches = eastwood::readOplIbk(ibk);
    for (unsigned i = 0; i < 128; ++i) {
        auto expected = registers;
        expected[0] = static_cast<uint8_t>(i);
        check(patches[i].registers == expected, "IBK stride or register mismatch");
    }
    ibk[3] = 0;
    expectInvalid([&]{ (void)eastwood::readOplIbk(ibk); });
    ibk[3] = 0x1a;
    for (auto length : {3205, 3203, 2052, 3, 0}) {
        ibk.resize(length);
        expectInvalid([&]{ (void)eastwood::readOplIbk(ibk); });
    }

    Bytes sbi{'S','B','I',0x1a};
    sbi.resize(36, 0);
    sbi.insert(sbi.end(), registers.begin(), registers.end());
    for (auto length : {47, 51, 52}) {
        sbi.resize(length, 0xff);
        check(eastwood::readOplSbi(sbi).registers == registers, "SBI padding or register mismatch");
    }
    sbi[0] = 'X';
    expectInvalid([&]{ (void)eastwood::readOplSbi(sbi); });
    sbi[0] = 'S';
    for (auto length : {53, 46, 0}) {
        sbi.resize(length);
        expectInvalid([&]{ (void)eastwood::readOplSbi(sbi); });
    }

    // Use independent file offsets for the three Westwood layouts.
    struct Layout { std::size_t entries, firstInstrument, dataStart; };
    for (const Layout layout : {Layout{150, 420, 720}, Layout{250, 620, 1120},
                                Layout{500, 1500, 2500}}) {
        const auto [entries, table, start] = layout;
        Bytes adl(start, 0xff);
        adl.insert(adl.end(), {1,2,11,9,10,3,4,5,6,7,8});
        const auto last = entries - 1;
        auto pointTo = [&](std::size_t offset) {
            adl[table + 2 * last] = static_cast<uint8_t>(offset);
            adl[table + 2 * last + 1] = static_cast<uint8_t>(offset >> 8);
        };
        pointTo(4 * entries);
        check(eastwood::readOplAdl(adl, last, entries).registers == registers,
              "ADL offset or register order");
        auto read = [&](std::size_t id) { (void)eastwood::readOplAdl(adl, id, entries); };
        expectInvalid([&]{ read(0); });
        expectInvalid([&]{ read(entries); });
        expectInvalid([&]{ read(static_cast<std::size_t>(-1)); });
        expectInvalid([&]{ (void)eastwood::readOplAdl(adl, 0, 0); });
        for (auto offset : {std::size_t{0}, 4 * entries - 1, 4 * entries + 1}) {
            pointTo(offset);
            expectInvalid([&]{ read(last); });
        }
        pointTo(4 * entries);
        adl.pop_back();
        expectInvalid([&]{ read(last); });
        adl.resize(start - 1);
        expectInvalid([&]{ read(last); });
    }
}
}
int main() try
{
    testBankReaders();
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

    // One tick at 500000 us, followed by one at 250000 us.
    const auto change=midi({0,0x90,60,100,1,0xff,0x51,3,0x03,0xd0,0x90,
                            1,0x80,60,0,0,0xff,0x2f,0});
    check(eastwood::renderMidiOpl(change,rate).size()==200+tail,
          "Carry fractional time across tempo changes");
    const auto atCap=midi({120,0xff,0x2f,0});
    check(eastwood::renderMidiOpl(atCap,rate,1).size()==rate,
          "Exact duration cap must trim release");
    // 1 tick at initial tempo plus 119 at 500001 us slightly exceeds 1s.
    const auto overCap=midi({1,0xff,0x51,3,0x07,0xa1,0x21,119,0xff,0x2f,0});
    check(rejects([&]{(void)eastwood::renderMidiOpl(overCap,rate,1);}),
          "Fractional excess at the duration cap");

    eastwood::OplBank bank;
    bank.programs[5].registers[1]=2; // Double carrier frequency.
    const auto program=midi({0,0xc0,5,0,0x90,60,100,60,0x80,60,0,0,0xff,0x2f,0});
    const auto keyed=eastwood::renderMidiOpl(program,bank,rate);
    check(keyed!=solo && audible(keyed) && keyed.size()==solo.size(),
          "Program must change timbre while keeping note duration");
    check(eastwood::renderMidiOpl(program,rate)==solo &&
          eastwood::renderMidiOpl(note,bank,rate)==solo,"Generic fallback changed");
    std::vector<int16_t> streamed;
    std::size_t blocks = 0;
    const auto collect = [&](std::span<const int16_t> block) {
        check(!block.empty() && block.size() <= 1024, "Invalid PCM block size");
        streamed.insert(streamed.end(), block.begin(), block.end());
        ++blocks;
        return true;
    };
    for (auto hz : {8000u, 16000u, 44100u, 48000u, 96000u}) {
        for (const auto* track : {&program, &change, &atCap}) {
            streamed.clear();
            blocks = 0;
            check(eastwood::streamMidiOpl(*track, bank, collect, hz, 1), "MIDI stream cancelled");
            check(blocks > 1 && streamed == eastwood::renderMidiOpl(*track, bank, hz, 1),
                  "Stream changed samples, duration or release tail");
        }
    }
    blocks = 0;
    const auto cancel = [&](std::span<const int16_t>) { return ++blocks < 2; };
    check(!eastwood::streamMidiOpl(program, bank, cancel, rate) && blocks == 2,
          "Cancellation did not stop MIDI decoding");
    blocks = 0;
    const auto endOnly = midi({0,0xff,0x2f,0});
    check(!eastwood::streamMidiOpl(endOnly, bank, cancel, rate) && blocks == 2,
          "Cancellation during release");
    expectInvalid([&]{ (void)eastwood::streamMidiOpl(note, bank, {}); });
    bool sinkError = false;
    try {
        (void)eastwood::streamMidiOpl(note, bank, [](std::span<const int16_t>) -> bool {
            throw std::runtime_error("sink error");
        });
    } catch (const std::runtime_error& error) {
        sinkError = std::string(error.what()) == "sink error";
    }
    check(sinkError, "Stream sink exception lost");
    streamed.clear();
    check(rejects([&]{ (void)eastwood::streamMidiOpl(overCap, bank, collect, rate, 1); })
          && streamed.size() < rate, "Partial stream exceeded duration cap");

    const auto runningProgram=midi({0,0xc0,6,0,5,0,0x90,60,100,
                                    60,0x80,60,0,0,0xff,0x2f,0});
    check(eastwood::renderMidiOpl(runningProgram,bank,rate)==keyed,
          "Running program change");
    const auto independent=midi({0,0xc1,5,0,0x90,60,100,60,0x80,60,0,0,0xff,0x2f,0});
    check(eastwood::renderMidiOpl(independent,bank,rate)==solo,
          "Program change leaked across channels");
    const auto held=midi({0,0x90,60,100,30,0xc0,5,30,0x80,60,0,0,0xff,0x2f,0});
    check(eastwood::renderMidiOpl(held,bank,rate)==solo,
          "Program change retuned an active voice");
    bank.percussion[60]=bank.programs[5];
    const auto drum=midi({0,0x99,60,100,60,0x89,60,0,0,0xff,0x2f,0});
    check(eastwood::renderMidiOpl(drum,bank,rate)==keyed,
          "Channel 10 must select percussion by note");
    const auto otherRate=eastwood::renderMidiOpl(program,bank,22050);
    std::vector<std::future<bool>> workers;
    for (unsigned n=0;n<8;++n)
        workers.push_back(std::async(std::launch::async,[&,n] {
            return n%2 ? eastwood::renderMidiOpl(program,bank,22050)==otherRate
                       : eastwood::renderMidiOpl(note,rate)==solo;
        }));
    for (auto& worker : workers)
        check(worker.get(),"Concurrent chip state crossed render calls");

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
    std::istringstream customSource(std::string(xmi,sizeof(xmi)-1),std::ios::binary);
    const auto custom=eastwood::renderXmidiOpl(customSource,bank,0,rate);
    check(custom!=xmiPcm && audible(custom) && custom.size()==xmiPcm.size(),
          "XMI program change did not select the supplied patch");
    streamed.clear();
    std::istringstream streamSource(std::string(xmi,sizeof(xmi)-1),std::ios::binary);
    check(eastwood::streamXmidiOpl(streamSource, bank, collect, 0, rate) && streamed == custom,
          "XMIDI stream differs from offline render");
    std::istringstream stopSource(std::string(xmi,sizeof(xmi)-1),std::ios::binary);
    blocks = 0;
    check(!eastwood::streamXmidiOpl(stopSource, bank, cancel, 0, rate) && blocks == 2,
          "XMIDI stream ignored cancellation");
    std::istringstream invalidTrack(std::string(xmi,sizeof(xmi)-1),std::ios::binary);
    check(rejects([&]{(void)eastwood::renderXmidiOpl(invalidTrack,1,rate);}),
          "XMIDI track bounds");

    for (auto malformed : {
            midi({0,0xc0,0x80,0,0xff,0x2f,0}),
            midi({0,0x99,0xff,64,0,0xff,0x2f,0}),
            midi({0,0xc0,1,0,0xff,1,0,0,2,0,0xff,0x2f,0}),
            midi({0,0xf0,2,1}),
            midi({0,0xff,0x51,3,0,0,0,0,0xff,0x2f,0})})
        check(rejects([&]{(void)eastwood::renderMidiOpl(malformed,bank,rate);}),
              "Malformed MIDI accepted");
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
