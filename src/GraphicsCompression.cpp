#include "eastwood/GraphicsCompression.h"

#include <algorithm>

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
