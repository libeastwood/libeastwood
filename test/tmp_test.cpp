#include <eastwood/TmpFile.h>

#include <algorithm>
#include <array>
#include <sstream>
#include <string>

int main()
{
    // One blank tile; detailed pixel and placement tests run through Python.
    constexpr std::array<uint8_t, 36> source{
        24, 0, 24, 0, 1, 0, 0, 0, 36, 0, 0, 0, 32, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 33, 0, 0, 0, 32, 0, 0, 0, 0xff, 0, 0, 0,
    };
    std::istringstream input(std::string(reinterpret_cast<const char*>(source.data()), source.size()),
                             std::ios::binary);
    const eastwood::TmpFile tmp(input);
    const auto atlas = tmp.getSurface(eastwood::Palette{});
    return (tmp.size() == 1 && atlas.width() == 24 && atlas.height() == 24 &&
            std::ranges::all_of(atlas.pixels(), [](auto pixel) { return pixel == 0; })) ? 0 : 1;
}
