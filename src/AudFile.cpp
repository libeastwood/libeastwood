#include "eastwood/AudFile.h"
#include "AudKernels.h"

#include <algorithm>
#include <array>
#include <istream>
#include <memory>
#include <span>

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

// SND1 starts each chunk at PCM midpoint; equal lengths mean raw PCM.
void decodeSnd1(std::span<const uint8_t> input, std::span<uint8_t> output)
{
    if (input.size() == output.size()) {
        std::ranges::copy(input, output.begin());
        return;
    }

    int sample = 128;
    const auto emitDelta = [&](int delta, uint8_t& dest) {
        sample = std::clamp(sample + delta, 0, 255);
        dest = static_cast<uint8_t>(sample);
    };
    while (!input.empty() && !output.empty()) {
        const auto command = input.front();
        input = input.subspan(1);
        const unsigned mode = command >> 6;
        const unsigned count = (command & 0x3f) + 1;
        const bool single = mode == 2 && (command & 0x20);
        const unsigned consumed = (single || mode == 3) ? 0 : count;
        const unsigned produced = mode == 0 ? count * 4 : mode == 1 ? count * 2 : single ? 1 : count;
        if (consumed > input.size() || produced > output.size())
            throw Exception(LOG_ERROR, "AudFile", "Invalid AUD SND1 command length");

        const auto source = input.first(consumed);
        auto dest = output.first(produced);
        input = input.subspan(consumed);
        output = output.subspan(produced);
        if (mode < 2) {
            sample=mode==0?aud::decodeDelta<2>(source.data(),source.size(),dest.data(),sample):
                           aud::decodeDelta<4>(source.data(),source.size(),dest.data(),sample);
        } else if (single) {
            // The mode bit is separate from the signed five-bit delta.
            const int bits = command & 0x1f;
            emitDelta(bits < 16 ? bits : bits - 32, dest.front());
        } else if (mode == 2) {
            std::ranges::copy(source, dest.begin());
            sample = source.back();
        } else {
            std::ranges::fill(dest, static_cast<uint8_t>(sample));
        }
    }
    if (!input.empty() || !output.empty())
        throw Exception(LOG_ERROR, "AudFile", "AUD SND1 command sizes do not match chunk");
}

} // namespace

AudFile::AudFile(std::istream& input) : _frequency(0), _channels(0), _sampleBits(0)
{
    std::array<unsigned char, 12> header;
    readRecord(input, header);
    _frequency = little16(header.data());
    auto remaining = little32(header.data() + 2);
    const auto decodedBytes = little32(header.data() + 6);
    const auto flags = header[10];
    _channels = (flags & 1) ? 2 : 1;
    const bool ima = header[11] == 99 && (flags & ~1u) == 2;
    const bool snd1 = header[11] == 1 && flags == 0;
    if (!ima && !snd1)
        throw Exception(LOG_ERROR, "AudFile", "Unsupported AUD compression or channel layout");
    _sampleBits = ima ? 16 : 8;
    // A SND1 one-byte repeat can emit up to 64 samples.
    if (!_frequency || !decodedBytes || uint64_t{decodedBytes} > uint64_t{remaining} * (ima ? 4 : 64))
        throw Exception(LOG_ERROR, "AudFile", "Invalid AUD sample rate or size");

    // Keep one state per channel across chunks. A compressed byte holds
    // two consecutive samples of one channel, low nibble first.
    std::array<aud::ImaState, 2> state;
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
            packedBytes > remaining || !unpackedBytes ||
            unpackedBytes > decodedBytes - _pcm.size() ||
            (ima && (packedBytes % _channels || unpackedBytes != 4u * packedBytes)))
            throw Exception(LOG_ERROR, "AudFile", "Invalid AUD chunk sizes or signature");
        packed.resize(packedBytes);
        if (!input.read(reinterpret_cast<char*>(packed.data()), packed.size()))
            throw Exception(LOG_ERROR, "AudFile", "Incomplete AUD data");
        remaining -= packedBytes;
        if (snd1) {
            const auto start = _pcm.size();
            _pcm.resize(start + unpackedBytes);
            decodeSnd1(packed, std::span(_pcm).subspan(start));
            continue;
        }
        const auto start = _pcm.size();
        _pcm.resize(start + unpackedBytes);
        aud::decodeIma(packed.data(),packed.size(),_pcm.data()+start,state,_channels);
    }
    if (_pcm.size() != decodedBytes)
        throw Exception(LOG_ERROR, "AudFile", "AUD decoded size does not match header");
}

Sound AudFile::getSound() const
{
    auto pcm = std::make_unique_for_overwrite<uint8_t[]>(_pcm.size());
    std::ranges::copy(_pcm, pcm.get());
    Sound result(static_cast<uint32_t>(_pcm.size()), pcm.get(), _channels, _frequency, _sampleBits == 8 ? FMT_U8 : FMT_S16LE);
    pcm.release();
    return result;
}

} // namespace eastwood
