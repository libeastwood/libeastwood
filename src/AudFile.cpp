#include "eastwood/AudFile.h"

#include <algorithm>
#include <array>
#include <istream>
#include <memory>

#include "eastwood/Exception.h"

namespace eastwood {

namespace {

uint16_t little16(const unsigned char* bytes)
{
    return static_cast<uint16_t>(bytes[0] | (uint16_t{bytes[1]} << 8));
}

uint32_t little32(const unsigned char* bytes)
{
    return uint32_t{little16(bytes)} | (uint32_t{little16(bytes + 2)} << 16);
}

template<std::size_t size>
void readRecord(std::istream& input, std::array<unsigned char, size>& bytes)
{
    if (!input.read(reinterpret_cast<char*>(bytes.data()), size))
        throw Exception(LOG_ERROR, "AudFile", "Incomplete AUD header or chunk");
}

struct ImaState {
    int predictor = 0;
    int index = 0;

    uint16_t next(unsigned code)
    {
        constexpr std::array steps{
            7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37,
            41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173,
            190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
            724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
            2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
            6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289,
            16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
        };
        constexpr int adjustments[]{-1, -1, -1, -1, 2, 4, 6, 8};
        const auto magnitude = static_cast<int>(code & 7);
        const auto delta = ((2 * magnitude + 1) * steps[index]) >> 3;
        predictor = std::clamp(predictor + ((code & 8) ? -delta : delta), -32768, 32767);
        index = std::clamp(index + adjustments[magnitude], 0, 88);
        return static_cast<uint16_t>(predictor);
    }
};

} // namespace

AudFile::AudFile(std::istream& input) : _frequency(0), _channels(0)
{
    std::array<unsigned char, 12> header;
    readRecord(input, header);
    _frequency = little16(header.data());
    auto remaining = little32(header.data() + 2);
    const auto decodedBytes = little32(header.data() + 6);
    const auto flags = header[10];
    _channels = (flags & 1) ? 2 : 1;
    if (header[11] != 99 || (flags & ~1u) != 2)
        throw Exception(LOG_ERROR, "AudFile", "Only 16-bit IMA ADPCM AUD is supported");
    if (!_frequency || !decodedBytes || uint64_t{decodedBytes} > uint64_t{remaining} * 4)
        throw Exception(LOG_ERROR, "AudFile", "Invalid AUD sample rate or size");

    // Keep one state per channel across chunks. A compressed byte holds
    // two consecutive samples of one channel, low nibble first.
    std::array<ImaState, 2> state;
    std::vector<uint8_t> packed;
    while (remaining) {
        std::array<unsigned char, 8> chunk;
        if (remaining < chunk.size())
            throw Exception(LOG_ERROR, "AudFile", "Incomplete AUD chunk header");
        readRecord(input, chunk);
        remaining -= chunk.size();
        const auto packedBytes = little16(chunk.data());
        const auto unpackedBytes = little16(chunk.data() + 2);
        if (little32(chunk.data() + 4) != 0x0000deaf || !packedBytes ||
            packedBytes > remaining || packedBytes % _channels ||
            unpackedBytes != 4u * packedBytes || unpackedBytes > decodedBytes - _pcm.size())
            throw Exception(LOG_ERROR, "AudFile", "Invalid AUD IMA chunk");
        packed.resize(packedBytes);
        if (!input.read(reinterpret_cast<char*>(packed.data()), packed.size()))
            throw Exception(LOG_ERROR, "AudFile", "Incomplete AUD IMA data");
        remaining -= packedBytes;
        for (std::size_t pos = 0; pos < packed.size(); pos += _channels) {
            for (unsigned shift : {0, 4}) {
                for (uint8_t channel = 0; channel < _channels; ++channel) {
                    const auto sample = state[channel].next((packed[pos + channel] >> shift) & 15);
                    _pcm.push_back(static_cast<uint8_t>(sample & 0xff));
                    _pcm.push_back(static_cast<uint8_t>(sample >> 8));
                }
            }
        }
    }
    if (_pcm.size() != decodedBytes)
        throw Exception(LOG_ERROR, "AudFile", "AUD decoded size does not match header");
}

Sound AudFile::getSound() const
{
    auto pcm = std::make_unique_for_overwrite<uint8_t[]>(_pcm.size());
    std::ranges::copy(_pcm, pcm.get());
    Sound result(static_cast<uint32_t>(_pcm.size()), pcm.get(), _channels, _frequency, FMT_S16LE);
    pcm.release();
    return result;
}

} // namespace eastwood
