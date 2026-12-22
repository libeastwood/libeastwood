#include "eastwood/XmidiOpl.h"

#include <algorithm>
#include <stdexcept>

namespace eastwood {
namespace {

constexpr std::size_t registerCount = OplPatch{}.registers.size();

OplPatch readRegisters(std::span<const uint8_t, registerCount> data)
{
    OplPatch patch;
    std::copy(data.begin(), data.end(), patch.registers.begin());
    return patch;
}

OplPatchSettings readSettings(std::span<const uint8_t> record)
{
    OplPatchSettings settings;
    if (record.size() > 11) settings.voice = record[11];
    if (record.size() > 12) settings.transpose = static_cast<int8_t>(record[12]);
    if (settings.voice) {
        if (record.size() <= 13) throw std::invalid_argument("Missing OPL percussion pitch");
        settings.pitch = record[13];
    }
    settings.validate();
    return settings;
}

} // namespace

void OplPatchSettings::validate() const
{
    if (voice && (voice < 6 || voice > 10))
        throw std::invalid_argument("OPL percussion voice must be 0 or 6 to 10");
    if (voice && pitch > 127)
        throw std::invalid_argument("OPL percussion pitch must be between 0 and 127");
}

std::array<OplPatch, 128> readOplIbk(std::span<const uint8_t> data)
{
    constexpr std::array<uint8_t, 4> tag{'I', 'B', 'K', 0x1a};
    constexpr std::size_t recordSize = 16, nameSize = 9;
    std::array<OplPatch, 128> patches;
    if (data.size() != tag.size() + patches.size() * (recordSize + nameSize)
        || !std::equal(tag.begin(), tag.end(), data.begin()))
        throw std::invalid_argument("Expected a 3204-byte IBK instrument bank");

    for (std::size_t i = 0; i < patches.size(); ++i) {
        const auto record = data.subspan(tag.size() + i * recordSize, recordSize);
        patches[i] = readRegisters(record.first<registerCount>());
    }
    return patches;
}

OplPatch readOplSbi(std::span<const uint8_t> data)
{
    constexpr std::array<uint8_t, 4> tag{'S', 'B', 'I', 0x1a};
    constexpr auto headerSize = tag.size() + 32;
    // Some writers omit part or all of the five trailing padding bytes.
    if (data.size() < headerSize + registerCount || data.size() > headerSize + 16
        || !std::equal(tag.begin(), tag.end(), data.begin()))
        throw std::invalid_argument("Expected a 47 to 52-byte SBI instrument");
    return readRegisters(data.subspan<headerSize, registerCount>());
}

std::array<OplPatch, 128> readOplIbk(
    std::span<const uint8_t> data, std::array<OplPatchSettings, 128>& settings)
{
    const auto patches = readOplIbk(data);
    std::array<OplPatchSettings, 128> decoded;
    for (std::size_t i = 0; i < decoded.size(); ++i)
        decoded[i] = readSettings(data.subspan(4 + 16 * i, 16));
    settings = decoded;
    return patches;
}

OplPatch readOplSbi(std::span<const uint8_t> data, OplPatchSettings& settings)
{
    const auto patch = readOplSbi(data);
    settings = readSettings(data.subspan(36));
    return patch;
}

OplPatch readOplAdl(std::span<const uint8_t> data, std::size_t instrument,
                    std::size_t tableEntries)
{
    if (tableEntries != 150 && tableEntries != 250 && tableEntries != 500)
        throw std::invalid_argument("ADL table size must be 150, 250 or 500");
    if (instrument >= tableEntries)
        throw std::invalid_argument("ADL instrument index out of range");

    // All pointers are relative to the end of the primary track index.
    // A table of track offsets precedes the instrument offsets.
    const std::size_t indexSize = tableEntries == 500 ? 500 : 120;
    const auto tablesSize = 4 * tableEntries;
    if (data.size() < indexSize + tablesSize)
        throw std::invalid_argument("Truncated ADL pointer tables");
    const auto sound = data.subspan(indexSize);
    const auto entry = 2 * (tableEntries + instrument);
    const std::size_t offset = sound[entry] | (sound[entry + 1] << 8);
    if (offset == 0xffff || offset < tablesSize || offset + registerCount > sound.size())
        throw std::invalid_argument("Missing or invalid ADL instrument");

    // AdlibDriver::setupInstrument reads C0 and the E0 pair before levels.
    const auto r = sound.subspan(offset, registerCount);
    return OplPatch{{r[0], r[1], r[5], r[6], r[7], r[8], r[9], r[10], r[3], r[4], r[2]}};
}

} // namespace eastwood
