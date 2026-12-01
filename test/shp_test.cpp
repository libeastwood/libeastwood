#include <eastwood/ShpFile.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

using Pixels = std::array<uint8_t, 4>;

std::string makeShp(const Pixels& first, const Pixels& second)
{
    std::string bytes;
    const auto word = [&](uint16_t value) {
        bytes.push_back(static_cast<char>(value & 0xff));
        bytes.push_back(static_cast<char>(value >> 8));
    };
    constexpr uint16_t firstOffset = 2 + 4 * 2;
    constexpr uint16_t frameSize = 10 + 4;
    word(3);
    word(firstOffset);
    word(firstOffset + frameSize);
    word(firstOffset); // Frame 2 reuses frame 0, after a different image.
    word(firstOffset + 2 * frameSize);

    const auto frame = [&](const Pixels& pixels) {
        word(2); // Format2 pixels without outer Format80 compression.
        bytes.push_back(2); // Slices.
        word(2); // Width.
        bytes.push_back(2); // Height.
        word(frameSize);
        word(pixels.size());
        for (auto pixel : pixels)
            bytes.push_back(static_cast<char>(pixel));
    };
    frame(first);
    frame(second);
    return bytes;
}

std::string makeSingleShp(bool remap, bool compressed, bool earlyEnd = false)
{
    std::string bytes;
    const auto word = [&](uint16_t value) {
        bytes.push_back(static_cast<char>(value & 0xff));
        bytes.push_back(static_cast<char>(value >> 8));
    };
    const uint16_t format2Bytes = earlyEnd ? 3 : 4;
    const uint16_t frameBytes = 10 + (remap ? 16 : 0) + format2Bytes + (compressed ? 2 : 0);
    word(1); // Frame count.
    word(6); // Start of frame.
    word(6 + frameBytes);
    word((remap ? 1 : 0) | (compressed ? 0 : 2));
    bytes.push_back(2); // Slices.
    word(2); // Width.
    bytes.push_back(2); // Height.
    word(frameBytes);
    word(format2Bytes);
    if (remap)
        for (uint8_t i = 0; i < 16; ++i)
            bytes.push_back(static_cast<char>(32 + i));
    if (compressed)
        bytes.push_back(static_cast<char>(0x80 | format2Bytes)); // Format80 literal bytes.
    if (earlyEnd)
        bytes.append("\x01\0\0", 3); // Pixel followed by the Format2 end marker.
    else
        bytes.append("\x01\x02\x03\x04", 4);
    if (compressed)
        bytes.push_back(static_cast<char>(0x80)); // Format80 terminator.
    return bytes;
}

constexpr uint16_t wideFrameWidth = 512;
constexpr uint8_t wideFrameHeight = 129;

std::string makeLargeRemappedShp()
{
    constexpr auto pixelCount = static_cast<unsigned>(wideFrameWidth) * wideFrameHeight;
    std::string format2;
    for (unsigned remaining = pixelCount - 1; remaining > 0;) {
        const auto run = std::min(remaining, 255u);
        format2.push_back('\0');
        format2.push_back(static_cast<char>(run));
        remaining -= run;
    }
    format2.push_back('\x01');

    std::string bytes;
    const auto word = [&](uint16_t value) {
        bytes.push_back(static_cast<char>(value & 0xff));
        bytes.push_back(static_cast<char>(value >> 8));
    };
    const uint16_t frameBytes = 10 + 16 + format2.size();
    word(1); // Frame count.
    word(6); // Start of frame.
    word(6 + frameBytes);
    word(3); // Palette remap, no Format80 compression.
    bytes.push_back(static_cast<char>(wideFrameHeight));
    word(wideFrameWidth);
    bytes.push_back(static_cast<char>(wideFrameHeight));
    word(frameBytes);
    word(format2.size());
    for (uint8_t color = 0; color < 16; ++color)
        bytes.push_back(static_cast<char>(32 + color));
    bytes += format2;
    return bytes;
}

bool matchesFrame(const eastwood::Surface& surface, const Pixels& expected)
{
    if (surface.width() != 2 || surface.height() != 2 || surface.bpp() != 8)
        return false;
    const auto* pixels = static_cast<uint8_t*>(surface);
    if (!pixels)
        return false;
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            if (pixels[y * surface.pitch() + x] != expected[y * 2 + x])
                return false;
    return true;
}

