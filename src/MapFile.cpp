#include <algorithm>
#include <bit>
#include <span>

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

void readWords(std::istream &stream, std::span<uint16_t> words)
{
    if constexpr (std::endian::native == std::endian::little ||
                  std::endian::native == std::endian::big) {
        while (!words.empty()) {
            constexpr std::size_t blockWords = 4096;
            auto block = words.first(std::min(words.size(), blockWords));
            auto bytes = std::as_writable_bytes(block);
            if (!stream.read(reinterpret_cast<char *>(bytes.data()),
                             static_cast<std::streamsize>(bytes.size())))
                throw Exception(LOG_ERROR, "MapFile", "incomplete MAP word");
            if constexpr (std::endian::native == std::endian::big)
                for (auto &word : block)
                    word = std::byteswap(word);
            words = words.subspan(block.size());
        }
    } else {
        for (auto &word : words)
            word = readWord(stream);
    }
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

    std::vector<uint16_t> offsets(count);
    offsets.front() = static_cast<uint16_t>(count);
    readWords(stream, std::span(offsets).subspan(1));
    for (std::size_t i = 1; i < count; ++i)
        if (offsets[i] < offsets[i - 1] || offsets[i] > words)
            throw Exception(LOG_ERROR, "MapFile", "MAP offsets are out of order or outside the file");

    _tileSet.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        auto &row = _tileSet[i];
        const auto rowEnd = i + 1 < count ? offsets[i + 1] : words;
        row.resize(rowEnd - offsets[i]);
        readWords(stream, row);
    }
}

MapFile::~MapFile() = default;

}
