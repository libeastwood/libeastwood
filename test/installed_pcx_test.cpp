#include <eastwood/Exception.h>
#include <eastwood/PcxFile.h>

#include <algorithm>
#include <iostream>
#include <iterator>
#include <sstream>
#include <streambuf>
#include <string>
#include <string_view>

namespace {

// Keep the file and the seekable size intact while simulating an interrupted read.
class InterruptedInput final : public std::streambuf {
public:
    explicit InterruptedInput(const std::string& bytes) : source(bytes, std::ios::in) {}

    void interruptAt(pos_type position) { interruption = position; }

protected:
    int_type underflow() override
    {
        return interrupted() ? traits_type::eof() : source.sgetc();
    }

    int_type uflow() override
    {
        return interrupted() ? traits_type::eof() : source.sbumpc();
    }

    pos_type seekoff(off_type offset, std::ios_base::seekdir direction,
                     std::ios_base::openmode mode) override
    {
        return source.pubseekoff(offset, direction, mode);
    }

    pos_type seekpos(pos_type position, std::ios_base::openmode mode) override
    {
        return source.pubseekpos(position, mode);
    }

private:
    bool interrupted()
    {
        return interruption != pos_type(-1) &&
               source.pubseekoff(0, std::ios::cur, std::ios::in) == interruption;
    }

    std::stringbuf source;
    pos_type interruption = pos_type(-1);
};

bool reportsInterruptedRleRead(const std::string& pcx, std::streamoff position)
{
    InterruptedInput bytes(pcx);
    std::istream input(&bytes);
    eastwood::PcxFile image(input);  // Header and palette must parse successfully.
    bytes.interruptAt(std::streampos(position));
    try {
        (void)image.getSurface();
    } catch (const eastwood::Exception& error) {
        if (error.getLocation() == "decodeRLE" &&
            error.getMessage().starts_with("Incomplete PCX scan line"))
            return true;
        std::cerr << "Unexpected RLE read diagnostic: " << error.getMessage().c_str() << '\n';
        return false;
    }

    std::cerr << "Decoder accepted an interrupted RLE read\n";
    return false;
}

bool rejectsTruncation(const std::string& pcx, std::size_t size,
                       std::string_view label, std::string_view expected)
{
    // Model an interrupted write or copy of the same otherwise valid file.
    std::istringstream input(pcx.substr(0, size));
    try {
        eastwood::PcxFile image(input);
        (void)image.getSurface();
    } catch (const eastwood::Exception& error) {
        if (error.getLocation() == "PcxFile" && error.getMessage().starts_with(expected))
            return true;
        std::cerr << label << ": unexpected diagnostic: " << error.getMessage().c_str() << '\n';
        return false;
    }

    std::cerr << label << ": decoder accepted a truncated file\n";
    return false;
}

bool matchesPcxExport()
{
    constexpr int width = 65;
    constexpr int height = 3;
    eastwood::Palette colors;
    colors[193] = {11, 129, 254, 0};
    eastwood::Surface source(width, height, 8, colors);
    std::ranges::fill(source.row(0), uint8_t{193}); // High index and a split 63-pixel run.
    for (int x = 0; x < width; ++x)
        source.row(1)[x] = static_cast<uint8_t>(0xc0 + x % 63);
    source.row(2)[0] = 41;

    std::ostringstream out(std::ios::binary);
    if (!eastwood::PcxFile::savePCX(out, source))
        return false;
    const auto bytes = out.view();
    if (bytes.size() < 128 + 1 + 768 ||
        static_cast<unsigned char>(bytes[66]) != 66 ||
        static_cast<unsigned char>(bytes[bytes.size() - 769]) != 0x0c ||
        bytes.substr(128, 5) != std::string_view("\xff\xc1\xc2\xc1\0", 5))
        return false;

    std::istringstream input(out.str(), std::ios::binary);
    eastwood::PcxFile copy(input);
    const auto decoded = copy.getSurface();
    auto palette = decoded.palette();
    const auto color = palette[193];
    return decoded.width() == width && decoded.height() == height &&
           std::ranges::equal(decoded.pixels(), source.pixels()) &&
           color.r == 11 && color.g == 129 && color.b == 254;
}

} // namespace

int main()
{
    if (!matchesPcxExport()) {
        std::cerr << "PCX export did not preserve odd-width pixels or palette\n";
        return 1;
    }

    // A 2-by-1, 8-bit indexed PCX with two literal pixels and a palette.
    std::string pcx(128 + 2 + 1 + 768, '\0');
    pcx[0] = 0x0a;   // ZSoft signature
    pcx[1] = 5;      // Version 3.0
    pcx[2] = 1;      // Run-length encoding
    pcx[3] = 8;      // Bits per pixel
    pcx[8] = 1;      // Inclusive maximum x
    pcx[65] = 1;     // Color planes
    pcx[66] = 2;     // Bytes per scan line
    pcx[128] = 3;
    pcx[129] = 7;
    pcx[130] = 0x0c; // Palette marker

    std::istringstream stream(pcx);
    eastwood::PcxFile image(stream);
    const auto surface = image.getSurface();
    if (!stream.good() || stream.tellg() != std::streampos(130) || stream.gcount() != 1) {
        std::cerr << "Unexpected caller stream state after PCX decoding\n";
        return 1;
    }
    if (surface.width() != 2 || surface.height() != 1 || surface.bpp() != 8) {
        std::cerr << "Unexpected PCX surface dimensions or depth\n";
        return 1;
    }
    const auto pixels = surface.row(0);
    if (pixels.size() != 2 || pixels[0] != 3 || pixels[1] != 7) {
        std::cerr << "Unexpected PCX pixel indices\n";
        return 1;
    }

    // Ordinary compressed scan lines, including an escaped high color index.
    pcx[8] = 3;
    pcx[10] = 1;
    pcx[66] = 4;
    const std::string encoded{char(0xc3), char(9), char(12),
                              char(0xc1), char(0xc0), char(0xc3), char(21)};
    pcx.replace(128, 2, encoded);
    std::istringstream compressed(pcx);
    eastwood::PcxFile compressedImage(compressed);
    const auto decoded = compressedImage.getSurface();
    const auto decodedPixels = decoded.pixels();
    const uint8_t expected[] = {9, 9, 9, 12, 0xc0, 21, 21, 21};
    if (decoded.width() != 4 || decoded.height() != 2 ||
        !std::equal(std::begin(expected), std::end(expected), decodedPixels.begin(), decodedPixels.end())) {
        std::cerr << "Unexpected compressed PCX pixels\n";
        return 1;
    }
    if (!rejectsTruncation(pcx, 66, "Short header", "Invalid PCX dimensions") ||
        !rejectsTruncation(pcx, 128, "Header only", "Image data or palette missing") ||
        !rejectsTruncation(pcx, pcx.size() - 1, "Short palette",
                           "256-color palette marker missing"))
        return 1;
    // Interrupt the color byte of a repeat, then the start of the second row.
    if (!reportsInterruptedRleRead(pcx, 129) || !reportsInterruptedRleRead(pcx, 131))
        return 1;

}
