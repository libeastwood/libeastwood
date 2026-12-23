#include <eastwood/AudFile.h>
#include "../src/AudKernels.h"

#include <algorithm>
#include <array>
#include <sstream>
#include <string>
#include <vector>

namespace {
using Bytes=std::vector<uint8_t>;
void append16(Bytes& b,unsigned n) {b.push_back(n&255);b.push_back((n>>8)&255);}
void append32(Bytes& b,uint32_t n) {append16(b,n&65535);append16(b,n>>16);}
void chunk(Bytes& dst,const Bytes& packed,unsigned decoded) {
    append16(dst,packed.size());append16(dst,decoded);append32(dst,0xdeaf);
    dst.insert(dst.end(),packed.begin(),packed.end());
}
bool check(const Bytes& chunks,const Bytes& expected,unsigned flags,unsigned type) {
    Bytes aud;
    append16(aud,22050);append32(aud,chunks.size());append32(aud,expected.size());
    aud.push_back(flags);aud.push_back(type);aud.insert(aud.end(),chunks.begin(),chunks.end());
    std::istringstream input(std::string(reinterpret_cast<const char*>(aud.data()),aud.size()),std::ios::binary);
    const auto sound=eastwood::AudFile(input).getSound();
    return sound.frequency()==22050 && sound.channels()==((flags&1)?2:1) &&
        sound.format()==(type==99?eastwood::FMT_S16LE:eastwood::FMT_U8) &&
        std::ranges::equal(sound.samples(),expected);
}

bool snd1() {
    Bytes chunks,expected;
    chunk(chunks,{0,255},2);expected={0,255};
    for(unsigned run=0;run<3;++run) {
        Bytes packed,decoded;
        int sample=128;
        // Repeat, 2-bit deltas, 4-bit deltas, literal, signed single delta.
        packed.push_back(0xff);decoded.insert(decoded.end(),64,128);
        for(unsigned bits:{2u,4u}) {
            packed.push_back(static_cast<uint8_t>((bits==2?0:64)|63));
            Bytes codes(64);
            for(unsigned i=0;i<64;++i)codes[i]=static_cast<uint8_t>(run==0?0:run==1?255:i*73);
            packed.insert(packed.end(),codes.begin(),codes.end());
            const auto start=decoded.size();decoded.resize(start+64*8/bits);
            sample=bits==2?eastwood::aud::deltaScalar<2>(codes.data(),64,decoded.data()+start,sample):
                           eastwood::aud::deltaScalar<4>(codes.data(),64,decoded.data()+start,sample);
        }
        packed.insert(packed.end(),{0x82,0,128,250,0xa9,0xc5});
        decoded.insert(decoded.end(),{0,128,250,255});
        decoded.insert(decoded.end(),6,255);
        chunk(chunks,packed,decoded.size());expected.insert(expected.end(),decoded.begin(),decoded.end());
    }
    return check(chunks,expected,0,1);
}

bool ima(unsigned channels) {
    Bytes chunks,expected;
    std::array<eastwood::aud::ImaState,2> s{};
    for(unsigned n:{8u,130u,1024u,6u}) {
        Bytes packed(n*channels);
        for(unsigned i=0;i<packed.size();++i)packed[i]=static_cast<uint8_t>(i*113+n);
        for(unsigned i=0;i<packed.size();i+=channels)
            for(unsigned shift:{0u,4u})
                for(unsigned c=0;c<channels;++c)
                    append16(expected,s[c].nextScalar((packed[i+c]>>shift)&15));
        chunk(chunks,packed,4*packed.size());
    }
    return check(chunks,expected,2|(channels-1),99);
}
}

int main() {
    return snd1() && ima(1) && ima(2)?0:1;
}
