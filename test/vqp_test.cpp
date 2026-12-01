#include <eastwood/VqpFile.h>

#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

bool matchesFileTables()
{
    std::string packed("\x02\0\0\0", 4);
    for (unsigned table = 0; table < 2; ++table)
        for (unsigned first = 0; first < 256; ++first)
            for (unsigned second = 0; second <= first; ++second)
                packed.push_back(static_cast<char>((first * 13 + second * 7 + table) % 256));
    std::istringstream input(packed, std::ios::binary);
    const eastwood::VqpFile indexed(input);
    if (indexed.size() != 2)
        return false;
    for (unsigned first = 0; first < 256; ++first) {
        for (unsigned second = 0; second < 256; ++second) {
            const auto expected = (std::max(first, second) * 13 + std::min(first, second) * 7 + 1) % 256;
            if (indexed.getAverage(first, second, 1) != expected)
                return false;
        }
    }

    std::string raw;
    for (unsigned first = 0; first < 256; ++first)
        for (unsigned second = 0; second < 256; ++second)
            raw.push_back(static_cast<char>((3 * first + 5 * second) % 256));
    std::istringstream rawInput(raw, std::ios::binary);
    const eastwood::VqpFile full(rawInput);
    if (full.size() != 1 || full.getAverage(3, 5) != 34 || full.getAverage(5, 3) != 30)
        return false;
    try {
        (void)full.getAverage(0, 0, 1);
    } catch (const std::out_of_range&) {
        return true;
    }
    return false;
}

bool matchesGeneratedPalette()
{
    eastwood::Palette palette;
    for (unsigned i = 0; i < 256; ++i) {
        const auto value = static_cast<uint8_t>(i);
        palette[i] = {value, value, value, 0};
    }
    const eastwood::VqpFile generated(palette);
    return generated.size() == 1 && generated.getAverage(255, 0) == 127 &&
           generated.getAverage(9, 200) == 104 && generated.getAverage(200, 9) == 104 &&
           generated.getAverage(51, 51) == 51;
}

} // namespace

int main()
{
    if (!matchesFileTables() || !matchesGeneratedPalette()) {
        std::cerr << "Unexpected VQP table data\n";
        return 1;
    }
}
