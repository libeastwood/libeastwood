// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace eastwood {

// Shared by the assembly tools and the interpreter.
enum script_t {
    script_INVALID = -1,
    script_BUILD = 0,
    script_UNIT,
    script_TEAM
};

} // namespace eastwood
