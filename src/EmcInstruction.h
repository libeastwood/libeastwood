// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "eastwood/EmcScript.h"

#include <cstddef>
#include <cstdint>

namespace eastwood::detail {

// ORDR length selects a function table. Keep these in sync with the
// object and execute tables via static assertions in EmcFileBase.cpp.
constexpr script_t emcScriptType(std::size_t entries) noexcept
{
    switch (entries) {
    case 6:  return script_TEAM;
    case 19: return script_BUILD;
    case 27: return script_UNIT;
    default: return script_INVALID;
    }
}

constexpr std::size_t emcFunctionCount(script_t type) noexcept
{
    switch (type) {
    case script_TEAM:  return 15;
    case script_BUILD: return 25;
    case script_UNIT:  return 64;
    default: return 0;
    }
}

// Both consumers must advance by exactly the same number of words. A compact
// jump takes precedence over both operand flags, then comes the byte flag.
struct EmcInstruction {
    uint16_t word;

    constexpr bool hasWord() const { return (word & 0xe000) == 0x2000; }
    constexpr bool hasByte() const { return (word & 0xc000) == 0x4000; }

    constexpr unsigned opcode() const
    {
        return (word & 0x8000) ? 0 : (word >> 8) & 0x1f;
    }

    // Listings retain the raw byte for round trips, the VM sign-extends it.
    constexpr uint16_t operand(uint16_t next) const
    {
        if (word & 0x8000) return word & 0x7fff;
        if (hasByte()) return word & 0xff;
        return hasWord() ? next : 0;
    }

    constexpr uint16_t value(uint16_t next) const
    {
        if (hasByte()) return static_cast<uint16_t>(static_cast<int8_t>(word));
        return operand(next);
    }
};

} // namespace eastwood::detail
