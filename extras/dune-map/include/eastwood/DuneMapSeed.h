#ifndef EASTWOOD_GPL_DUNE_MAP_SEED_H
#define EASTWOOD_GPL_DUNE_MAP_SEED_H
// SPDX-License-Identifier: GPL-2.0-or-later
// Separately licensed optional component, not part of the LGPL core.
#include <array>
#include <cstdint>
namespace eastwood {
[[nodiscard]] std::array<uint16_t,64*64> generateDune2Map(uint32_t seed);
}
#endif
