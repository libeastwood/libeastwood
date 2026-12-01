#include "eastwood/TmpFile.h"

#include <algorithm>
#include <array>
#include <istream>
#include <limits>

#include "eastwood/Exception.h"

namespace eastwood {

namespace {

constexpr std::size_t edge = 24;
constexpr std::size_t tileBytes = edge * edge;
constexpr uint8_t blankTile = 0xff;
constexpr std::size_t tdHeaderBytes = 32;
constexpr std::size_t raHeaderBytes = 40;

} // namespace

TmpFile::TmpFile(std::istream& input)
{
    const auto begin = input.tellg();
    input.seekg(0, std::ios::end);
    const auto end = input.tellg();
    input.seekg(begin);
    if (!input || begin < 0 || end < begin || end - begin < static_cast<std::streamoff>(tdHeaderBytes))
        throw Exception(LOG_ERROR, "TmpFile", "Incomplete TMP file");
    const auto fileBytes = static_cast<uint64_t>(end - begin);

    std::array<unsigned char, raHeaderBytes> header;
    if (!input.read(reinterpret_cast<char*>(header.data()), tdHeaderBytes))
        throw Exception(LOG_ERROR, "TmpFile", "Incomplete TMP header");
    const auto word = [&](std::size_t at) {
        return static_cast<uint16_t>(header[at] | (uint16_t{header[at + 1]} << 8));
    };
    const auto dword = [&](std::size_t at) {
        return uint32_t{word(at)} | (uint32_t{word(at + 2)} << 16);
    };

    if (word(0) != edge || word(2) != edge)
        throw Exception(LOG_ERROR, "TmpFile", "TMP tiles must be 24x24");
    const auto count = dword(4);

    uint32_t dataOffset;
    uint32_t indexOffset;
    if (dword(8) == fileBytes && dword(12) == tdHeaderBytes) {
        if (count > std::numeric_limits<uint16_t>::max())
            throw Exception(LOG_ERROR, "TmpFile", "Too many Tiberian Dawn TMP tiles");
        _columns = static_cast<uint16_t>(count);
        _rows = 1;
        dataOffset = dword(12);
        indexOffset = dword(28);
    } else if (dword(12) == fileBytes && dword(16) == raHeaderBytes) {
        if (!input.read(reinterpret_cast<char*>(header.data() + tdHeaderBytes),
                        raHeaderBytes - tdHeaderBytes))
            throw Exception(LOG_ERROR, "TmpFile", "Incomplete Red Alert TMP header");
        _columns = word(8);
        _rows = word(10);
        dataOffset = dword(16);
        indexOffset = dword(36);
    } else {
        throw Exception(LOG_ERROR, "TmpFile", "Unsupported TMP header");
    }

    if (count == 0 || uint32_t{_columns} * _rows != count ||
        indexOffset < dataOffset || uint64_t{indexOffset} + count > fileBytes)
        throw Exception(LOG_ERROR, "TmpFile", "Invalid TMP tile directory");
    _index.resize(count);
    input.seekg(begin + static_cast<std::streamoff>(indexOffset));
    if (!input.read(reinterpret_cast<char*>(_index.data()), _index.size()))
        throw Exception(LOG_ERROR, "TmpFile", "Incomplete TMP tile directory");

    std::size_t storedTiles = 0;
    for (const auto index : _index)
        if (index != blankTile)
            storedTiles = std::max(storedTiles, std::size_t{index} + 1);
    if (storedTiles * tileBytes > indexOffset - dataOffset)
        throw Exception(LOG_ERROR, "TmpFile", "TMP tile pixels are missing");
    _pixels.resize(storedTiles * tileBytes);
    input.seekg(begin + static_cast<std::streamoff>(dataOffset));
    if (!_pixels.empty() && !input.read(reinterpret_cast<char*>(_pixels.data()), _pixels.size()))
        throw Exception(LOG_ERROR, "TmpFile", "Incomplete TMP tile pixels");
}

std::span<const uint8_t> TmpFile::tilePixels(std::size_t tile) const
{
    const auto index = _index.at(tile);
    if (index == blankTile)
        return {};
    return std::span(_pixels).subspan(std::size_t{index} * tileBytes, tileBytes);
}

Surface TmpFile::getTile(std::size_t tile, const Palette& palette) const
{
    const auto pixels = tilePixels(tile);
    Surface result(edge, edge, 8, palette);
    std::ranges::copy(pixels, result.pixels().begin());
    return result;
}

Surface TmpFile::getSurface(const Palette& palette) const
{
    Surface result(static_cast<int32_t>(_columns * edge), static_cast<int32_t>(_rows * edge), 8, palette);
    for (std::size_t tile = 0; tile < _index.size(); ++tile) {
        const auto pixels = tilePixels(tile);
        if (pixels.empty())
            continue;
        const auto x = tile % _columns * edge;
        const auto y = tile / _columns * edge;
        for (std::size_t row = 0; row < edge; ++row)
            std::ranges::copy(pixels.subspan(row * edge, edge), result.row(y + row).begin() + x);
    }
    return result;
}

} // namespace eastwood
