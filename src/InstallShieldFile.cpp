#include "eastwood/InstallShieldFile.h"

#include <algorithm>
#include <array>
#include <exception>
#include <limits>
#include <mutex>
#include <span>
#include <stdexcept>
#include <utility>

#include "eastwood/Exception.h"

extern "C" {
#define blast eastwood_blast
#include "vendor/blast/blast.h"
#undef blast
}

namespace eastwood {
namespace {

constexpr uint64_t dataStart = 255;

[[noreturn]] void archiveError(const char* message)
{
    throw Exception(LOG_ERROR, "InstallShieldFile", message);
}

uint16_t word(std::span<const uint8_t> data, std::size_t offset)
{
    return static_cast<uint16_t>(data[offset] | (uint16_t{data[offset + 1]} << 8));
}

uint32_t dword(std::span<const uint8_t> data, std::size_t offset)
{
    return uint32_t{word(data, offset)} | (uint32_t{word(data, offset + 2)} << 16);
}

void readAt(std::istream& stream, uint64_t offset, std::span<uint8_t> bytes)
{
    if (offset > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max()) ||
        bytes.size() > static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max()) ||
        !stream.seekg(static_cast<std::streamoff>(offset)) ||
        !stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        archiveError("Unable to read InstallShield 3 archive data");
}

std::string memberName(std::span<const uint8_t> bytes, bool directory)
{
    std::string name(bytes.begin(), bytes.end());
    if (directory)
        std::ranges::replace(name, '\\', '/');
    if (!std::ranges::all_of(name, [](unsigned char c) {
            return c >= 0x20 && c <= 0x7e && c != ':' && c != '\\';
        }) || (!directory && (name.empty() || name.find('/') != std::string::npos)))
        archiveError("Unsupported InstallShield 3 member name");
    if (!name.empty()) {
        const std::string_view full(name);
        std::size_t start = 0;
        for (;;) {
            const auto end = full.find('/', start);
            const auto piece = full.substr(start, end == full.npos ? full.npos : end - start);
            if (piece.empty() || piece == "." || piece == "..")
                archiveError("Invalid InstallShield 3 member path");
            if (end == full.npos)
                break;
            start = end + 1;
        }
    }
    return name;
}

struct Output {
    std::vector<uint8_t> bytes;
    std::size_t limit;
    std::exception_ptr error;
};

} // namespace

InstallShieldFile::InstallShieldFile(const std::filesystem::path& path)
    : _stream(path, std::ios::binary)
{
    if (!_stream)
        archiveError("Unable to open InstallShield 3 archive");
    _stream.seekg(0, std::ios::end);
    const auto end = _stream.tellg();
    if (end < static_cast<std::streamoff>(dataStart))
        archiveError("Incomplete InstallShield 3 header");
    std::array<uint8_t, 59> header;
    readAt(_stream, 0, header);
    if (dword(header, 0) != 0x8c655d13 || dword(header, 4) != 0x0002013a)
        archiveError("Not an InstallShield 3 archive");
    if (word(header, 10))
        archiveError("Multi-volume InstallShield 3 archives are unsupported");
    const auto fileCount = word(header, 12);
    const uint64_t archiveBytes = dword(header, 18);
    const uint64_t toc = dword(header, 41);
    const auto dirCount = word(header, 49);
    if (toc < dataStart || toc > archiveBytes || archiveBytes > static_cast<uint64_t>(end))
        archiveError("Invalid InstallShield 3 directory location");

    uint64_t pos = toc;
    const auto record = [&](std::span<uint8_t> fixed, std::size_t lengthAt) {
        if (fixed.size() > archiveBytes - pos)
            archiveError("Incomplete InstallShield 3 directory record");
        readAt(_stream, pos, fixed);
        const auto length = word(fixed, lengthAt);
        if (length < fixed.size() || length > archiveBytes - pos)
            archiveError("Invalid InstallShield 3 record size");
        const auto nameAt = pos + fixed.size();
        pos += length;
        return std::pair{nameAt, length};
    };
    const auto nameAt = [&](uint64_t offset, std::size_t length, bool dir) {
        std::vector<uint8_t> data(length);
        if (length)
            readAt(_stream, offset, data);
        return memberName(data, dir);
    };

    std::vector<std::pair<uint16_t, std::string>> directories;
    uint32_t counted = 0;
    for (unsigned i = 0; i < dirCount; ++i) {
        std::array<uint8_t, 6> fixed;
        const auto [offset, length] = record(fixed, 2);
        const auto count = word(fixed, 0);
        const auto characters = word(fixed, 4);
        counted += count;
        if (counted > fileCount || characters > length - fixed.size())
            archiveError("Invalid InstallShield 3 directory");
        directories.emplace_back(count, nameAt(offset, characters, true));
    }
    if (counted != fileCount)
        archiveError("InstallShield 3 file count does not match its directory");
    for (const auto& [count, prefix] : directories) {
        for (unsigned i = 0; i < count; ++i) {
            std::array<uint8_t, 30> fixed;
            const auto [offset, length] = record(fixed, 23);
            if (fixed[29] > length - fixed.size())
                archiveError("Incomplete InstallShield 3 file name");
            if (fixed[26] || fixed[0] > 1 || fixed[28] > 1)
                archiveError("Split InstallShield 3 files are unsupported");
            const Entry entry{dword(fixed, 11), dword(fixed, 7), dword(fixed, 3),
                              (fixed[25] & 16) != 0};
            if (entry.offset < dataStart || entry.offset > toc || entry.packed > toc - entry.offset ||
                (entry.stored && entry.packed != entry.unpacked) || (!entry.stored && !entry.packed))
                archiveError("Invalid InstallShield 3 member range or size");
            auto name = nameAt(offset, fixed[29], false);
            if (!prefix.empty())
                name = prefix + '/' + name;
            if (!_members.emplace(std::move(name), entry).second)
                archiveError("Duplicate InstallShield 3 member name");
        }
    }
}

std::vector<std::string> InstallShieldFile::names() const
{
    std::vector<std::string> result;
    result.reserve(_members.size());
    for (const auto& [name, _] : _members)
        result.push_back(name);
    return result;
}

std::vector<uint8_t> InstallShieldFile::read(std::string_view path)
{
    const auto it = _members.find(path);
    if (it == _members.end())
        throw std::out_of_range("InstallShield 3 member not found");
    const auto entry = it->second;
    std::vector<uint8_t> packed(entry.packed);
    if (!packed.empty())
        readAt(_stream, entry.offset, packed);
    if (entry.stored)
        return packed;

    Output out{{}, entry.unpacked, {}};
    unsigned left = entry.packed;
    auto* start = packed.data();
    const auto sink = +[](void* state, unsigned char* data, unsigned length) noexcept {
        auto& output = *static_cast<Output*>(state);
        if (length > output.limit - output.bytes.size())
            return 1;
        try {
            output.bytes.insert(output.bytes.end(), data, data + length);
            return 0;
        } catch (...) {
            output.error = std::current_exception();
            return 1;
        }
    };
    const auto eof = +[](void*, unsigned char**) -> unsigned { return 0; };
    int status;
    {
        // The upstream implementation lazily initializes shared decode tables.
        static std::mutex blastMutex;
        const std::lock_guard lock(blastMutex);
        status = eastwood_blast(eof, nullptr, sink, &out, &left, &start);
    }
    if (out.error)
        std::rethrow_exception(out.error);
    if (status || out.bytes.size() != entry.unpacked)
        archiveError("Invalid InstallShield 3 compressed member");
    return std::move(out.bytes);
}

} // namespace eastwood
