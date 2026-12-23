#ifndef EASTWOOD_EMC_VM_H
#define EASTWOOD_EMC_VM_H

// SPDX-License-Identifier: GPL-3.0-or-later
// EMC engine bytecode support (the pre-existing EMC tools use GPL-3+).
#include "eastwood/EmcScript.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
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
    [[nodiscard]] script_t type() const noexcept;
    [[nodiscard]] EmcVmState run(
        std::size_t entry = 0, std::size_t instructionBudget = 100000,
        const EmcVmExecute& onExecute = {}) const;

private:
    friend class EmcVmSession;
    struct Execution;
    void checkTarget(std::size_t pc) const;
    std::vector<uint16_t> entries_;
    std::vector<uint16_t> code_;
    std::vector<uint8_t> boundary_;
};

// Runs until an execute instruction needs an answer or the script ends.
// The session owns its program and keeps one budget across all resume calls.
class EmcVmSession {
public:
    explicit EmcVmSession(EmcVm program, std::size_t entry = 0,
                          std::size_t instructionBudget = 100000);
    ~EmcVmSession();
    EmcVmSession(EmcVmSession&&) noexcept;
    EmcVmSession& operator=(EmcVmSession&&) noexcept;

    [[nodiscard]] script_t type() const noexcept { return program_.type(); }
    [[nodiscard]] const EmcVmState& state() const;
    // An empty optional means there is no pending call. Slot zero is valid.
    [[nodiscard]] std::optional<uint16_t> function() const noexcept;
    // One-based peek from the top, limited to the current frame.
    [[nodiscard]] uint16_t argument(std::size_t position) const;
    void resume(uint16_t result);

    // Save a suspended or successfully completed session, including its program.
    [[nodiscard]] std::vector<uint8_t> serialize() const;
    // No bytecode is run during restore. Supply the host's budget ceiling and
    // expected script when loading game data from outside the current process.
    [[nodiscard]] static EmcVmSession restore(
        std::span<const uint8_t> data,
        std::size_t maxBudget = (std::numeric_limits<std::size_t>::max)(),
        const EmcVm* expectedProgram = nullptr);

private:
    EmcVmSession(std::unique_ptr<EmcVm::Execution> execution, EmcVm program);
    EmcVm program_;
    std::unique_ptr<EmcVm::Execution> execution_;
};

} // namespace eastwood
#endif
