#include "eastwood/GraphicsCompression.h"
#include "GraphicsScanKernels.h"
#include "Format80RunKernels.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace eastwood {

std::vector<uint8_t> encodeFormat2(std::span<const uint8_t> pixels)
{
    std::vector<uint8_t> encoded;
    encoded.reserve(pixels.size());
    for (std::size_t pos = 0; pos < pixels.size();) {
        const auto pixel = pixels[pos++];
        encoded.push_back(pixel);
        if (pixel != 0)
            continue;

        unsigned count = 1;
        while (count < 255 && pos < pixels.size() && pixels[pos] == 0) {
            ++count;
            ++pos;
        }
        encoded.push_back(static_cast<uint8_t>(count));
    }
    return encoded;
}

std::vector<uint8_t> encodeFormat40(std::span<const uint8_t> previous,
                                    std::span<const uint8_t> next)
{
    if (previous.size() != next.size())
        throw std::invalid_argument("Format40 requires equally sized frames");

    // The terminator leaves an unchanged suffix intact. The scanner returns
    // exactly the same byte position as the former scalar loop.
    const auto backend = graphics_scan::selectedBackend();
    const std::size_t end = graphics_scan::differingPrefix(
        previous.data(), next.data(), next.size(), backend);

    constexpr std::size_t shortCount = 0x7f;
    constexpr std::size_t maxSkip = 0x7fff;
    constexpr std::size_t maxRun = 0x3fff;
    constexpr std::size_t minRepeat = 4;
    std::vector<uint8_t> encoded;
    const auto extendedCommand = [&](std::size_t word) {
        encoded.push_back(0x80);
        encoded.push_back(static_cast<uint8_t>(word & 0xff));
        encoded.push_back(static_cast<uint8_t>(word >> 8));
    };
    const auto mask = [&](std::size_t pos) {
        return static_cast<uint8_t>(previous[pos] ^ next[pos]);
    };
    const auto startsRepeat = [&](std::size_t pos) {
        return end - pos >= minRepeat && mask(pos) == mask(pos + 1) &&
               mask(pos) == mask(pos + 2) && mask(pos) == mask(pos + 3);
    };

    for (std::size_t pos = 0; pos < end;) {
        const auto first = pos;
        const auto value = mask(pos);
        if (value == 0) {
            pos += graphics_scan::xorPrefix(
                previous.data() + pos, next.data() + pos, 0,
                std::min(end - pos, maxSkip), backend);
            const auto count = pos - first;
            if (count <= shortCount)
                encoded.push_back(static_cast<uint8_t>(0x80 | count));
            else
                extendedCommand(count);
        } else if (startsRepeat(pos)) {
            pos += minRepeat;
            pos += graphics_scan::xorPrefix(
                previous.data() + pos, next.data() + pos, value,
                std::min(end - pos, maxRun - (pos - first)), backend);
            const auto count = pos - first;
            if (count <= 0xff) {
                encoded.push_back(0);
                encoded.push_back(static_cast<uint8_t>(count));
            } else {
                extendedCommand(0xc000 | count);
            }
            encoded.push_back(value);
        } else {
            ++pos; // The first literal byte was already classified.
            pos += graphics_scan::literalStop(
                previous.data() + pos, next.data() + pos,
                std::min(end - pos, maxRun - (pos - first)),
                end - pos, backend);
            const auto count = pos - first;
            if (count <= shortCount)
                encoded.push_back(static_cast<uint8_t>(count));
            else
                extendedCommand(0x8000 | count);
            for (std::size_t i = first; i < pos; ++i)
                encoded.push_back(mask(i));
        }
    }
    extendedCommand(0);
    return encoded;
}

