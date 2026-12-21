// Preserve the original LCW encoder from f406492 for exact stream comparisons.
#include <eastwood/GraphicsCompression.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>

namespace eastwood {

namespace {

std::vector<uint8_t> encodeFormat80Literal(std::span<const uint8_t> bytes)
{
    constexpr std::size_t minimumRun = 4;
    constexpr std::size_t maximumRun = 65535;
    constexpr std::size_t maximumLiteral = 63;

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
            while (pos < limit && bytes[pos] == value)
                ++pos;
            const auto count = pos - start;
            encoded.push_back(0xfe);
            encoded.push_back(static_cast<uint8_t>(count & 0xff));
            encoded.push_back(static_cast<uint8_t>(count >> 8));
            encoded.push_back(value);
        } else {
            do {
                ++pos;
            } while (pos - start < maximumLiteral && pos < bytes.size() && !startsRun(pos));
            const auto literals = bytes.subspan(start, pos - start);
            encoded.push_back(static_cast<uint8_t>(0x80 | literals.size()));
            encoded.insert(encoded.end(), literals.begin(), literals.end());
        }
    }
    encoded.push_back(0x80);
    return encoded;
}

} // namespace

std::vector<uint8_t> encodeFormat80Reference(std::span<const uint8_t> bytes)
{
    constexpr std::size_t maxWord = 65535;
    constexpr std::size_t maxDistance = 4095;
    constexpr std::size_t maxLiteral = 63;
    constexpr std::size_t missing = std::numeric_limits<std::size_t>::max();
    constexpr std::size_t historySize = maxDistance + 1;

    auto baseline = encodeFormat80Literal(bytes);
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
            while (length < maxLength && bytes[pos + length] == bytes[pos])
                ++length;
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
                if (matchLimit < 3 || prefix(candidate) != key)
                    return;
                std::size_t match = 3;
                const auto* target = bytes.data() + pos;
                const auto* source = bytes.data() + candidate;
                // Long matches are common on repeated graphic rows. Fixed-size
                // comparisons let the compiler use wide loads without overread.
                constexpr std::size_t block = 16;
                while (matchLimit - match >= block &&
                       std::memcmp(source + match, target + match, block) == 0)
                    match += block;
                while (match < matchLimit && source[match] == target[match])
                    ++match;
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
            for (unsigned steps = 0; steps < 16 && candidate != missing &&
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
        // Short probes already calculated this slot.
        if (indexedSlot != missing)
            index(pos++, indexedSlot);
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
