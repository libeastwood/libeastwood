#ifndef EASTWOOD_DECODE_H
#define EASTWOOD_DECODE_H

#include <span>

#include "eastwood/IStream.h"
#include "eastwood/OStream.h"
#include "eastwood/Palette.h"
#include "eastwood/Surface.h"

namespace eastwood {

class Decode
{
public:
	Decode(std::istream &stream, uint16_t width, uint16_t height, Palette palette = Palette(0));
	virtual ~Decode();

protected:
    void decodeRLE(uint8_t *image_out);
    void decodeRLE(uint8_t *image_out, std::streamsize encodedBytes);
    void decodeRLE(uint8_t *image_out, std::streamsize encodedBytes, uint16_t lineBytes);
    int decode80(uint8_t *image_out, uint32_t checksum);
    static int decode80(IStream &input, uint8_t *image_out, uint32_t checksum);
    static void decode80(std::istream &input, std::span<uint8_t> output);
    static std::size_t decode80Size(std::istream &input, std::span<uint8_t> output);
    static std::size_t decode80Size(std::istream &input, std::span<uint8_t> output,
                                    std::size_t encodedBytes);
    static int decode40(const unsigned char *image_in, unsigned char *image_out);
    static std::size_t decode40(std::span<const uint8_t> input, std::span<uint8_t> output);
    void decode2(std::istream &stream, uint8_t *out, int size);
    void decode2(const std::vector<uint8_t> &in, uint8_t *out);
    //FIXME:
    void encode2(const uint8_t *source, int len, int slices, std::ostream &dest);
    void encodeRLE(const uint8_t *source, int len, std::ostream &dest);




    uint16_t readU16LE();
    uint32_t readU32LE();
    std::streamsize streamSize();

    // Read and seek through the caller's original stream, including its state.
    std::istream &_stream;
    uint16_t _width,
             _height;
    Palette _palette;

private:
    static int decode80From(std::istream &input, uint8_t *image_out, uint32_t checksum);
};

}
#endif // EASTWOOD_DECODE_H
