// Render one XMI track directly through libeastwood OPL2 to PCM16 WAV.
#include <eastwood/XmidiOpl.h>
#include <eastwood/Exception.h>
#include <filesystem>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>

static void put16(std::ostream& out,uint16_t value)
{
    out.put(static_cast<char>(value));
    out.put(static_cast<char>(value>>8));
}
static void put32(std::ostream& out,uint32_t value)
{
    put16(out,static_cast<uint16_t>(value));
    put16(out,static_cast<uint16_t>(value>>16));
}
int main(int argc,char** argv)
{
    if(argc!=3) {
        std::cerr<<"Usage: eastwood-example-xmi track.xmi output.wav\n";
        return 2;
    }
    try {
        constexpr uint32_t rate=44100;
        std::ifstream input(argv[1],std::ios::binary);
        if(!input) throw std::runtime_error("Could not open XMI input");
        if(std::filesystem::exists(argv[2]) && std::filesystem::equivalent(argv[1],argv[2]))
            throw std::runtime_error("Refusing to overwrite the input");
        const auto samples=eastwood::renderXmidiOpl(input,0,rate);
        std::ofstream output(argv[2],std::ios::binary);
        if(!output) throw std::runtime_error("Could not open WAV output");
        const auto dataBytes=static_cast<uint32_t>(samples.size()*2);
        output.write("RIFF",4);put32(output,36u+dataBytes);
        output.write("WAVEfmt ",8);put32(output,16);
        put16(output,1);put16(output,1);put32(output,rate);
        put32(output,rate*2);put16(output,2);put16(output,16);
        output.write("data",4);put32(output,dataBytes);
        for(auto sample:samples) put16(output,static_cast<uint16_t>(sample));
        output.close();
        if(!output) throw std::runtime_error("Could not write WAV output");
        std::cout<<"Wrote "<<samples.size()<<" OPL2 PCM frames\n";
    } catch(const eastwood::Exception& e) {
        std::cerr<<e.getMessage()<<'\n';
        return 1;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