namespace {

// Format80 reads from immutable input, so equal spans may overlap.
// Keep fixed-size comparisons for long matches on other architectures.
std::size_t matchPrefix(const uint8_t* a, const uint8_t* b, std::size_t count,
                         graphics_scan::Backend backend)
{
    if (backend != graphics_scan::Backend::scalar)
        return graphics_scan::xorPrefix(a, b, 0, count, backend);

    std::size_t n = 0;
    while (count - n >= 16 && std::memcmp(a + n, b + n, 16) == 0)
        n += 16;
    while (n < count && a[n] == b[n])
        ++n;
    return n;
}

std::vector<uint8_t> encodeFormat80Literal(std::span<const uint8_t> bytes,
                                           graphics_scan::Backend backend)
{
    constexpr std::size_t minimumRun = 4;
    constexpr std::size_t maximumRun = 65535;

    const auto startsRun = [&](std::size_t pos) {
        return bytes.size() - pos >= minimumRun &&
            bytes[pos] == bytes[pos + 1] && bytes[pos] == bytes[pos + 2] &&
            bytes[pos] == bytes[pos + 3];
    };

    std::vector<uint8_t> encoded;
    encoded.reserve(bytes.size());
    for (std::size_t pos = 0; pos < bytes.size();) {
        const auto start = pos;
        if (startsRun(pos)) {
            const auto value = bytes[pos];
            const auto limit = pos + std::min(maximumRun, bytes.size() - pos);
            pos += minimumRun;
            pos += format80::equalPrefix(
                bytes.data() + pos, limit - pos, value, backend);
            const auto count = pos - start;
            encoded.push_back(0xfe);
            encoded.push_back(static_cast<uint8_t>(count & 0xff));
            encoded.push_back(static_cast<uint8_t>(count >> 8));
            encoded.push_back(value);
        } else {
            pos += graphics_scan::literalLength(bytes.data() + pos, bytes.size() - pos, backend);
            const auto literals = bytes.subspan(start, pos - start);
            encoded.push_back(static_cast<uint8_t>(0x80 | literals.size()));
            encoded.insert(encoded.end(), literals.begin(), literals.end());
        }
    }
    encoded.push_back(0x80);
    return encoded;
}

} // namespace