bool matchesTileGrid(eastwood::ShpFile& sprite)
{
    constexpr std::array<uint32_t, 4> tiles{
        eastwood::TILE_NORMAL, eastwood::TILE_FLIPH,
        eastwood::TILE_FLIPV, eastwood::TILE_ROTATE,
    };
    constexpr std::array<uint8_t, 16> expected{
        1, 2, 3, 4,
        3, 4, 1, 2,
        2, 1, 4, 3,
        4, 3, 2, 1,
    };
    const auto viaArray = sprite.getSurfaceArray(2, 2, tiles.data());
    const auto viaArgs = sprite.getSurfaceArray(2, 2, tiles[0], tiles[1], tiles[2], tiles[3]);
    return viaArray.width() == 4 && viaArray.height() == 4 &&
           std::ranges::equal(viaArray.pixels(), expected) &&
           std::ranges::equal(viaArgs.pixels(), expected);
}

bool matchesReorderedCnCFrames()
{
    std::string bytes;
    const auto writeLittle = [&](uint32_t value, unsigned width) {
        for (unsigned i = 0; i < width; ++i)
            bytes.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    };
    const auto entry = [&](uint32_t offset, uint8_t format) {
        writeLittle((uint32_t{format} << 24) | offset, 4);
        writeLittle(0, 4); // No offset-based reference.
    };
    writeLittle(3, 2);
    writeLittle(0, 4);
    writeLittle(2, 2);
    writeLittle(2, 2);
    writeLittle(0, 4);
    constexpr uint32_t dataStart = 14 + 5 * 8;
    entry(dataStart + 6, 0x80);
    entry(dataStart + 12, 0x20);
    entry(dataStart, 0x80);
    entry(dataStart + 17, 0);
    entry(0, 0);
    bytes.append("\x84\x09\x0a\x0b\x0c\x80", 6); // Frame 2.
    bytes.append("\x84\x01\x02\x03\x04\x80", 6); // Frame 0.
    bytes.append("\x01\x07\x80\0\0", 5); // Frame 1: XOR pixel 0 with 7.

    std::istringstream input(bytes, std::ios::binary);
    eastwood::ShpFile sprite(input, eastwood::Palette{}, eastwood::SHP_CNC);
    return matchesFrame(sprite.getSurface(1), Pixels{6, 2, 3, 4}) &&
           matchesFrame(sprite.getSurface(2), Pixels{9, 10, 11, 12}) &&
           matchesFrame(sprite.getSurface(0), Pixels{1, 2, 3, 4});
}

bool matchesDuneShpExport()
{
    class NonSeekableOutput : public std::stringbuf {
        pos_type seekoff(off_type, std::ios::seekdir, std::ios::openmode) override
        {
            return pos_type(off_type(-1));
        }

        pos_type seekpos(pos_type, std::ios::openmode) override
        {
            return pos_type(off_type(-1));
        }
    };

    eastwood::Palette palette;
    std::array frames{
        eastwood::Surface(400, 100, 8, palette),
        eastwood::Surface(400, 100, 8, palette),
        eastwood::Surface(64, 32, 8, palette),
    };
    uint32_t noise = 0x6d2b79f5;
    for (auto& frame : std::span(frames).first(2)) {
        for (auto& pixel : frame.pixels()) {
            noise ^= noise << 13;
            noise ^= noise >> 17;
            noise ^= noise << 5;
            pixel = static_cast<uint8_t>(1 + noise % 255);
        }
    }
    std::ranges::fill(frames[2].pixels().first(1024), uint8_t{23}); // Long LCW run.

    NonSeekableOutput target;
    std::ostream output(&target);
    if (!eastwood::ShpFile::saveDuneSHP(output, frames))
        return false;

    const auto bytes = target.str();
    if (bytes.size() <= 65535)
        return false;
    const auto offsetAt = [&](unsigned index) {
        const auto* p = reinterpret_cast<const unsigned char*>(bytes.data() + 2 + 4 * index);
        return 2u + p[0] + (uint32_t{p[1]} << 8) +
               (uint32_t{p[2]} << 16) + (uint32_t{p[3]} << 24);
    };
    if (offsetAt(0) != 18 || offsetAt(3) != bytes.size() ||
        offsetAt(2) <= 65535 || offsetAt(2) >= bytes.size() ||
        bytes[offsetAt(0)] != 2 || bytes[offsetAt(2)] != 0)
        return false;

    std::istringstream input(bytes, std::ios::binary);
    eastwood::ShpFile sprite(input, palette);
    if (sprite.size() != frames.size())
        return false;
    for (const uint16_t index : {2, 0, 1, 2}) {
        const auto decoded = sprite.getSurface(index);
        const auto& expected = frames[index];
        if (decoded.width() != expected.width() || decoded.height() != expected.height() ||
            !std::ranges::equal(decoded.pixels(), expected.pixels()))
            return false;
    }
    return true;
}

