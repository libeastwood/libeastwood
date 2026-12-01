#include "eastwood/GraphicsCompression.h"

#include <algorithm>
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

    // The terminator leaves an unchanged suffix intact.
    std::size_t end = next.size();
    while (end && previous[end - 1] == next[end - 1])
        --end;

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
            do {
                ++pos;
            } while (pos < end && pos - first < maxSkip && mask(pos) == 0);
            const auto count = pos - first;
            if (count <= shortCount)
                encoded.push_back(static_cast<uint8_t>(0x80 | count));
            else
                extendedCommand(count);
        } else if (startsRepeat(pos)) {
            pos += minRepeat;
            while (pos < end && pos - first < maxRun && mask(pos) == value)
                ++pos;
            const auto count = pos - first;
            if (count <= 0xff) {
                encoded.push_back(0);
                encoded.push_back(static_cast<uint8_t>(count));
            } else {
                extendedCommand(0xc000 | count);
            }
            encoded.push_back(value);
        } else {
            do {
                ++pos;
            } while (pos < end && pos - first < maxRun && mask(pos) && !startsRepeat(pos));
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

std::vector<uint8_t> encodeFormat80(std::span<const uint8_t> bytes)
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

} // namespace eastwood
