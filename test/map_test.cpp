#include <eastwood/Exception.h>
#include <eastwood/MapFile.h>

#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

int main()
{
    // Three rows. The offset table is measured from the start of the MAP,
    // in words, and rows two and three share a boundary (row two is empty).
    const std::string prefix = "archive prefix";
    std::string bytes = prefix;
    for (uint16_t word : {3, 5, 5, 0, 0x1234, 0xff, 0xabcd}) {
        bytes.push_back(static_cast<char>(word & 0xff));
        bytes.push_back(static_cast<char>(word >> 8));
    }
    std::istringstream input(bytes, std::ios::binary);
    input.seekg(static_cast<std::streamoff>(prefix.size()));
    const eastwood::MapFile map(input);
    if (map.size() != 3 ||
        map[0] != std::vector<uint16_t>{0, 0x1234} ||
        !map[1].empty() ||
        map[2] != std::vector<uint16_t>{0xff, 0xabcd}) {
        std::cerr << "Unexpected MAP rows or tile indices\n";
        return 1;
    }

    // Interrupt an otherwise valid copy halfway through its final word.
    bytes.pop_back();
    std::istringstream shortened(bytes, std::ios::binary);
    shortened.seekg(static_cast<std::streamoff>(prefix.size()));
    try {
        const eastwood::MapFile incomplete(shortened);
    } catch (const eastwood::Exception& error) {
        if (error.getLocation() == "MapFile" &&
            error.getMessage().starts_with("MAP requires complete 16-bit words"))
            return 0;
        std::cerr << "Unexpected MAP read diagnostic: " << error.getMessage().c_str() << '\n';
        return 1;
    }
    std::cerr << "An incomplete MAP word was accepted\n";
    return 1;
}
