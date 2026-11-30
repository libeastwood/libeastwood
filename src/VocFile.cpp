/* This code is based on code from the ScummVM project
 * Copyright (C) 2001  Ludvig Strigeus
 * Copyright (C) 2001-2006 The ScummVM project
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 *
 */
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <vector>

#include "eastwood/Exception.h"
#include "eastwood/Log.h"
#include "eastwood/VocFile.h"

namespace eastwood {

enum VocCode {
    VOC_CODE_TERM = 0,
    VOC_CODE_DATA,
    VOC_CODE_CONT,
    VOC_CODE_SILENCE,
    VOC_CODE_MARKER,
    VOC_CODE_TEXT,
    VOC_CODE_LOOPBEGIN,
    VOC_CODE_LOOPEND,
    VOC_CODE_EXTENDED,
    VOC_CODE_EXPLICIT_PCM,
    VOC_CODE_INVALID
};

namespace {

uint16_t vocWord(const unsigned char *bytes)
{
    return static_cast<uint16_t>(bytes[0] | (uint16_t{bytes[1]} << 8));
}

uint16_t readVocWord(std::istream &stream)
{
    unsigned char bytes[2];
    if (!stream.read(reinterpret_cast<char*>(bytes), sizeof(bytes)))
        throw Exception(LOG_ERROR, "VocFile", "Incomplete VOC block data");
    return vocWord(bytes);
}

} // namespace

VocFile::VocFile(std::istream &stream) :
    _stream(stream)
{
    readHeader();
}

VocFile::~VocFile()
{
}

/**
 * Take a sample rate parameter as it occurs in a VOC sound header, and
 * return the corresponding sample frequency.
 *
 * This method has special cases for the standard rates of 11025 and 22050 kHz,
 * which due to limitations of the format, cannot be encoded exactly in a VOC
 * file. As a consequence, many game files have sound data sampled with those
 * rates, but the VOC marks them incorrectly as 11111 or 22222 kHz. This code
 * works around that and "unrounds" the sampling rates.
 */
uint32_t VocFile::getSampleRateFromVOCRate(uint32_t vocSR) {
    if (vocSR == 0xa5 || vocSR == 0xa6) {
	return 11025;
    } else if (vocSR == 0xd2 || vocSR == 0xd3) {
	return 22050;
    } else {
	uint32_t sr = 1000000L / (256L - vocSR);
	// inexact sampling rates occur e.g. in the kitchen in Monkey Island,
	// very easy to reach right from the start of the game.
	//warning("inexact sample rate used: %i (0x%x)", sr, vocSR);
	return sr;
    }
}

void VocFile::readHeader()
{
    constexpr std::size_t prefixSize = 8;
    constexpr std::size_t offsetField = 20;
    constexpr std::size_t versionField = 22;
    constexpr std::size_t checkField = 24;
    unsigned char header[26];
    auto *bytes = reinterpret_cast<char *>(header);

    if (!_stream.read(bytes, prefixSize))
        throw Exception(LOG_ERROR, __FUNCTION__, "Invalid header");

    // A VTLK wrapper is eight bytes long and precedes the actual VOC header.
    const auto alreadyRead = std::memcmp(bytes, "VTLK", 4) == 0 ? 0 : prefixSize;
    if (!_stream.read(bytes + alreadyRead, sizeof(header) - alreadyRead) ||
        std::memcmp(bytes, "Creative Voice File", 19) != 0)
        throw Exception(LOG_ERROR, __FUNCTION__, "Invalid header");

    const auto dataOffset = vocWord(header + offsetField);
    const auto version = vocWord(header + versionField);
    const auto check = vocWord(header + checkField);
    if (dataOffset != sizeof(header))
        throw Exception(LOG_ERROR, __FUNCTION__, "Incorrect data block offset");
    // Some releases of Day of the Tentacle and Simon the Sorcerer 2 use 0x0100.
    if (version != 0x010A && version != 0x0114 && version != 0x0100)
        throw Exception(LOG_ERROR, __FUNCTION__, "Unknown version");
    if (check != 0x1233 - version)
        throw Exception(LOG_ERROR, __FUNCTION__, "Incorrect header id");
}

Sound VocFile::getSound()
{
    std::unique_ptr<uint8_t[]> buffer;
    uint32_t capacity = 0;
    uint8_t channels = 0;
    uint32_t len = 0,
	     size = 0,
	     frequency = 0;
    AudioFormat format = FMT_INVALID;
    struct Pause {
        uint32_t cycles;
        uint32_t rate;
    };
    std::vector<Pause> leadingPauses;
    struct ExtendedPcm {
        uint32_t rate;
        uint8_t channels;
    };
    std::optional<ExtendedPcm> extended;
    VocCode code = VOC_CODE_INVALID;


    // A successful previous decode may have stopped at a natural EOF.
    if (_stream.eof() && !_stream.bad())
        _stream.clear();
    if (!_stream.seekg(0, std::ios::beg))
        throw Exception(LOG_ERROR, "VocFile", "Could not rewind VOC stream");
    // The parsed header leaves the stream at the data in both plain and
    // VTLK-prefixed files. The stored offset is relative to the VOC header.
    readHeader();


    const auto appendSpace = [&](uint32_t count) {
        if (count > std::numeric_limits<uint32_t>::max() - size)
            throw Exception(LOG_ERROR, "VocFile", "PCM data exceeds the supported size");
        const auto total = size + count;
        if (total > capacity) {
            // Grow by roughly 50% so many small blocks do not copy the
            // entire decoded prefix every time. The logical size stays exact.
            const uint32_t extra = capacity / 2;
#if defined(__cpp_lib_saturation_arithmetic) && __cpp_lib_saturation_arithmetic >= 202603L
            const auto grown = std::saturating_add(capacity, extra);
#elif defined(__cpp_lib_saturation_arithmetic) && __cpp_lib_saturation_arithmetic >= 202311L
            const auto grown = std::add_sat(capacity, extra);
#else
            const auto grown = capacity + std::min(extra, std::numeric_limits<uint32_t>::max() - capacity);
#endif
            const auto nextCapacity = std::max(total, grown);
            auto next = std::make_unique_for_overwrite<uint8_t[]>(nextCapacity);
            if (size)
                std::memcpy(next.get(), buffer.get(), size);
            buffer = std::move(next);
            capacity = nextCapacity;
        }
        return buffer ? buffer.get() + size : nullptr;
    };

    const auto frameBytes = [&] {
        // Preserve the one-byte fallback for a file with no PCM format.
        return channels == 0 ? 1U : channels * (format == FMT_S16LE ? 2U : 1U);
    };

    const auto finishPcm = [&] {
        if (size % frameBytes() != 0)
            throw Exception(LOG_ERROR, "VocFile", "Incomplete VOC PCM frame");
    };

    const auto appendPause = [&](Pause pause) {
        finishPcm();
        // Convert duration to the output rate, rounded to the nearest frame.
        const uint64_t frames = frequency == 0 ? pause.cycles :
            (uint64_t{pause.cycles} * frequency + pause.rate / 2) / pause.rate;
        const auto bytes = frames * frameBytes();
        if (bytes > std::numeric_limits<uint32_t>::max())
            throw Exception(LOG_ERROR, "VocFile", "VOC silence exceeds the supported size");
        const auto count = static_cast<uint32_t>(bytes);
        if (count)
            std::memset(appendSpace(count), format == FMT_S16LE ? 0 : 0x80, count);
        size += count;
    };

    const auto appendLeadingPauses = [&] {
        for (const auto pause : leadingPauses)
            appendPause(pause);
        leadingPauses.clear();
    };

    const auto appendPcm = [&](uint32_t count) {
        auto *output = appendSpace(count);
        if (count && !_stream.read(reinterpret_cast<char*>(output), count))
            throw Exception(LOG_ERROR, "VocFile", "Incomplete VOC PCM data");
        size += count;
    };

    const auto beginPcm = [&](AudioFormat nextFormat, uint8_t nextChannels, uint32_t nextRate) {
        finishPcm();
        if (format != FMT_INVALID && (format != nextFormat || channels != nextChannels))
            throw Exception(LOG_ERROR, "VocFile", "VOC PCM format changes within one sound");
        if (frequency != 0 && frequency != nextRate) {
            if (nextFormat != FMT_U8 || nextChannels != 1)
                throw Exception(LOG_ERROR, "VocFile", "VOC PCM rate changes within one sound");
            // Preserve the historical handling of mixed rates in 8-bit mono files.
            LOG_ERROR("This voc-file contains data blocks with different sampling rates: old rate: %u, new rate: %u",
                      frequency, nextRate);
        }
        format = nextFormat;
        channels = nextChannels;
        frequency = nextRate;
        appendLeadingPauses();
    };

    for (;;) {
        const int next = _stream.get();
        if (extended && next != VOC_CODE_DATA)
            throw Exception(LOG_ERROR, "VocFile", "Extended VOC header must precede a legacy sound block");
        if (next == VOC_CODE_TERM || (next == std::char_traits<char>::eof() && _stream.eof()))
            break;
        code = static_cast<VocCode>(next);

        unsigned char length[3];
        if (!_stream.read(reinterpret_cast<char*>(length), sizeof(length)))
            throw Exception(LOG_ERROR, "VocFile", "Incomplete VOC block header");
        len = uint32_t(length[0]) | (uint32_t(length[1]) << 8) | (uint32_t(length[2]) << 16);

	switch (code) {
            case VOC_CODE_DATA: {
                unsigned char pcmHeader[2];
                if (len < sizeof(pcmHeader) ||
                    !_stream.read(reinterpret_cast<char *>(pcmHeader), sizeof(pcmHeader)))
                    throw Exception(LOG_ERROR, "VocFile", "Incomplete VOC PCM header");
                if (extended) {
                    // Type 8 supplies all format attributes; ignore the type-1 fields.
                    beginPcm(FMT_U8, extended->channels, extended->rate);
                    extended.reset();
                } else {
                    if (pcmHeader[1] != 0)
                        throw Exception(LOG_ERROR, "VocFile", "Unsupported VOC PCM packing");
                    beginPcm(FMT_U8, 1, getSampleRateFromVOCRate(pcmHeader[0]));
                }
                appendPcm(len - static_cast<uint32_t>(sizeof(pcmHeader)));
                break;
            }

            case VOC_CODE_EXPLICIT_PCM: {
                unsigned char pcmHeader[12];
                if (len < sizeof(pcmHeader) ||
                    !_stream.read(reinterpret_cast<char *>(pcmHeader), sizeof(pcmHeader)))
                    throw Exception(LOG_ERROR, "VocFile", "Incomplete VOC PCM header");
                const auto rate = uint32_t{pcmHeader[0]} | (uint32_t{pcmHeader[1]} << 8) |
                    (uint32_t{pcmHeader[2]} << 16) | (uint32_t{pcmHeader[3]} << 24);
                const auto bits = pcmHeader[4];
                const auto pcmChannels = pcmHeader[5];
                const auto packing = vocWord(pcmHeader + 6);
                if (rate == 0 || (pcmChannels != 1 && pcmChannels != 2))
                    throw Exception(LOG_ERROR, "VocFile", "Unsupported explicit-rate VOC PCM format");
                const auto pcmFormat = bits == 8 && packing == 0 ? FMT_U8 :
                    bits == 16 && packing == 4 ? FMT_S16LE : FMT_INVALID;
                if (pcmFormat == FMT_INVALID)
                    throw Exception(LOG_ERROR, "VocFile", "Unsupported explicit-rate VOC PCM format");
                beginPcm(pcmFormat, pcmChannels, rate);
                appendPcm(len - static_cast<uint32_t>(sizeof(pcmHeader)));
                break;
            }

            case VOC_CODE_CONT:
                if (frequency == 0)
                    throw Exception(LOG_ERROR, "VocFile", "VOC continuation without supported PCM data");
                appendPcm(len);
                break;

            case VOC_CODE_SILENCE: {
                unsigned char pause[3];
                if (len != sizeof(pause) ||
                    !_stream.read(reinterpret_cast<char *>(pause), sizeof(pause)))
                    throw Exception(LOG_ERROR, "VocFile", "Incomplete or invalid VOC silence block");

                // The field stores the number of sampling cycles minus one.
                const Pause duration{uint32_t{vocWord(pause)} + 1,
                                     getSampleRateFromVOCRate(pause[2])};
                if (frequency == 0) {
                    leadingPauses.push_back(duration);
                } else {
                    appendLeadingPauses();
                    appendPause(duration);
                }
                break;
            }

            case VOC_CODE_MARKER:
                if (len != 2)
                    throw Exception(LOG_ERROR, "VocFile", "Unexpected VOC marker size");
                [[fallthrough]];
            case VOC_CODE_TEXT:
                // Metadata does not change the PCM format or continuation state.
                _stream.ignore(len);
                if (_stream.gcount() != len || _stream.bad())
                    throw Exception(LOG_ERROR, "VocFile", "Incomplete VOC metadata");
                break;

            case VOC_CODE_LOOPBEGIN:
                if (len != 2)
                    throw Exception(LOG_ERROR, "VocFile", "Unexpected VOC repeat count size");
                // Consume the repeat count without expanding the loop.
                (void)readVocWord(_stream);
                break;

	    case VOC_CODE_LOOPEND:
		if(len != 0)
		    throw(Exception(LOG_WARNING, __FUNCTION__, "Code size of loop end is non-zero"));
	    break;

            case VOC_CODE_EXTENDED: {
                unsigned char attrs[4];
                if (len != sizeof(attrs) ||
                    !_stream.read(reinterpret_cast<char *>(attrs), sizeof(attrs)))
                    throw Exception(LOG_ERROR, "VocFile", "Incomplete or invalid extended VOC header");
                if (attrs[2] != 0 || attrs[3] > 1)
                    throw Exception(LOG_ERROR, "VocFile", "Unsupported extended VOC PCM format");
                const auto pcmChannels = static_cast<uint8_t>(attrs[3] + 1);
                const auto timeConstant = vocWord(attrs);
                const auto rate = 256'000'000U / ((65'536U - timeConstant) * pcmChannels);
                extended = ExtendedPcm{rate, pcmChannels};
                break;
            }

	    default:
		LOG_ERROR("Unhandled code in VOC file : %d", code);
	}
    }

    // With no PCM rate, preserve the unscaled cycle-count fallback.
    appendLeadingPauses();
    finishPcm();
    Sound sound(size, buffer.get(), channels, frequency, format);
    buffer.release(); // Sound now owns the PCM bytes.
    return sound;
}

}
