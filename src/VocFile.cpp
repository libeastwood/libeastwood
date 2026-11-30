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
#include <limits>
#include <memory>
#include <numeric>
#include <vector>

#include "eastwood/StdDef.h"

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
    VOC_CODE_DATA_16,
    VOC_CODE_INVALID
};

PACK
struct VocFileHeader {
    uint8_t desc[20];
    uint16_t datablock_offset;
    uint16_t version;
    uint16_t id;
} GNUC_ATTRIBUTE(packed);
PACK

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

void VocFile::readHeader() {
    VocFileHeader fileHeader;    

    if (!_stream.read(reinterpret_cast<char*>(&fileHeader), 8))
        throw Exception(LOG_ERROR, __FUNCTION__, "Invalid header");

    if (!memcmp(&fileHeader, "VTLK", 4)) {
	_stream.read(reinterpret_cast<char*>(&fileHeader), offsetof(VocFileHeader,datablock_offset));
	if(!_stream.good()) goto invalid;
    } else if (!memcmp(&fileHeader, "Creative", 8)) {
	_stream.read(reinterpret_cast<char*>(&fileHeader) + 8, offsetof(VocFileHeader,datablock_offset) - 8);
	if(!_stream.good()) goto invalid;
    } else {
invalid:
	throw(Exception(LOG_ERROR, __FUNCTION__, "Invalid header"));
	return;
    }

    if (memcmp(fileHeader.desc, "Creative Voice File", 19) != 0)
	goto invalid;

    {
        unsigned char words[6];
        if (!_stream.read(reinterpret_cast<char*>(words), sizeof(words)))
            goto invalid;
        fileHeader.datablock_offset = vocWord(words);
        fileHeader.version = vocWord(words + 2);
        fileHeader.id = vocWord(words + 4);
    }

    if(fileHeader.datablock_offset != sizeof(VocFileHeader))
    	throw(Exception(LOG_ERROR, __FUNCTION__,"Incorrect data block offset"));
    // 0x100 is an invalid VOC version used by German version of DOTT (Disk) and
    // French version of Simon the Sorcerer 2 (CD)
    if(fileHeader.version != 0x010A && fileHeader.version != 0x0114 && fileHeader.version != 0x0100)
	throw(Exception(LOG_ERROR, __FUNCTION__, "Unknown version"));
    if(fileHeader.id != ~fileHeader.version + 0x1234)
	throw(Exception(LOG_ERROR, __FUNCTION__,"Incorrect header id"));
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
    bool canContinuePcm = false;
    struct Pause {
        uint32_t cycles;
        uint32_t rate;
    };
    std::vector<Pause> leadingPauses;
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

    const auto appendPause = [&](Pause pause) {
        // Convert duration to the output rate, rounded to the nearest sample.
        const uint64_t samples = frequency == 0 ? pause.cycles :
            (uint64_t{pause.cycles} * frequency + pause.rate / 2) / pause.rate;
        if (samples > std::numeric_limits<uint32_t>::max())
            throw Exception(LOG_ERROR, "VocFile", "VOC silence exceeds the supported size");
        const auto count = static_cast<uint32_t>(samples);
        if (count)
            std::memset(appendSpace(count), 0x80, count);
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

    for (;;) {
        const int next = _stream.get();
        if (next == VOC_CODE_TERM || (next == std::char_traits<char>::eof() && _stream.eof()))
            break;
        code = static_cast<VocCode>(next);

        unsigned char length[3];
        if (!_stream.read(reinterpret_cast<char*>(length), sizeof(length)))
            throw Exception(LOG_ERROR, "VocFile", "Incomplete VOC block header");
        len = uint32_t(length[0]) | (uint32_t(length[1]) << 8) | (uint32_t(length[2]) << 16);

	switch (code) {
	    case VOC_CODE_DATA:
	    case VOC_CODE_DATA_16: {

		uint16_t packing;
		if(code == VOC_CODE_DATA) {
		    unsigned char pcmHeader[2];
		    if (len < sizeof(pcmHeader) ||
		        !_stream.read(reinterpret_cast<char*>(pcmHeader), sizeof(pcmHeader)))
		        throw Exception(LOG_ERROR, "VocFile", "Incomplete VOC PCM header");
		    const auto time_constant = pcmHeader[0];
		    packing = pcmHeader[1];
		    len -= sizeof(pcmHeader);
		    uint32_t tmp_rate = getSampleRateFromVOCRate(time_constant);
		    if((frequency != 0) && (frequency != tmp_rate))
			LOG_ERROR("This voc-file contains data blocks with different sampling rates: old rate: %d, new rate: %d", frequency, tmp_rate);
		    frequency = tmp_rate;
		    format = FMT_U8;
		    channels = 1;
		} else {
                    unsigned char pcmHeader[12];
                    if (len < sizeof(pcmHeader) ||
                        !_stream.read(reinterpret_cast<char*>(pcmHeader), sizeof(pcmHeader)))
                        throw Exception(LOG_ERROR, "VocFile", "Incomplete VOC PCM header");
                    frequency = uint32_t{pcmHeader[0]} | (uint32_t{pcmHeader[1]} << 8) |
                                (uint32_t{pcmHeader[2]} << 16) | (uint32_t{pcmHeader[3]} << 24);
                    channels = pcmHeader[5];
                    packing = vocWord(pcmHeader + 6);
                    if (pcmHeader[4] != 8 || channels != 1 || packing != 0)
                        throw Exception(LOG_ERROR, "VocFile", "Unsupported explicit-rate VOC PCM format");
                    format = FMT_U8;
                    len -= sizeof(pcmHeader);
		}
		canContinuePcm = packing == 0;
                if (canContinuePcm) {
                    appendLeadingPauses();
                    appendPcm(len);
                }
	    } break;

            case VOC_CODE_CONT:
                if (!canContinuePcm)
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
                if (frequency == 0 && !canContinuePcm) {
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

	    case VOC_CODE_EXTENDED:
		if(len != 4)
		    throw(Exception(LOG_ERROR, __FUNCTION__, "Unexpected extended code size"));
		_stream.seekg(len, std::ios::cur);
	    default:
		LOG_ERROR("Unhandled code in VOC file : %d", code);
	}
    }

    // With no PCM rate, preserve the unscaled cycle-count fallback.
    appendLeadingPauses();
    Sound sound(size, buffer.get(), channels, frequency, format);
    buffer.release(); // Sound now owns the PCM bytes.
    return sound;
}

}