std::vector<uint8_t> encodeFormat80(std::span<const uint8_t> bytes)
{
    constexpr std::size_t maxWord = 65535;
    constexpr std::size_t maxDistance = 4095;
    constexpr std::size_t maxLiteral = 63;
    constexpr std::size_t missing = std::numeric_limits<std::size_t>::max();
    constexpr std::size_t historySize = maxDistance + 1;
    constexpr unsigned maxProbes = 16;

    const auto backend = graphics_scan::selectedBackend();
    auto baseline = encodeFormat80Literal(bytes, backend);
    // A few bytes of potential savings do not justify a hash table.
    if (baseline.size() < 16)
        return baseline;

    const auto buckets = std::clamp(std::bit_ceil(std::min(bytes.size(), std::size_t{16384})),
                                    std::size_t{16}, std::size_t{16384});
    std::vector<std::size_t> head(buckets, missing);
    std::vector<std::size_t> oldest(buckets, missing);
    const auto history = std::bit_ceil(std::min(historySize, bytes.size()));
    std::vector<std::size_t> previous(history, missing);
    const auto historyMask = history - 1;
    const auto prefix = [&](std::size_t pos) {
        return (uint32_t{bytes[pos]} << 16) | (uint32_t{bytes[pos + 1]} << 8) | bytes[pos + 2];
    };
    const auto slot = [&](uint32_t key) {
        return ((key * 0x9e3779b1u) >> 16) & (buckets - 1);
    };
    const auto index = [&](std::size_t pos, std::size_t id) {
        previous[pos & historyMask] = head[id];
        head[id] = pos;
        if (oldest[id] == missing && pos <= maxWord)
            oldest[id] = pos;
    };

    std::vector<uint8_t> encoded;
    encoded.reserve(baseline.size());
    const auto word = [&](std::size_t value) {
        encoded.push_back(static_cast<uint8_t>(value & 0xff));
        encoded.push_back(static_cast<uint8_t>(value >> 8));
    };
    std::size_t literals = 0;
    const auto flush = [&](std::size_t end) {
        if (end != literals) {
            const auto block = bytes.subspan(literals, end - literals);
            encoded.push_back(static_cast<uint8_t>(0x80 | block.size()));
            encoded.insert(encoded.end(), block.begin(), block.end());
        }
        literals = end;
    };

    for (std::size_t pos = 0; pos < bytes.size();) {
        const auto maxLength = std::min(maxWord, bytes.size() - pos);
        std::size_t length = 1;
        std::size_t indexedSlot = missing;
        if (maxLength >= 4 && bytes[pos] == bytes[pos + 1] &&
            bytes[pos] == bytes[pos + 2] && bytes[pos] == bytes[pos + 3]) {
            length = 4;
            length += format80::equalPrefix(
                bytes.data() + pos + length, maxLength - length, bytes[pos], backend);
            flush(pos);
            encoded.push_back(0xfe);
            word(length);
            encoded.push_back(bytes[pos]);
        } else if (maxLength >= 3) {
            std::size_t offset = 0;
            std::size_t cost = 0;
            std::size_t saving = 0;
            const auto key = prefix(pos);
            indexedSlot = slot(key);
            const auto consider = [&](std::size_t candidate) {
                const auto distance = pos - candidate;
                const auto matchLimit = candidate <= maxWord ? maxLength :
                                        distance <= maxDistance ? std::min(maxLength, std::size_t{10}) : 0;
                // Check that a collision has the same three-byte prefix.
                // Hash collisions are frequent; test the source key first
                // before evaluating a savings bound for a candidate that
                // cannot match even the minimum three-byte prefix.
                if (matchLimit < 3 || prefix(candidate) != key)
                    return;
                // No candidate with this maximum match length can beat
                // the current byte savings. Short references save at most
                // min(10, limit)-2 bytes; absolute references save at most
                // min(64, limit)-3 or limit-5. The strict > tie policy
                // remains unchanged, as does hash-chain traversal.
                std::size_t upperSaving = 0;
                if (distance <= maxDistance)
                    upperSaving = std::min(matchLimit, std::size_t{10}) - 2;
                if (candidate <= maxWord) {
                    if (matchLimit >= 4)
                        upperSaving = std::max(upperSaving,
                            std::min(matchLimit, std::size_t{64}) - 3);
                    if (matchLimit > 64)
                        upperSaving = std::max(upperSaving, matchLimit - 5);
                }
                if (saving >= upperSaving)
                    return;
                const auto match = 3 + matchPrefix(
                    bytes.data() + candidate + 3, bytes.data() + pos + 3,
                    matchLimit - 3, backend);
                const auto offer = [&](std::size_t size, std::size_t commandBytes) {
                    if (size > commandBytes && size - commandBytes > saving) {
                        length = size;
                        offset = candidate;
                        cost = commandBytes;
                        saving = size - commandBytes;
                    }
                };
                if (distance <= maxDistance)
                    offer(std::min(match, std::size_t{10}), 2);
                if (candidate <= maxWord) {
                    offer(std::min(match, std::size_t{64}), 3);
                    if (match > 64)
                        offer(match, 5);
                }
            };
            const auto id = indexedSlot;
            auto candidate = head[id];
            // The ring has one entry per recent position. Do not follow a
            // link after that entry may have been overwritten.
            for (unsigned steps = 0; steps < maxProbes && candidate != missing &&
                                     pos - candidate <= maxDistance; ++steps) {
                consider(candidate);
                if (length == maxLength)
                    break;
                candidate = previous[candidate & historyMask];
            }
            if (oldest[id] != missing && pos - oldest[id] > maxDistance)
                consider(oldest[id]);

            if (cost) {
                flush(pos);
                if (cost == 2) {
                    const auto distance = pos - offset;
                    encoded.push_back(static_cast<uint8_t>(((length - 3) << 4) | (distance >> 8)));
                    encoded.push_back(static_cast<uint8_t>(distance & 0xff));
                } else {
                    encoded.push_back(cost == 3 ? static_cast<uint8_t>(0xc0 | (length - 3)) : 0xff);
                    if (cost == 5)
                        word(length);
                    word(offset);
                }
            }
        }
        const auto next = pos + length;
        // A command consumed the preceding bytes; otherwise buffer literals.
        if (length > 1)
            literals = next;
        else if (next - literals == maxLiteral)
            flush(next);
        // No subsequent command can use the dictionary after the final one.
        if (next == bytes.size())
            break;
        if (indexedSlot != missing) {
            index(pos++, indexedSlot);
        } else if (length >= 4) {
            // A fill has length-2 identical triples. Preserve the oldest
            // absolute candidate and the last maxProbes entries. Any earlier
            // triple is unreachable within the lookup budget, even when
            // this bucket also holds collisions. Index the two crossing
            // triples below, since they may have different keys.
            const auto id = slot(prefix(pos));
            index(pos++, id);
            if (length > maxProbes + 2)
                pos = next - maxProbes - 2;
            for (; pos < next - 2; ++pos)
                index(pos, id);
        }
        for (; pos < next; ++pos) {
            if (bytes.size() - pos >= 3)
                index(pos, slot(prefix(pos)));
        }
    }
    flush(bytes.size());
    encoded.push_back(0x80);
    if (encoded.size() < baseline.size())
        return encoded;
    return baseline;
}

} // namespace eastwood
