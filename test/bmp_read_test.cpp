#include <eastwood/BmpFile.h>
#include <eastwood/Exception.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool valid, const char* context)
{
    if (!valid)
        throw std::runtime_error(context);
}
void word(std::string& s, std::size_t at, uint32_t n)
{
    for (int i=0;i<4;++i)
        s[at + i] = static_cast<char>(n >> (i * 8));
}
std::string makeBMP(const eastwood::Surface& in)
{
    auto& writable = const_cast<eastwood::Surface&>(in);
    std::ostringstream stream(std::ios::binary);
    require(writable.saveBMP(stream), "BMP export failed");
    return stream.str();
}
eastwood::Surface parse(const std::string& bytes)
{
    std::istringstream stream(bytes, std::ios::binary);
    return eastwood::BmpFile(stream).getSurface();
}
bool rejects(std::string bytes)
{
    try {
        (void)parse(bytes);
    } catch (const eastwood::Exception&) {
        return true;
    }
    return false;
}
void check(int width, int height, int bpp)
{
    eastwood::Palette palette(bpp == 8 ? 256 : 0);
    if (bpp == 8)
        for (int i=0;i<256;++i)
            palette[i] = {static_cast<uint8_t>(7*i),static_cast<uint8_t>(11*i),
                          static_cast<uint8_t>(13*i),0};
    eastwood::Surface image(width,height,static_cast<uint8_t>(bpp),palette);
    for (int y=0;y<height;++y) {
        auto pixels=image.row(y);
        for (std::size_t i=0;i<pixels.size();++i)
            pixels[i] = static_cast<uint8_t>(i*53 + y*31);
    }
    const auto bmp=makeBMP(image);
    const auto result=parse(bmp);
    require(result.width()==width && result.height()==height && result.bpp()==bpp,
            "BMP round-trip dimensions");
    require(std::ranges::equal(result.pixels(),image.pixels()), "BMP round-trip pixels");
    require(result.palette().size()==palette.size(), "BMP palette length");
    for (int i=0;i<palette.size();++i) {
        auto a=palette[i],b=result.palette()[static_cast<uint16_t>(i)];
        require(a.r==b.r && a.g==b.g && a.b==b.b, "BMP palette RGB order");
    }

    // BMP rows can be stored top-down with a negative signed height.
    std::string top=bmp;
    word(top,22,static_cast<uint32_t>(-height));
    const std::size_t offset=static_cast<uint8_t>(top[10]) |
                            (std::size_t(static_cast<uint8_t>(top[11]))<<8) |
                            (std::size_t(static_cast<uint8_t>(top[12]))<<16);
    const std::size_t stride=(std::size_t(width)*(bpp/8)+3)&~std::size_t{3};
    for (int y=0;y<height;++y)
        std::copy_n(bmp.data()+offset+std::size_t(height-1-y)*stride,stride,
                    top.data()+offset+std::size_t(y)*stride);
    const auto fromTop = parse(top);
    require(std::ranges::equal(fromTop.pixels(),image.pixels()),
            "Top-down BMP scanline order");

    // DIB extensions must not be mistaken for color table entries.
    std::string extended=bmp;
    extended.insert(54,16,'\0');
    word(extended,14,56);
    word(extended,10,static_cast<uint32_t>(offset+16));
    word(extended,2,static_cast<uint32_t>(extended.size()));
    const auto fromExtended = parse(extended);
    require(std::ranges::equal(fromExtended.pixels(),image.pixels()),
            "Extended BMP header");

    auto malformed=bmp;
    malformed[0]='X';
    require(rejects(malformed),"Signature validation");
    malformed=bmp;
    word(malformed,30,1);
    require(rejects(malformed),"Compression validation");
    malformed=bmp;
    malformed[28]=16;
    require(rejects(malformed),"Pixel depth validation");
    malformed=bmp;
    word(malformed,10,1);
    require(rejects(malformed),"Offset validation");
    malformed=bmp;
    malformed.resize(malformed.size()-1);
    require(rejects(malformed),"Truncation detection");
    malformed=bmp;
    word(malformed,18,0x7fffffff);
    require(rejects(malformed),"Huge width rejection");
}
}
int main()
{
    try {
        for (const int w : {1,2,3,4,7,15,16,17,31,32,33,64,129})
            for (const int h : {1,2,7})
                for (const int bpp : {8,24})
                    check(w,h,bpp);
        std::cout << "BMP import: 78 RGB24/indexed round-trips and malformed file cases passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
