#ifndef EASTWOOD_TEST_GRAPHICS_REFERENCE_H
#define EASTWOOD_TEST_GRAPHICS_REFERENCE_H

#include <eastwood/GraphicsCompression.h>
#include <eastwood/Palette.h>

namespace eastwood {
std::vector<uint8_t> encodeFormat80ScalarReference(std::span<const uint8_t>);
void superXbrScale2xReference(const uint8_t*, uint8_t*, int, int, bool, Palette&);
void superXbrScale2x(const uint8_t*, uint8_t*, int, int, bool, Palette&);
}

#endif
