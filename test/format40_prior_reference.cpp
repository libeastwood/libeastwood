#include <eastwood/GraphicsCompression.h>
#include "../src/GraphicsScanKernels.h"
#include <algorithm>
#include <stdexcept>
namespace eastwood {
std::vector<uint8_t> encodeFormat40Prior(std::span<const uint8_t> previous,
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

}
