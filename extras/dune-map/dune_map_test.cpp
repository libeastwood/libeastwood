#include <eastwood/DuneMapSeed.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <future>
#include <utility>
#include <vector>

static uint64_t fullHash(const std::array<uint16_t,4096>& tiles)
{
    uint64_t hash=14695981039346656037ull;
    for(uint16_t tile:tiles) {
        hash=(hash^static_cast<uint8_t>(tile))*1099511628211ull;
        hash=(hash^static_cast<uint8_t>(tile >> 8))*1099511628211ull;
    }
    return hash;
}
int main()
{
    constexpr std::pair<uint32_t,uint64_t> examples[]{
        {0,0xa19ae49d697db936ull}, {1,0x904fe78b82f63bbCull},
        {42,0x093df5b0844c7b01ull}, {332,0x188e28744ea272a3ull},
        {353,0xdaa1087fcfae6148ull}, {1498,0x2bdb9f9ba1498308ull},
        {65535,0x6988aafddb537623ull}, {0xffffffffu,0xa19ae49d697db936ull}
    };
    for(auto [seed,expected] : examples) {
        if(fullHash(eastwood::generateDune2Map(seed))!=expected) {
            std::fprintf(stderr,"Dune map seed %u diverged\n",seed);
            return 1;
        }
    }
    std::vector<std::future<uint64_t>> results;
    for(int i=0;i<24;++i) {
        results.push_back(std::async(std::launch::async,[i] {
            return fullHash(eastwood::generateDune2Map(i%2?353u:1498u));
        }));
    }
    for(int i=0;i<24;++i)
        if(results[i].get()!=(i%2?0xdaa1087fcfae6148ull:0x2bdb9f9ba1498308ull))
            return 1;
    std::puts("Dune II map tile hashes and concurrency passed");
}
