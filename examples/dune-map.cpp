// This example links the separately GPL-licensed optional terrain library.
#include <eastwood/DuneMapSeed.h>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

int main(int argc,char** argv)
{
    if(argc!=2) {
        std::cerr<<"Usage: eastwood-example-dune-map seed\n";
        return 2;
    }
    try {
        const auto raw=std::stoull(argv[1]);
        if(raw>UINT32_MAX) throw std::out_of_range("Seed exceeds 32 bits");
        const auto terrain=eastwood::generateDune2Map(static_cast<uint32_t>(raw));
        std::cout<<"Generated 64 x 64 Dune II map; first tile: "
                 <<terrain[0]<<", last tile: "<<terrain.back()<<'\n';
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
