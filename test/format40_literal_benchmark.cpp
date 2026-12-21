#include <eastwood/GraphicsCompression.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

namespace eastwood {
std::vector<uint8_t> encodeFormat40Prior(std::span<const uint8_t>,
                                          std::span<const uint8_t>);
}

template<class F>
static double timeEncoder(F&& f, unsigned batch)
{
    using Clock=std::chrono::steady_clock;
    volatile uint64_t checksum=0;
    const auto start=Clock::now();
    for(unsigned i=0;i<batch;++i) {
        const auto bytes=f();
        checksum=checksum+bytes.size()+(bytes.empty()?0:bytes[bytes.size()/2]);
    }
    const auto stop=Clock::now();
    return std::chrono::duration<double,std::micro>(stop-start).count()/batch;
}
int main()
{
    constexpr std::size_t length=320*200;
    std::mt19937 rng(20261221);
    for(int mode=0;mode<5;++mode) {
        std::vector<uint8_t> before(length),after(length);
        for(auto& c:before)c=static_cast<uint8_t>(rng());
        after=before;
        for(std::size_t i=0;i<length;++i) {
            const uint8_t delta=mode==0?static_cast<uint8_t>(rng()):
                mode==1?static_cast<uint8_t>((i*31+7)%251+1):
                mode==2?static_cast<uint8_t>((i%16)==0?0:(i%37+1)):
                mode==3?static_cast<uint8_t>((i/64)%8+1):
                        static_cast<uint8_t>((i%4096)<200?0:(rng()%254+1));
            after[i]^=delta;
        }
        const auto prior=[&]{return eastwood::encodeFormat40Prior(before,after);};
        const auto current=[&]{return eastwood::encodeFormat40(before,after);};
        if(prior()!=current()){
            std::fprintf(stderr,"Byte mismatch in mode %d\n",mode);
            return 1;
        }
        std::array<double,9> oldTimes{},newTimes{};
        for(unsigned i=0;i<9;++i) {
            if(i%2) {
                newTimes[i]=timeEncoder(current,8);
                oldTimes[i]=timeEncoder(prior,8);
            } else {
                oldTimes[i]=timeEncoder(prior,8);
                newTimes[i]=timeEncoder(current,8);
            }
        }
        std::sort(oldTimes.begin(),oldTimes.end());
        std::sort(newTimes.begin(),newTimes.end());
        std::printf("mode=%d prior_us=%.1f current_us=%.1f speedup=%.3fx\n",
                    mode,oldTimes[4],newTimes[4],oldTimes[4]/newTimes[4]);
    }
    return 0;
}
