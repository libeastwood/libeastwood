#include <algorithm>
#include <limits>

#include "eastwood/StdDef.h"

#include "eastwood/Decode.h"
#include "eastwood/Exception.h"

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

static inline void my_memcpy(uint8_t *dst, const uint8_t *src, uint16_t cnt)
{
    /* Copies memory areas that may overlap command by command from small memory
     * addresses to big memory addresses. Thus, already copied commands can be
     * copied again. */
    if (dst + cnt < src || src + cnt < dst) {
	memcpy(dst, src, cnt);
	return;
    }
    for(uint16_t i = 0; i < cnt; i++)
	dst[i] = src[i];
}

void Decode::decodeRLE(uint8_t *image_out)
{
    decodeRLE(image_out, std::numeric_limits<std::streamsize>::max());
}

void Decode::decodeRLE(uint8_t *image_out, std::streamsize encodedBytes)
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
        unsigned remaining = _width;
        while (remaining) {
            auto pixel = readByte();
            unsigned count = 1;
            if ((pixel & 0xc0) == 0xc0) {
                count = pixel & 0x3f;
                if (!count || count > remaining)
                    throw Exception(LOG_ERROR, "decodeRLE", "Invalid PCX scan line run length");
                pixel = readByte();
            }
            std::fill_n(image_out, count, pixel);
            image_out += count;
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

int Decode::decode80From(std::istream &input, uint8_t *image_out, uint32_t checksum)
{
    uint8_t *writep = image_out;

    uint16_t count,
	     pos;
    /*
       1 0cccpppp p
       2 10cccccc
       3 11cccccc p p
       4 11111110 c c v
       5 11111111 c c p p
       */

    while (true) {
	const int next = input.get();
        if (next == std::char_traits<char>::eof())
            throw Exception(LOG_ERROR, __FUNCTION__, "Incomplete Format80 data");
        uint8_t command = next;
	if ((command & 0x80) == 0x00) {
	    // 0cccpppp p (1) 
	    count = ((command & 0x70) >> 4) + 3;
	    pos = (command  & 0xf) << 8 | input.get();
	    //FIXME: This happens at least with WSA animations from Dune 2 demo...
	    if (pos > writep - image_out)
		throw(Exception(LOG_ERROR, __FUNCTION__,"Decode80 position is outside memory area (format probably not supported yet)"));
	    //printf("Cmd 1(0x%x), count: %d, pos: %d\n", command, count, pos);
	    my_memcpy(writep, writep - pos, count);
	    writep += count;
	} else {
	    // 10cccccc (2) 
	    count = command & 0x3f;
	    if((command & 0x40) == 0) {
		//printf("Cmd 2(0x%x), count: %d\n", command, count);
		// Finished decoding
		if (!count)
		    break;
		input.read(reinterpret_cast<char*>(writep), count);
		writep += count;
	    } else {
		if(count < 0x3e) {
		    // 11cccccc p p (3)
		    count += 3;
		    pos = readU16LEFrom(input);
		    //printf("Cmd 3(0x%x), count: %d, pos: %d\n", command, count, pos);
		    my_memcpy(writep, image_out + pos, count);
		    writep += count;
		    pos += count;
		} else if (count == 0x3e) {
		    // 11111110 c c v(4) 
		    count = readU16LEFrom(input);
		    uint8_t color = input.get();
		    //printf("Cmd 4(0x%x), count: %d, color: %d\n", command, count, color);
		    memset(writep, color, count);
		    writep += count;
		} else {
		    // 11111111 c c p p (5)
		    count = readU16LEFrom(input);
		    pos = readU16LEFrom(input);
		    //printf("Cmd 5(0x%x), count: %d, pos: %d\n", command, count, pos);
		    my_memcpy(writep, image_out + pos, count);
		    writep += count;
		}
	    }
	}
    }
    if ((writep - image_out) != checksum)
	return -1;
    return 0;
}

int Decode::decode40(const uint8_t *image_in, uint8_t *image_out)
{
    /*
       0 fill 00000000 c v
       1 copy 0ccccccc
       2 skip 10000000 c 0ccccccc
       3 copy 10000000 c 10cccccc
       4 fill 10000000 c 11cccccc v
       5 skip 1ccccccc	
       */

    const uint8_t* readp = image_in;
    uint8_t* writep = image_out;
    uint16_t code;
    uint16_t count;
    while (1)
    {
	code = *readp++;
	if (~code & 0x80)
	{
	    //bit 7 = 0
	    if (!code)
	    {
		//command 0 (00000000 c v): fill
		count = *readp++;
		code = *readp++;
		while (count--)
		    *writep++ ^= code;
	    }
	    else
	    {
		//command 1 (0ccccccc): copy
		count = code;
		while (count--)
		    *writep++ ^= *readp++;
	    }

	}
	else
	{
	    //bit 7 = 1
	    if (!(count = code & 0x7f))
	    {
		// Format40 words can begin at any byte offset.
		count = static_cast<uint16_t>(readp[0] | (static_cast<uint16_t>(readp[1]) << 8));
		readp += 2;
		code = count >> 8;
		if (~code & 0x80)
		{
		    //bit 7 = 0
		    //command 2 (10000000 c 0ccccccc): skip
		    if (!count)
			// end of image
			break;
		    writep += count;
		}					
		else
		{
		    //bit 7 = 1
		    count &= 0x3fff;
		    if (~code & 0x40)
		    {
			//bit 6 = 0
			//command 3 (10000000 c 10cccccc): copy
			while (count--)
			    *writep++ ^= *readp++;
		    }
		    else
		    {
			//bit 6 = 1
			//command 4 (10000000 c 11cccccc v): fill
			code = *readp++;
			while (count--)
			    *writep++ ^= code;
		    }
		}
	    }
	    else
	    {
		//command 5 (1ccccccc): skip
		writep += count;
	    }
	}
    }
    return (writep - image_out);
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

void Decode::encode2(const uint8_t *source, int len, int slices, std::ostream &dest) {
    int count;

    for(int i = 0; i < len; i++) {
	count = 0;
	uint8_t value = *source++;
	dest.put(value);
	if(value == 0) {
	    count++;
	    while(*source == 0)
	    {
		source++;
		count++;
		i++;
	    }
	    dest.put(count);
	}
    }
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
