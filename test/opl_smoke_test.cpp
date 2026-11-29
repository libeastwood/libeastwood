#include <eastwood/adl/emuopl.h>

#include <algorithm>
#include <array>

int main()
{
    eastwood::CEmuopl opl(44100, true, false);
    opl.init();

    // Play an ordinary two-operator note on the first OPL2 channel.
    opl.write(0x20, 0x01);
    opl.write(0x23, 0x01);
    opl.write(0x40, 0x20);
    opl.write(0x43, 0x00);
    opl.write(0x60, 0xf2);
    opl.write(0x63, 0xf2);
    opl.write(0x80, 0x77);
    opl.write(0x83, 0x77);
    opl.write(0xa0, 0x98);
    opl.write(0xb0, 0x31);

    std::array<short, 512> samples{};
    opl.update(samples.data(), samples.size());
    return std::any_of(samples.begin(), samples.end(), [](short sample) { return sample != 0; })
        ? 0 : 1;
}
