#ifndef EASTWOOD_GRAPHICS_COMPRESSION_H
#define EASTWOOD_GRAPHICS_COMPRESSION_H

#include <cstdint>
#include <span>
#include <vector>

namespace eastwood {

// Return a raw Format2 stream (zero runs plus literal nonzero pixels).
// The caller supplies the container's dimensions and encoded size.
[[nodiscard]] std::vector<uint8_t> encodeFormat2(std::span<const uint8_t> pixels);

// Return a raw, self-terminating Format80 (LCW) stream. This encoder uses
// literal blocks and byte runs; it does not search for backreferences.
[[nodiscard]] std::vector<uint8_t> encodeFormat80(std::span<const uint8_t> bytes);

} // namespace eastwood

#endif
