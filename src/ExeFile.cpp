#include <array>
#include <limits>
#include <string_view>

#include "eastwood/StdDef.h"
#include "eastwood/ExeFile.h"
#include "eastwood/Exception.h"

#define MAGIC1 0x5a4d
#define MAGIC2 0x4d5a

namespace eastwood {

ExeFile::ExeFile(std::istream &stream) :
    IStream(stream), _header(ExeHeader()), _relocations(0), _codeSegment(0)
{
    readHeader();
}

void ExeFile::readHeader()
{
    std::array<unsigned char, 28> bytes;
    if (!seekg(0, std::ios::beg) ||
        !read(reinterpret_cast<char*>(bytes.data()), bytes.size()))
        throw(Exception(LOG_ERROR, __FUNCTION__, "Incomplete EXE header"));

    const auto word = [&bytes](std::size_t offset) {
        return static_cast<uint16_t>(bytes[offset] | (uint16_t{bytes[offset + 1]} << 8));
    };
    _header = {word(0), word(2), word(4), word(6), word(8), word(10), word(12),
               word(14), word(16), word(18), word(20), word(22), word(24), word(26)};
    if (_header.signature != MAGIC1 && _header.signature != MAGIC2)
        throw(Exception(LOG_ERROR, __FUNCTION__, "Invalid signature"));

    if (!seekg(_header.relocTable, std::ios::beg))
        throw(Exception(LOG_ERROR, __FUNCTION__, "Could not seek to EXE relocation table"));
    _relocations.resize(_header.relocations);
    if (!_relocations.empty()) {
        std::vector<unsigned char> entries(4 * _relocations.size());
        if (!read(reinterpret_cast<char*>(entries.data()), static_cast<std::streamsize>(entries.size())))
            throw(Exception(LOG_ERROR, __FUNCTION__, "Incomplete EXE relocation table"));
        for (std::size_t index = 0; index < _relocations.size(); ++index) {
            const auto *entry = entries.data() + 4 * index;
            _relocations[index] = uint32_t{entry[0]} | (uint32_t{entry[1]} << 8) |
                                 (uint32_t{entry[2]} << 16) | (uint32_t{entry[3]} << 24);
        }
    }
    _codeSegment = uint32_t{_header.headerSize} << 4;
}

IStream& ExeFile::seekSegOff(uint32_t segoff)
{
    return seekSegOff(segoff >> 16, segoff & ((1<<16)-1));
}

IStream& ExeFile::seekSegOff(uint16_t seg, uint16_t off)
{
    seekg(_codeSegment + (seg<<4) + off);
    return *this;
}

namespace {

uint16_t findSegmentBytes(ExeFile &file, uint16_t segment, std::string_view needle)
{
    constexpr auto noMatch = std::numeric_limits<uint16_t>::max();
    if (needle.empty() || needle.size() > noMatch || !file.seekSegOff(segment, 0))
        return noMatch;

    // Keep 0xffff reserved as the not-found sentinel, as before.
    std::array<char, noMatch> buffer;
    file.read(buffer.data(), buffer.size());
    const auto size = static_cast<std::size_t>(file.gcount());
    if (file.bad() || (file.fail() && !file.eof()))
        return noMatch;
    if (file.eof())
        file.clear(); // A short last segment is normal; allow the next seek.

    const auto found = std::string_view(buffer.data(), size).find(needle);
    return found == std::string_view::npos ? noMatch : static_cast<uint16_t>(found);
}

} // namespace

uint16_t ExeFile::findOff(uint16_t seg, std::string str)
{
    return findSegmentBytes(*this, seg, str);
}

uint16_t ExeFile::findOff(uint16_t seg, std::vector<uint8_t> &data)
{
    if (data.empty())
        return std::numeric_limits<uint16_t>::max();
    return findSegmentBytes(*this, seg, {reinterpret_cast<const char*>(data.data()), data.size()});
}

}
