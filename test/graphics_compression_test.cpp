#include <eastwood/Decode.h>
#include <eastwood/Exception.h>
#include <eastwood/GraphicsCompression.h>
#include <eastwood/ShpFile.h>
#include <eastwood/WsaFile.h>

#include <algorithm>
#include <array>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

class CompressionDecoder : public eastwood::Decode {
public:
    using eastwood::Decode::decode80Size;
    using eastwood::Decode::decode40;
};

std::string asString(std::span<const uint8_t> bytes)
{
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

bool matchesFormat2()
{
    std::vector<uint8_t> pixels(264);
    pixels.front() = 42;
    pixels.back() = 17;
    const std::vector<uint8_t> expected{42, 0, 255, 0, 7, 17};
    const auto encoded = eastwood::encodeFormat2(pixels);
    if (!eastwood::encodeFormat2({}).empty() || encoded != expected)
        return false;

    // A single 22×12 Dune II SHP frame carrying both encodings.
    const auto packed = eastwood::encodeFormat80(encoded);
    std::string shp;
    const auto word = [&](uint16_t value) {
        shp.push_back(static_cast<char>(value & 0xff));
        shp.push_back(static_cast<char>(value >> 8));
    };
    const auto frameBytes = static_cast<uint16_t>(10 + packed.size());
    word(1);
    word(6);
    word(6 + frameBytes);
    word(0); // A Format80-compressed Format2 stream.
    shp.push_back(12);
    word(22);
    shp.push_back(12);
    word(frameBytes);
    word(encoded.size());
    shp += asString(packed);

    std::istringstream input(shp, std::ios::binary);
    eastwood::ShpFile sprite(input, eastwood::Palette{});
    const auto image = sprite.getSurface(0);
    return image.width() == 22 && image.height() == 12 &&
           std::ranges::equal(image.pixels(), pixels);
}

bool matchesFormat40()
{
    const std::vector<uint8_t> previous(33500, 0x5a);
    auto next = previous;
    const auto xorPixel = [&](std::size_t pos, uint8_t value) { next[pos] ^= value; };
    xorPixel(1, 0x07);
    for (std::size_t i = 2; i != 6; ++i)
        xorPixel(i, 0x06);
    for (std::size_t i = 33006; i != 33266; ++i)
        xorPixel(i, 0x32);
    for (std::size_t i = 0; i < 128; ++i)
        xorPixel(33266 + i, static_cast<uint8_t>(i + 1));

    std::vector<uint8_t> expected{
        0x81, 0x01, 0x07, 0x00, 0x04, 0x06, // Short skip, copy, fill.
        0x80, 0xff, 0x7f, 0x80, 0xe9, 0x00, // A split 33,000-pixel skip.
        0x80, 0x04, 0xc1, 0x32,             // Extended 260-pixel fill.
        0x80, 0x80, 0x80,                   // Extended 128-pixel copy.
    };
    for (unsigned value = 1; value <= 128; ++value)
        expected.push_back(static_cast<uint8_t>(value));
    expected.insert(expected.end(), {0x80, 0, 0});

    const auto delta = eastwood::encodeFormat40(previous, next);
    const std::vector<uint8_t> stop{0x80, 0, 0};
    if (delta != expected || eastwood::encodeFormat40({}, {}) != stop ||
        eastwood::encodeFormat40(next, next) != stop)
        return false;
    auto decoded = previous;
    if (CompressionDecoder::decode40(delta, decoded) != 33394 || decoded != next)
        return false;
    try {
        auto invalid = eastwood::encodeFormat40({}, next);
        (void)invalid;
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

bool matchesWideFormat40()
{
    for (const std::size_t n : {511u,512u,513u,1024u,16383u}) {
        std::vector<uint8_t> data(2*n+10,0x6a), expected=data;
        std::vector<uint8_t> delta;
        const auto command = [&](unsigned word) {
            delta.push_back(0x80);
            delta.push_back(static_cast<uint8_t>(word));
            delta.push_back(static_cast<uint8_t>(word>>8));
        };
        delta.push_back(0x83); // skip three bytes
        command(0xc000u | static_cast<unsigned>(n));
        delta.push_back(0xbc);
        command(0x8000u | static_cast<unsigned>(n));
        for (std::size_t i=0;i<n;++i) {
            delta.push_back(static_cast<uint8_t>(i*37));
            expected[3+i] ^= 0xbc;
            expected[3+n+i] ^= delta.back();
        }
        command(0);
        if (CompressionDecoder::decode40(delta,data)!=2*n+3 || data!=expected)
            return false;
        auto invalid=delta;
        invalid.resize(6+n/2); // incomplete extended literal command
        try {
            CompressionDecoder::decode40(invalid,data);
            return false;
        } catch (const eastwood::Exception&) {}
    }
    return true;
}

bool matchesWideFormat80()
{
    for (const std::size_t period : {2u,4u,8u,16u,32u}) {
        for (const std::size_t n : {127u,128u,513u,2048u,2049u,65535u}) {
            std::vector<uint8_t> encoded{static_cast<uint8_t>(0x80|period)};
            for (std::size_t i=0;i<period;++i)
                encoded.push_back(static_cast<uint8_t>(i*37+1));
            encoded.insert(encoded.end(),{0xff,static_cast<uint8_t>(n),
                static_cast<uint8_t>(n>>8),0,0,0x80});
            std::vector<uint8_t> output(n+period+8,0x5a);
            std::istringstream stream(asString(encoded),std::ios::binary);
            if (CompressionDecoder::decode80Size(stream,std::span(output).subspan(3,n+period),
                                                  encoded.size())!=n+period)
                return false;
            for (std::size_t i=0;i<n+period;++i)
                if (output[i+3]!=encoded[1+i%period]) return false;
            if (output[2]!=0x5a || output[n+period+3]!=0x5a) return false;
        }
    }
    return true;
}

bool matchesGeneratedWsa()
{
    std::array<uint8_t, 16> start{}, first{}, second{};
    first.fill(5);
    second = first;
    second[1] = 34;
    second[12] = 128;
    const auto packDelta = [](auto& from, auto& to) {
        return eastwood::encodeFormat80(eastwood::encodeFormat40(from, to));
    };
    const auto data1 = packDelta(start, first);
    const auto data2 = packDelta(first, second);

    // Embedded-palette WSA header. Listed offsets exclude the palette bytes.
    std::string bytes;
    const auto little = [&](uint32_t value, unsigned size) {
        for (unsigned i = 0; i < size; ++i)
            bytes.push_back(static_cast<char>((value >> (i * 8)) & 0xff));
    };
    for (auto word : {2, 0, 0, 4, 4})
        little(word, 2);
    little(1024, 4);
    constexpr unsigned firstOffset = 14 + 4 * 4;
    little(firstOffset, 4);
    little(firstOffset + data1.size(), 4);
    little(firstOffset + data1.size() + data2.size(), 4);
    little(0, 4);
    bytes.append(768, '\0');
    bytes += asString(data1);
    bytes += asString(data2);

    std::istringstream input(bytes, std::ios::binary);
    const eastwood::WsaFile animation(input);
    const auto firstDecoded = animation.getSurface(0);
    const auto secondDecoded = animation.getSurface(1);
    return animation.size() == 2 && firstDecoded.width() == 4 &&
           firstDecoded.height() == 4 && std::ranges::equal(firstDecoded.pixels(), first) &&
           std::ranges::equal(secondDecoded.pixels(), second);
}

bool checkFormat80(std::span<const uint8_t> input, std::span<const uint8_t> expected)
{
    const auto encoded = eastwood::encodeFormat80(input);
    if (!std::ranges::equal(encoded, expected))
        return false;
    std::vector<uint8_t> output(input.size());
    std::istringstream stream(asString(encoded), std::ios::binary);
    return CompressionDecoder::decode80Size(stream, output, encoded.size()) == input.size() &&
           std::ranges::equal(output, input);
}

bool copiesLongFormat80Pattern()
{
    // Copy 65,535 bytes from a prior three-byte motif, including the
    // partially filled final growth step.
    const std::array<uint8_t, 10> encoded{0x83, 4, 17, 92, 0xff, 0xff, 0xff, 0, 0, 0x80};
    std::istringstream input(asString(encoded), std::ios::binary);
    std::vector<uint8_t> output(65538);
    if (CompressionDecoder::decode80Size(input, output, encoded.size()) != output.size())
        return false;
    for (std::size_t i = 0; i < output.size(); ++i)
        if (output[i] != encoded[1 + i % 3])
            return false;
    return true;
}

bool matchesFormat80Backrefs()
{
    // Nonuniform data: a short relative copy followed by unique literals.
    const std::array<uint8_t, 20> relative{
        1, 2, 3, 4, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
    };
    std::vector<uint8_t> expected{0x84, 1, 2, 3, 4, 0x10, 4, 0x8c};
    expected.insert(expected.end(), relative.begin() + 8, relative.end());
    expected.push_back(0x80);
    if (!checkFormat80(relative, expected))
        return false;

    std::array<uint8_t, 42> shortAbsolute;
    for (std::size_t i = 0; i < shortAbsolute.size(); ++i)
        shortAbsolute[i] = static_cast<uint8_t>(i % 4 + 1);
    const std::array<uint8_t, 9> shortCopy{0x84, 1, 2, 3, 4, 0xe3, 0, 0, 0x80};
    if (!checkFormat80(shortAbsolute, shortCopy))
        return false;

    std::vector<uint8_t> absolute(300);
    for (std::size_t i = 0; i < absolute.size(); ++i)
        absolute[i] = static_cast<uint8_t>(i % 5 + 1);
    const std::array<uint8_t, 12> longCopy{0x85, 1, 2, 3, 4, 5, 0xff, 0x27, 0x01, 0, 0, 0x80};
    return checkFormat80(absolute, longCopy);
}

bool matchesFormat80()
{
    if (!checkFormat80({}, std::array<uint8_t, 1>{0x80}))
        return false;
    const std::vector<uint8_t> repeats(65536, 42);
    if (!checkFormat80(repeats, std::array<uint8_t, 7>{0xfe, 0xff, 0xff, 42, 0x81, 42, 0x80}))
        return false;

    std::array<uint8_t, 64> mixed;
    for (std::size_t i = 0; i < mixed.size(); ++i)
        mixed[i] = static_cast<uint8_t>(i ^ 0xaa);
    std::vector<uint8_t> literals{0xbf};
    literals.insert(literals.end(), mixed.begin(), mixed.begin() + 63);
    literals.insert(literals.end(), {0x81, mixed.back(), 0x80});
    return checkFormat80(mixed, literals);
}

} // namespace

int main()
{
    if (!matchesFormat2() || !matchesFormat40() || !matchesFormat80() || !copiesLongFormat80Pattern() || !matchesFormat80Backrefs() || !matchesGeneratedWsa() || !matchesWideFormat40() || !matchesWideFormat80()) {
        std::cerr << "Graphics compression did not round-trip\n";
        return 1;
    }
}
