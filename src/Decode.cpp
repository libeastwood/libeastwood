#include <algorithm>
#include <cstring>
#include <limits>

#include "eastwood/StdDef.h"

#include "eastwood/Decode.h"
#include "eastwood/Exception.h"
#include "eastwood/GraphicsCompression.h"

enum fmtCmd {
    CMD_OFFSET_THRESHOLD	= 1<<1,
    CMD_FILL_THRESHOLD		= (1<<2)-1,
    CMD_OFFSET_MAX		= (1<<3)+CMD_OFFSET_THRESHOLD,

    CMD_SMALL_MAX		= 1<<6,
    CMD_LARGE_MAX		= (1<<16)-1,
    CMD_TRANSFER_MAX		= CMD_SMALL_MAX-1,

    CMD_TRANSFER		= 1<<7,
    CMD_COPY_SMALL		= CMD_SMALL_MAX+CMD_TRANSFER,
    CMD_COPY_LARGE		= 1<<8,

    CMD_FILL			= CMD_COPY_LARGE-1

};

namespace eastwood {

Decode::Decode(std::istream &stream, uint16_t width, uint16_t height, Palette palette) :
    _stream(stream),
    _width(width), _height(height), _palette(palette)
{
}

Decode::~Decode()
{

}

namespace {

uint16_t readU16LEFrom(std::istream &input)
{
    unsigned char bytes[2]{};
    input.read(reinterpret_cast<char*>(bytes), sizeof(bytes));
    return static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
}

}

uint16_t Decode::readU16LE()
{
    return readU16LEFrom(_stream);
}

uint32_t Decode::readU32LE()
{
    unsigned char bytes[4]{};
    _stream.read(reinterpret_cast<char*>(bytes), sizeof(bytes));
    return bytes[0] | (static_cast<uint32_t>(bytes[1]) << 8)
        | (static_cast<uint32_t>(bytes[2]) << 16) | (static_cast<uint32_t>(bytes[3]) << 24);
}

std::streamsize Decode::streamSize()
{
    const auto pos = _stream.tellg();
    _stream.seekg(0, std::ios::end);
    const auto size = _stream.tellg();
    _stream.seekg(pos);
    return static_cast<std::streamsize>(size);
}

static inline void copyFormat80(uint8_t* output, std::size_t destination,
                                std::size_t source, std::size_t count)
{
    if (!count || destination == source)
        return;
    auto* dst = output + destination;
    const auto* src = output + source;
    if (source > destination) {
        // Preserve the historical low-to-high copy for this legacy case.
        std::memmove(dst, src, count);
        return;
    }
    const auto distance = destination - source;
    if (distance >= count) {
        std::memcpy(dst, src, count);
        return;
    }
    if (distance == 1) {
        std::memset(dst, *src, count);
        return;
    }
    if (count <= 16) {
        for (std::size_t i = 0; i < count; ++i)
            dst[i] = src[i];
        return;
    }

    // Start by copying one period. The bytes just written are now safe
    // source data; double the available run with non-overlapping copies.
    std::memcpy(dst, src, distance);
    for (std::size_t copied = distance; copied < count;) {
        const auto chunk = std::min(copied, count - copied);
        std::memcpy(dst + copied, dst, chunk);
        copied += chunk;
    }
}

void Decode::decodeRLE(uint8_t *image_out)
{
    decodeRLE(image_out, std::numeric_limits<std::streamsize>::max());
}

void Decode::decodeRLE(uint8_t *image_out, std::streamsize encodedBytes)
{
    decodeRLE(image_out, encodedBytes, _width);
}

void Decode::decodeRLE(uint8_t* image_out, std::streamsize encodedBytes, uint16_t lineBytes)
{
    const auto readByte = [&]() {
        if (encodedBytes <= 0)
            throw Exception(LOG_ERROR, "decodeRLE", "Incomplete PCX scan line");
        --encodedBytes;
        const int byte = _stream.get();
        if (byte == std::char_traits<char>::eof())
            throw Exception(LOG_ERROR, "decodeRLE", "Incomplete PCX scan line");
        return static_cast<uint8_t>(byte);
    };

    for (unsigned y = 0; y < _height; ++y) {
        unsigned remaining = lineBytes;
        unsigned visible = _width;
        while (remaining) {
            auto pixel = readByte();
            unsigned count = 1;
            if ((pixel & 0xc0) == 0xc0) {
                count = pixel & 0x3f;
                if (!count || count > remaining)
                    throw Exception(LOG_ERROR, "decodeRLE", "Invalid PCX scan line run length");
                pixel = readByte();
            }
            const auto writeCount = std::min(visible, count);
            std::fill_n(image_out, writeCount, pixel);
            image_out += writeCount;
            visible -= writeCount;
            remaining -= count;
        }
    }
}

int Decode::decode80(uint8_t *image_out, uint32_t checksum)
{
    return decode80From(_stream, image_out, checksum);
}

int Decode::decode80(IStream &input, uint8_t *image_out, uint32_t checksum)
{
    return decode80From(input, image_out, checksum);
}

namespace {

template<bool boundedInput = false>
std::size_t decode80Bytes(std::istream &input, uint8_t *output, std::size_t capacity,
                          std::size_t encodedBytes = 0)
{
    std::size_t written = 0;
    const auto checkRange = [&](std::size_t offset, std::size_t count) {
        if (offset > capacity || count > capacity - offset)
            throw Exception(LOG_ERROR, "decode80From", "Format80 command exceeds its output buffer");
    };
    const auto takeInput = [&](std::size_t count) {
        if constexpr (boundedInput) {
            if (count > encodedBytes)
                throw Exception(LOG_ERROR, "decode80From", "Incomplete Format80 data");
            encodedBytes -= count;
        }
    };
    const auto getByte = [&] {
        takeInput(1);
        const int byte = input.get();
        if (byte == std::char_traits<char>::eof())
            throw Exception(LOG_ERROR, "decode80From", "Incomplete Format80 data");
        return static_cast<uint8_t>(byte);
    };
    const auto getWord = [&] {
        const uint16_t low = getByte();
        return static_cast<uint16_t>(low | (uint16_t{getByte()} << 8));
    };
    while (true) {
        const auto command = getByte();
        std::size_t count = 0;
        if ((command & 0x80) == 0) {
            // Relative copy from previously decoded data.
            count = ((command & 0x70) >> 4) + 3;
            const auto distance = (std::size_t{command & 0x0fU} << 8) | getByte();
            if (distance > written)
                throw Exception(LOG_ERROR, "decode80From", "Decode80 position is outside memory area (format probably not supported yet)");
            checkRange(written, count);
            copyFormat80(output, written, written - distance, count);
        } else if ((command & 0x40) == 0) {
            count = command & 0x3f;
            if (!count)
                return written;
            checkRange(written, count);
            takeInput(count);
            if (!input.read(reinterpret_cast<char *>(output + written), static_cast<std::streamsize>(count)))
                throw Exception(LOG_ERROR, "decode80From", "Incomplete Format80 data");
        } else if (command == 0xfe) {
            count = getWord();
            const auto color = getByte();
            checkRange(written, count);
            if (count)
                std::memset(output + written, color, count);
        } else {
            // The short and long forms use the same absolute copy.
            count = command == 0xff ? getWord() : (command & 0x3fU) + 3U;
            const auto position = getWord();
            checkRange(written, count);
            checkRange(position, count);
            if (count)
                copyFormat80(output, written, position, count);
        }
        written += count;
    }
}

} // namespace

int Decode::decode80From(std::istream &input, uint8_t *image_out, uint32_t checksum)
{
    // Keep the historical pointer-only overload for existing callers.
    return decode80Bytes(input, image_out, std::numeric_limits<std::size_t>::max()) == checksum ? 0 : -1;
}

void Decode::decode80(std::istream &input, std::span<uint8_t> output)
{
    (void)decode80Size(input, output);
}

std::size_t Decode::decode80Size(std::istream &input, std::span<uint8_t> output)
{
    return decode80Bytes(input, output.data(), output.size());
}

std::size_t Decode::decode80Size(std::istream &input, std::span<uint8_t> output,
                                 std::size_t encodedBytes)
{
    return decode80Bytes<true>(input, output.data(), output.size(), encodedBytes);
}

namespace {

std::size_t decode40Bytes(const uint8_t *input, std::size_t inputSize,
                          uint8_t *output, std::size_t outputSize)
{
    std::size_t consumed = 0;
    std::size_t written = 0;
    const auto checkInput = [&](std::size_t count) {
        if (count > inputSize - consumed)
            throw Exception(LOG_ERROR, "decode40", "Incomplete Format40 data");
    };
    const auto checkOutput = [&](std::size_t count) {
        if (count > outputSize - written)
            throw Exception(LOG_ERROR, "decode40", "Format40 command exceeds its output buffer");
    };
    const auto takeByte = [&] {
        checkInput(1);
        return input[consumed++];
    };
    const auto fill = [&](std::size_t count) {
        const auto value = takeByte();
        checkOutput(count);
        for (std::size_t i = 0; i < count; ++i)
            output[written++] ^= value;
    };
    const auto copy = [&](std::size_t count) {
        checkInput(count);
        checkOutput(count);
        for (std::size_t i = 0; i < count; ++i)
            output[written++] ^= input[consumed++];
    };
    const auto skip = [&](std::size_t count) {
        checkOutput(count);
        written += count;
    };
    for (;;) {
        const auto command = takeByte();
        if (command == 0) {
            fill(takeByte());
        } else if (command < 0x80) {
            copy(command);
        } else if (command > 0x80) {
            skip(command & 0x7f);
        } else {
            const uint16_t low = takeByte();
            const auto word = static_cast<uint16_t>(low | (uint16_t{takeByte()} << 8));
            if (word == 0)
                return written;
            if (!(word & 0x8000))
                skip(word);
            else if (word & 0x4000)
                fill(word & 0x3fff);
            else
                copy(word & 0x3fff);
        }
    }
}

} // namespace

int Decode::decode40(const uint8_t *image_in, uint8_t *image_out)
{
    constexpr auto unknownSize = std::numeric_limits<std::size_t>::max();
    return static_cast<int>(decode40Bytes(image_in, unknownSize, image_out, unknownSize));
}

std::size_t Decode::decode40(std::span<const uint8_t> input, std::span<uint8_t> output)
{
    return decode40Bytes(input.data(), input.size(), output.data(), output.size());
}

void Decode::decode2(std::istream &stream, uint8_t *out, int size)
{
    int count;
    while (size > 0) {
	stream.getline(reinterpret_cast<char*>(out), size, 0);
	count = stream.gcount();
	out += count;
	size -= count;
	count = stream.get();
	size--;
	if (count == 0)
	    return;

	if(--count) {
    	    memset(out, 0, count);
    	    out += count;
	}
    }
}

void Decode::decode2(const std::vector<uint8_t> &in, uint8_t *out)
{
    for(std::vector<uint8_t>::const_iterator it = in.begin(); it != in.end();) {
	uint8_t val = *it++;

	if (val != 0) {
	    *out = val;
	    out++;
	} else {
	    uint8_t count;
	    count = *it++;
	    if (count == 0) {
		return;
	    }
	    memset(out, 0, count);

	    out += count;
	}
    }
}

void Decode::encode2(const uint8_t* source, int len, int /* slices */, std::ostream& destination)
{
    if (len <= 0)
        return;
    const auto bytes = encodeFormat2({source, static_cast<std::size_t>(len)});
    destination.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
}

void Decode::encodeRLE(const uint8_t *source, int len, std::ostream &dest)
{
    uint8_t pixel = source[0];
    uint8_t count = 1;
    uint8_t next = source[0];
    
    for(int i = 1; i < len; i++){
        next = source[i];
        if(pixel == next) {
            count++;
            pixel = next;
        }
        
        if(count == 63 || pixel != next) {
            if(pixel < 0xC0 && count == 1){
                dest.put(pixel);
            } else {
                dest.put(count & 0xC0);
                while(count){
                    dest.put(pixel);
                    count--;
                }
            }
            pixel = next;
            count = 1;
        }
    }
}

}
