#ifndef EASTWOOD_DUNE_MAP_SEED_H
#define EASTWOOD_DUNE_MAP_SEED_H
// Licensed under the libeastwood core license (see COPYING).
#include <array>
#include <cstdint>
namespace eastwood {
[[nodiscard]] std::array<uint16_t,64*64> generateDune2Map(uint32_t seed);
}
#endif
