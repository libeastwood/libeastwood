#include "eastwood/VqpFile.h"

#include <algorithm>
#include <array>
#include <istream>
#include <limits>
#include <stdexcept>

#include "eastwood/Exception.h"

namespace eastwood {

namespace {

constexpr std::size_t colors = 256;
constexpr std::size_t fullBytes = colors * colors;
constexpr std::size_t triangularBytes = colors * (colors + 1) / 2;

constexpr std::size_t triangularIndex(unsigned first, unsigned second)
{
    const auto high = std::max(first, second);
    return high * (high + 1) / 2 + std::min(first, second);
}

} // namespace

VqpFile::VqpFile(std::istream& stream) : _tableBytes(triangularBytes)
{
    const auto start = stream.tellg();
    stream.seekg(0, std::ios::end);
    const auto end = stream.tellg();
    stream.seekg(start);
    if (!stream || start < 0 || end < start || end - start < 4)
        throw Exception(LOG_ERROR, "VqpFile", "Unable to read VQP file size");

    const auto fileBytes = static_cast<uint64_t>(end - start);
    auto payloadBytes = fileBytes;
    if (fileBytes == fullBytes) {
        _tableBytes = fullBytes;
    } else {
        std::array<unsigned char, 4> header;
        if (!stream.read(reinterpret_cast<char*>(header.data()), header.size()))
            throw Exception(LOG_ERROR, "VqpFile", "Incomplete VQP table count");
        const auto count = uint32_t{header[0]} | (uint32_t{header[1]} << 8) |
                           (uint32_t{header[2]} << 16) | (uint32_t{header[3]} << 24);
        payloadBytes = fileBytes - header.size();
        if (count == 0 || payloadBytes != uint64_t{count} * triangularBytes)
            throw Exception(LOG_ERROR, "VqpFile", "VQP table count does not match file size");
    }
    if (payloadBytes > _tables.max_size() ||
        payloadBytes > static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max()))
        throw Exception(LOG_ERROR, "VqpFile", "VQP file is too large");
    _tables.resize(static_cast<std::size_t>(payloadBytes));
    if (!stream.read(reinterpret_cast<char*>(_tables.data()), static_cast<std::streamsize>(payloadBytes)))
        throw Exception(LOG_ERROR, "VqpFile", "Incomplete VQP table data");
}

VqpFile::VqpFile(Palette palette) : VqpFile(palette, VqpColorMetric::Rgb)
{}

VqpFile::VqpFile(const Palette& palette, VqpColorMetric metric) : _tableBytes(triangularBytes)
{
    if (palette.size() != colors)
        throw Exception(LOG_ERROR, "VqpFile", "VQP generation requires a 256-color palette");
    std::array<Color, colors> rgb;
    for (unsigned index = 0; index < colors; ++index)
        rgb[index] = palette[index];

    _tables.resize(triangularBytes);
    const auto generate = [&]<bool redMean> {
        for (unsigned first = 0; first < colors; ++first) {
            for (unsigned second = 0; second <= first; ++second) {
                const auto r = (int{rgb[first].r} + rgb[second].r) / 2;
                const auto g = (int{rgb[first].g} + rgb[second].g) / 2;
                const auto b = (int{rgb[first].b} + rgb[second].b) / 2;
                int bestDistance = std::numeric_limits<int>::max();
                uint8_t best = 0;
                for (unsigned candidate = 0; candidate < colors; ++candidate) {
                    const int dr = rgb[candidate].r - r;
                    const int dg = rgb[candidate].g - g;
                    const int db = rgb[candidate].b - b;
                    const int distance = [&] {
                        if constexpr (redMean) {
                            // Squared integer red-mean distance. The square root
                            // in the original does not change candidate ordering.
                            const int mean = (r + rgb[candidate].r) / 2;
                            return ((512 + mean) * dr * dr >> 8) + 4 * dg * dg +
                                   ((767 - mean) * db * db >> 8);
                        }
                        return dr * dr + dg * dg + db * db;
                    }();
                    if (distance < bestDistance) {
                        bestDistance = distance;
                        best = static_cast<uint8_t>(candidate);
                        if (distance == 0)
                            break;
                    }
                }
                _tables[triangularIndex(first, second)] = best;
            }
        }
    };
    switch (metric) {
    case VqpColorMetric::Rgb:
        generate.operator()<false>();
        break;
    case VqpColorMetric::RedMean:
        generate.operator()<true>();
        break;
    default:
        throw std::invalid_argument("Unknown VQP color metric");
    }
}

std::size_t VqpFile::size() const noexcept
{
    return _tables.size() / _tableBytes;
}

uint8_t VqpFile::getAverage(uint8_t first, uint8_t second, std::size_t table) const
{
    if (table >= size())
        throw std::out_of_range("VQP table index out of range");
    const auto index = _tableBytes == fullBytes ? first * colors + second : triangularIndex(first, second);
    return _tables[table * _tableBytes + index];
}

} // namespace eastwood
