#include <eastwood/Decode.h>
#include <eastwood/GraphicsCompression.h>
#include <eastwood/ShpFile.h>

#include <algorithm>
#include <array>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

class Format80Decoder : public eastwood::Decode {
public:
    using eastwood::Decode::decode80Size;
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

bool checkFormat80(std::span<const uint8_t> input, std::span<const uint8_t> expected)
{
    const auto encoded = eastwood::encodeFormat80(input);
    if (!std::ranges::equal(encoded, expected))
        return false;
    std::vector<uint8_t> output(input.size());
    std::istringstream stream(asString(encoded), std::ios::binary);
    return Format80Decoder::decode80Size(stream, output, encoded.size()) == input.size() &&
           std::ranges::equal(output, input);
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
    if (!matchesFormat2() || !matchesFormat80()) {
        std::cerr << "Graphics compression did not round-trip\n";
        return 1;
    }
}
