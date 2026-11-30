#include <eastwood/Exception.h>
#include <eastwood/MapFile.h>

#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

void appendWord(std::string &bytes, uint16_t word)
{
    bytes.push_back(static_cast<char>(word & 0xff));
    bytes.push_back(static_cast<char>(word >> 8));
}

bool checkLargeRow()
{
    // Cross a block boundary in the offset table and in the final row.
    // The last row ends at EOF beyond the reach of a 16-bit table entry.
    constexpr uint16_t rows = 4101;
    constexpr std::size_t count = 66003;
    std::string bytes;
    for (uint16_t i = 0; i < rows - 1; ++i)
        appendWord(bytes, rows);
    appendWord(bytes, rows + 3);
    for (uint16_t word : {0, 0x1234, 0xffff})
        appendWord(bytes, word);
    const auto tile = [](std::size_t i) { return static_cast<uint16_t>(i * 257 + 0x9ac3); };
    for (std::size_t i = 0; i < count; ++i)
        appendWord(bytes, tile(i));
    std::istringstream input(bytes, std::ios::binary);
    const eastwood::MapFile map(input);
    if (map.size() != rows || !map[0].empty() || !map[rows - 3].empty() ||
        map[rows - 2] != std::vector<uint16_t>{0, 0x1234, 0xffff} ||
        map[rows - 1].size() != count)
        return false;
    for (std::size_t i = 0; i < count; ++i)
        if (map[rows - 1][i] != tile(i))
            return false;
    return input.tellg() == static_cast<std::streamoff>(bytes.size());
}

} // namespace

int main()
{
    if (!checkLargeRow()) {
        std::cerr << "Unexpected MAP row at a block boundary\n";
        return 1;
    }
    // Three rows. The offset table is measured from the start of the MAP,
    // in words, and rows two and three share a boundary (row two is empty).
    const std::string prefix = "archive prefix";
    std::string bytes = prefix;
    for (uint16_t word : {3, 5, 5, 0, 0x1234, 0xff, 0xabcd})
        appendWord(bytes, word);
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
