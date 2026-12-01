#include "eastwood/IsoFile.h"

#include <algorithm>
#include <array>
#include <limits>
#include <set>
#include <span>
#include <stdexcept>
#include <utility>

#include "eastwood/Exception.h"

namespace eastwood {
namespace {

constexpr uint64_t sector = 2048;

[[noreturn]] void isoError(const char* message)
{
    throw Exception(LOG_ERROR, "IsoFile", message);
}

uint32_t both(std::span<const uint8_t> bytes)
{
    uint32_t little = 0, big = 0;
    const auto width = bytes.size() / 2;
    for (std::size_t i = 0; i < width; ++i) {
        little |= uint32_t{bytes[i]} << (8 * i);
        big = (big << 8) | bytes[width + i];
    }
    if (little != big)
        isoError("Inconsistent ISO 9660 numeric field");
    return little;
}

void readAt(std::istream& stream, uint64_t offset, std::span<uint8_t> bytes)
{
    if (!stream.seekg(static_cast<std::streamoff>(offset)) ||
        !stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        isoError("Incomplete ISO 9660 image");
}

std::string identifier(std::span<const uint8_t> record, bool directory)
{
    std::string name(record.begin() + 33, record.begin() + 33 + record[32]);
    if (!directory && name.ends_with(";1"))
        name.resize(name.size() - 2);
    if (!directory && name.ends_with('.'))
        name.pop_back();
    if (name.empty() || name == "." || name == ".." ||
        !std::ranges::all_of(name, [](unsigned char c) {
            return c >= 0x20 && c <= 0x7e && c != '/' && c != '\\';
        }))
        isoError("Unsupported ISO 9660 identifier");
    return name;
}

} // namespace

IsoFile::IsoFile(const std::filesystem::path& path) : _stream(path, std::ios::binary)
{
    if (!_stream)
        isoError("Unable to open ISO 9660 image");
    _stream.seekg(0, std::ios::end);
    const auto end = _stream.tellg();
    if (end < static_cast<std::streamoff>(18 * sector))
        isoError("Incomplete ISO 9660 image");
    const auto actualBytes = static_cast<uint64_t>(end);
    uint64_t volumeBytes = 0;

    const auto extent = [&](std::span<const uint8_t> record) {
        const auto block = uint64_t{both(record.subspan(2, 8))} + record[1];
        const auto size = both(record.subspan(10, 8));
        const auto offset = block * sector;
        if (offset > volumeBytes || size > volumeBytes - offset)
            isoError("ISO 9660 extent is outside the volume");
        if (record[26] || record[27] || (record[25] & 0x80) ||
            both(record.subspan(28, 4)) != 1)
            isoError("Interleaved, multi-volume or multi-extent ISO 9660 records are unsupported");
        return Extent{offset, size};
    };

    Extent root{};
    std::array<uint8_t, sector> bytes;
    bool terminated = false;
    for (uint64_t offset = 16 * sector; offset + sector <= (volumeBytes ? volumeBytes : actualBytes); offset += sector) {
        readAt(_stream, offset, bytes);
        if (!std::ranges::equal(std::span(bytes).subspan(1, 5), std::string_view("CD001")) || bytes[6] != 1)
            isoError("Invalid ISO 9660 volume descriptor");
        if (bytes[0] == 255) {
            terminated = true;
            break;
        }
        if (bytes[0] != 1 || volumeBytes)
            continue;
        const auto data = std::span(bytes);
        volumeBytes = uint64_t{both(data.subspan(80, 8))} * sector;
        if (volumeBytes < 18 * sector || volumeBytes > actualBytes ||
            both(data.subspan(128, 4)) != sector || both(data.subspan(120, 4)) != 1 ||
            both(data.subspan(124, 4)) != 1)
            isoError("Unsupported ISO 9660 volume size or layout");
        const auto record = data.subspan(156, 34);
        if (record[0] != 34 || !(record[25] & 2) || record[32] != 1 || record[33] != 0)
            isoError("Invalid ISO 9660 root directory");
        root = extent(record);
    }
    if (!root.size || !terminated)
        isoError("Missing ISO 9660 root or descriptor terminator");

    struct Directory { Extent extent; std::string path; };
    std::vector<Directory> pending{{root, {}}};
    std::set<uint64_t> visited{root.offset};
    while (!pending.empty()) {
        auto directory = std::move(pending.back());
        pending.pop_back();
        for (uint64_t pos = 0; pos < directory.extent.size; pos += sector) {
            const auto count = std::min<uint64_t>(sector, directory.extent.size - pos);
            const auto data = std::span(bytes).first(static_cast<std::size_t>(count));
            readAt(_stream, directory.extent.offset + pos, data);
            for (std::size_t cursor = 0; cursor < data.size() && data[cursor];) {
                const auto length = data[cursor];
                if (length < 34 || length > data.size() - cursor)
                    isoError("Invalid ISO 9660 directory record length");
                const auto record = data.subspan(cursor, length);
                cursor += length;
                if (!record[32] || record[32] > length - 33)
                    isoError("Incomplete ISO 9660 identifier");
                if (record[32] == 1 && record[33] <= 1)
                    continue; // Self and parent directory records.
                if (record[25] & 4)
                    continue; // Associated files are not regular file members.
                const bool isDirectory = (record[25] & 2) != 0;
                const auto item = extent(record);
                auto name = directory.path + identifier(record, isDirectory);
                if (isDirectory) {
                    if (!item.size || name.size() > 4096 || !visited.insert(item.offset).second)
                        isoError("Invalid or repeated ISO 9660 directory");
                    pending.push_back({item, std::move(name) + '/'});
                } else if (!_members.emplace(std::move(name), item).second) {
                    isoError("Duplicate ISO 9660 member name");
                }
            }
        }
    }
}

std::vector<std::string> IsoFile::names() const
{
    std::vector<std::string> result;
    result.reserve(_members.size());
    for (const auto& [name, _] : _members)
        result.push_back(name);
    return result;
}

std::vector<uint8_t> IsoFile::read(std::string_view path)
{
    const auto it = _members.find(path);
    if (it == _members.end())
        throw std::out_of_range("ISO 9660 member not found");
    const auto [offset, size] = it->second;
    if (size > static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max()))
        isoError("ISO 9660 member is too large to read");
    std::vector<uint8_t> result(size);
    if (!result.empty())
        readAt(_stream, offset, result);
    return result;
}

} // namespace eastwood