bool matchesCnCFrames(const char* path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
        return false;
    eastwood::ShpFile sprite(input, eastwood::Palette{}, eastwood::SHP_CNC);
    if (sprite.size() != 165)
        return false;
    struct ExpectedFrame {
        uint16_t index;
        uint64_t hash;
    };
    constexpr ExpectedFrame frames[] = {
        { 1, 0xaab43caa44f66329ULL },
        { 2, 0x57292634be59ecaeULL },
        { 13, 0x71b3f15d5b40048eULL },
        { 163, 0xe8f387fff4b20914ULL },
        { 164, 0x4cffb6ec5256b1d3ULL },
        { 0, 0x49c50cd9b56258bfULL },
        { 14, 0xbbf69b6a9cd2015bULL },
        { 75, 0x21735217ec7eb31aULL },
        { 120, 0x60eaecbd7be77733ULL },
        { 160, 0xcf2de36ddc3ab916ULL },
    };
    for (const auto& key : frames) {
        const auto frame = sprite.getSurface(key.index);
        if (frame.width() != 50 || frame.height() != 39 ||
            frame.bpp() != 8 || frame.pixels().size() != 50 * 39)
            return false;
        uint64_t pixelHash = 14695981039346656037ULL;
        for (const auto pixel : frame.pixels())
            pixelHash = (pixelHash ^ pixel) * 1099511628211ULL;
        if (pixelHash != key.hash)
            return false;
    }
    // Compare every frame in sequence with the independent decoder.
    uint64_t animationHash = 14695981039346656037ULL;
    for (uint16_t i = 0; i < sprite.size(); ++i) {
        const auto frame = sprite.getSurface(i);
        for (const auto pixel : frame.pixels())
            animationHash = (animationHash ^ pixel) * 1099511628211ULL;
    }
    return animationHash == 0x68691dfb1c5c8687ULL;
}

} // namespace

int main(int argc, char** argv)
{
    if (!matchesDuneShpExport()) {
        std::cerr << "Dune II SHP export did not round-trip\n";
        return 1;
    }
    if (!matchesReorderedCnCFrames()) {
        std::cerr << "Unexpected pixels in physically reordered C&C SHP frames\n";
        return 1;
    }

    if (argc == 2 && !matchesCnCFrames(argv[1])) {
        std::cerr << "Unexpected pixels in C&C SHP frame\n";
        return 1;
    }

    constexpr Pixels first{1, 2, 3, 4}, second{5, 0, 2, 8};
    constexpr Pixels expectedSecond{5, 0, 0, 8};
    std::istringstream input(makeShp(first, second), std::ios::binary);
    eastwood::ShpFile sprite(input, eastwood::Palette{});
    if (sprite.size() != 3 ||
        !matchesFrame(sprite.getSurface(2), first) ||
        !matchesFrame(sprite.getSurface(1), expectedSecond) ||
        !matchesFrame(sprite.getSurface(0), first) ||
        !matchesFrame(sprite.getSurface(2), first)) {
        std::cerr << "Unexpected pixels in shared or out-of-order SHP frames\n";
        return 1;
    }

    if (!matchesTileGrid(sprite)) {
        std::cerr << "Unexpected pixels in SHP tile transforms\n";
        return 1;
    }

    for (const bool remap : {false, true}) {
        for (const bool compressed : {false, true}) {
            std::istringstream input(makeSingleShp(remap, compressed), std::ios::binary);
            eastwood::ShpFile image(input, eastwood::Palette{});
            const auto expected = remap ? Pixels{33, 34, 35, 36} : Pixels{1, 2, 3, 4};
            if (!matchesFrame(image.getSurface(0), expected)) {
                std::cerr << "Unexpected SHP pixels (remap=" << remap
                          << ", Format80=" << compressed << ")\n";
                return 1;
            }
        }
    }
    for (const bool compressed : {false, true}) {
        std::istringstream input(makeSingleShp(false, compressed, true), std::ios::binary);
        eastwood::ShpFile image(input, eastwood::Palette{});
        if (!matchesFrame(image.getSurface(0), Pixels{1, 0, 0, 0})) {
            std::cerr << "Unexpected SHP pixels after Format2 end marker\n";
            return 1;
        }
    }
    std::istringstream largeInput(makeLargeRemappedShp(), std::ios::binary);
    eastwood::ShpFile largeImage(largeInput, eastwood::Palette{});
    const auto surface = largeImage.getSurface(0);
    const auto pixels = surface.pixels();
    if (surface.width() != wideFrameWidth || surface.height() != wideFrameHeight ||
        pixels.size() != static_cast<std::size_t>(wideFrameWidth) * wideFrameHeight ||
        !std::ranges::all_of(pixels.first(pixels.size() - 1), [](auto pixel) { return pixel == 32; }) ||
        pixels.back() != 33) {
        std::cerr << "Unexpected palette remap for an SHP frame above 65535 pixels\n";
        return 1;
    }
}
