#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "eastwood/Surface.h"

namespace {

class NonSeekableBuffer : public std::stringbuf {
    pos_type seekoff(off_type, std::ios::seekdir, std::ios::openmode) override
    {
        return pos_type(off_type(-1));
    }

    pos_type seekpos(pos_type, std::ios::openmode) override
    {
        return pos_type(off_type(-1));
    }
};

void require(bool success, const char *message)
{
    if (!success)
        throw std::runtime_error(message);
}

} // namespace

int main()
{
    try {
        eastwood::Palette colors(2);
        colors[0] = {0x12, 0x34, 0x56, 0xff};
        colors[1] = {0xab, 0xcd, 0xef, 0xff};
        eastwood::Surface surface(3, 2, 8, colors);
        const uint8_t pixels[] = {0, 1, 0, 1, 0, 1};
        std::copy_n(pixels, 6, static_cast<uint8_t*>(surface));

        const char expected[] =
            "BM\x46\0\0\0\0\0\0\0\x3e\0\0\0"
            "\x28\0\0\0\x03\0\0\0\x02\0\0\0\x01\0\x08\0"
            "\0\0\0\0\x08\0\0\0\0\0\0\0\0\0\0\0\x02\0\0\0\0\0\0\0"
            "\x56\x34\x12\0\xef\xcd\xab\0"
            "\x01\0\x01\0\0\x01\0\0";

        NonSeekableBuffer sink;
        std::ostream stream(&sink);
        stream << "prefix";
        require(surface.saveBMP(stream), "Writing BMP to non-seekable output failed");
        require(sink.str() == "prefix" + std::string(expected, sizeof(expected) - 1),
            "BMP header, palette, or bottom-up padded pixel rows are incorrect");

        std::ostream failed(nullptr);
        require(!surface.saveBMP(failed), "Writing BMP to a failed stream reported success");
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
