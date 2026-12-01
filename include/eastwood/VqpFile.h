#ifndef EASTWOOD_VQPFILE_H
#define EASTWOOD_VQPFILE_H

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <vector>

#include "eastwood/Palette.h"

namespace eastwood {

enum class VqpColorMetric {
    Rgb,
    RedMean,
};

// Indexed color blending tables used by Westwood video assets.
class VqpFile {
public:
    // Accept a counted set of triangular VQP tables, or one raw 256x256 table.
    explicit VqpFile(std::istream& stream);
    // Build one symmetric table using nearest RGB color with a stable tie break.
    explicit VqpFile(Palette palette);
    // RedMean uses the channel weights from the OmniBlade codec branch.
    VqpFile(const Palette& palette, VqpColorMetric metric);

    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] uint8_t getAverage(uint8_t first, uint8_t second, std::size_t table = 0) const;

private:
    std::size_t _tableBytes;
    std::vector<uint8_t> _tables;
};

} // namespace eastwood

#endif
