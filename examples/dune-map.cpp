// This example links the separately GPL-licensed optional terrain library.
#include <eastwood/DuneMapSeed.h>
#include <cstdint>
#include <charconv>
#include <string_view>
#include <iostream>
#include <stdexcept>

int main(int argc,char** argv)
{
    if(argc!=2) {
        std::cerr<<"Usage: eastwood-example-dune-map seed\n";
        return 2;
    }
    try {
        const std::string_view text(argv[1]);
        uint32_t seed;
        const auto end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, seed);
        if (parsed.ec != std::errc{} || parsed.ptr != end)
            throw std::invalid_argument("Expected an unsigned 32-bit decimal seed");
        const auto terrain=eastwood::generateDune2Map(seed);
        std::cout<<"Generated 64 x 64 Dune II map; first tile: "
                 <<terrain[0]<<", last tile: "<<terrain.back()<<'\n';
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
