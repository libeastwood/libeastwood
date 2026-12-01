#ifndef EASTWOOD_TMPFILE_H
#define EASTWOOD_TMPFILE_H

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <span>
#include <vector>

#include "eastwood/Surface.h"

namespace eastwood {

// Tiberian Dawn and Red Alert 24x24 indexed terrain tile sets.
class TmpFile {
public:
    explicit TmpFile(std::istream& input);

    [[nodiscard]] std::size_t size() const noexcept { return _index.size(); }
    [[nodiscard]] uint16_t widthInTiles() const noexcept { return _columns; }
    [[nodiscard]] uint16_t heightInTiles() const noexcept { return _rows; }
    [[nodiscard]] Surface getTile(std::size_t tile, const Palette& palette) const;
    [[nodiscard]] Surface getSurface(const Palette& palette) const;

private:
    [[nodiscard]] std::span<const uint8_t> tilePixels(std::size_t tile) const;
    uint16_t _columns = 0;
    uint16_t _rows = 0;
    std::vector<uint8_t> _index;
    std::vector<uint8_t> _pixels;
};

} // namespace eastwood

#endif
