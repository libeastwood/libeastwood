#ifndef EASTWOOD_BMPFILE_H
#define EASTWOOD_BMPFILE_H

#include <istream>
#include "eastwood/Surface.h"

namespace eastwood {

// Uncompressed Windows BMP reader. Returns a top-down Surface with RGB24
// pixels or 8-bit palette indices, matching Surface::saveBMP().
class BmpFile {
public:
    explicit BmpFile(std::istream& input) noexcept : _input(input) {}
    [[nodiscard]] Surface getSurface();

private:
    std::istream& _input;
};

} // namespace eastwood
#endif
