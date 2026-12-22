#ifndef EASTWOOD_EMC_VM_H
#define EASTWOOD_EMC_VM_H

// SPDX-License-Identifier: GPL-3.0-or-later
// EMC engine bytecode support (the pre-existing EMC tools use GPL-3+).
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace eastwood {

// Interpreter state for the documented EMC bytecode operations.
// A host callback can implement game-specific execute functions.
struct EmcVmState {
    std::array<uint16_t,16> registers{};
    // Last element is the top. Saved frame metadata stays private to run().
    std::vector<uint16_t> stack;
    uint16_t returnValue{0};
    std::size_t executed{0};
};

using EmcVmExecute = std::function<void(uint16_t opcode, EmcVmState& state)>;

// Load a validated FORM/EMC2/ORDR/DATA bytecode container.
class EmcVm {
public:
    explicit EmcVm(std::span<const uint8_t> file);
    [[nodiscard]] std::size_t entryCount() const noexcept { return entries_.size(); }
    [[nodiscard]] EmcVmState run(
        std::size_t entry = 0, std::size_t instructionBudget = 100000,
        const EmcVmExecute& onExecute = {}) const;

private:
    void checkTarget(std::size_t pc) const;
    std::vector<uint16_t> entries_;
    std::vector<uint16_t> code_;
    std::vector<uint8_t> boundary_;
};

} // namespace eastwood
#endif
