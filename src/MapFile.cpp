#include "eastwood/Exception.h"
#include "eastwood/MapFile.h"

namespace eastwood {

namespace {

uint16_t readWord(std::istream &stream)
{
    unsigned char bytes[2];
    if (!stream.read(reinterpret_cast<char *>(bytes), sizeof(bytes)))
        throw Exception(LOG_ERROR, "MapFile", "incomplete MAP word");
    return static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
}

}

MapFile::MapFile(std::istream &stream)
{
    const auto start = stream.tellg();
    stream.seekg(0, std::ios::end);
    const auto end = stream.tellg();
    if (start == std::streampos(-1) || end == std::streampos(-1) || end < start ||
        end - start < 2 || (end - start) % 2)
        throw Exception(LOG_ERROR, "MapFile", "MAP requires complete 16-bit words");
    stream.seekg(start);

    // Offsets count 16-bit words from the beginning of the MAP, so the
    // first word is both the first row offset and the number of table entries.
    const auto words = static_cast<std::size_t>((end - start) / 2);
    const std::size_t count = readWord(stream);
    if (!count || count > words)
        throw Exception(LOG_ERROR, "MapFile", "invalid MAP offset table size");

    std::vector<std::size_t> offsets;
    offsets.reserve(count + 1);
    offsets.push_back(count);
    for (std::size_t i = 1; i < count; ++i) {
        const auto offset = readWord(stream);
        if (offset < offsets.back() || offset > words)
            throw Exception(LOG_ERROR, "MapFile", "MAP offsets are out of order or outside the file");
        offsets.push_back(offset);
    }
    offsets.push_back(words);

    _tileSet.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        auto &row = _tileSet[i];
        row.resize(offsets[i + 1] - offsets[i]);
        for (auto &tile : row)
            tile = readWord(stream);
    }
}

MapFile::~MapFile() = default;

}
