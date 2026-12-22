// SPDX-License-Identifier: GPL-3.0-or-later
#include "eastwood/EmcVm.h"

#include "EmcInstruction.h"

#include <cstring>
#include <stdexcept>
#include <utility>

namespace eastwood {
namespace {

uint32_t be32(std::span<const uint8_t> data,std::size_t pos)
{
    if(pos>data.size() || data.size()-pos<4)
        throw std::invalid_argument("Truncated EMC header");
    return (uint32_t(data[pos])<<24)|(uint32_t(data[pos+1])<<16)|
           (uint32_t(data[pos+2])<<8)|data[pos+3];
}

uint16_t be16(std::span<const uint8_t> data,std::size_t pos)
{
    if(pos>data.size() || data.size()-pos<2)
        throw std::invalid_argument("Truncated EMC word");
    return (uint16_t(data[pos])<<8)|data[pos+1];
}

bool tag(std::span<const uint8_t> data,std::size_t pos,const char* text)
{
    return data.size()>=pos+4 && std::memcmp(data.data()+pos,text,4)==0;
}

// Keep return addresses out of the host-visible operand stack. Each call
// still consumes two words of the same bounded stack budget.
class Stack {
    static constexpr std::size_t capacity = 1024;
    struct Frame {
        std::size_t base;
        std::size_t resume;
    };
    std::vector<uint16_t>& values;
    std::vector<Frame> frames;

    std::size_t base() const { return frames.empty() ? 0 : frames.back().base; }

    void requireSpace(std::size_t count) const
    {
        const auto available = capacity - 2 * frames.size();
        if (values.size() > available || count > available - values.size())
            throw std::length_error("EMC stack overflow");
    }

public:
    explicit Stack(std::vector<uint16_t>& storage) : values(storage) {}

    void validate() const
    {
        requireSpace(0);
        if (values.size() < base())
            throw std::invalid_argument("EMC callback removed the caller's stack");
    }

    bool inCall() const { return !frames.empty(); }

    void enter(std::size_t resume)
    {
        requireSpace(2);
        frames.push_back({values.size(), resume});
    }

    std::size_t leave()
    {
        if (values.size() != base())
            throw std::invalid_argument("Unbalanced EMC call frame");
        const auto resume = frames.back().resume;
        frames.pop_back();
        return resume;
    }

    void reserveSlots(uint16_t count)
    {
        requireSpace(count);
        values.resize(values.size() + count);
    }

    void discard(uint16_t count)
    {
        if (count > values.size() - base())
            throw std::invalid_argument("EMC operand stack underflow");
        values.resize(values.size() - count);
    }

    void push(uint16_t value)
    {
        requireSpace(1);
        values.push_back(value);
    }

    uint16_t argument(std::size_t position) const
    {
        if (!position || position > values.size() - base())
            throw std::out_of_range("EMC argument outside current frame");
        return values[values.size() - position];
    }

    uint16_t pop()
    {
        if (values.size() <= base())
            throw std::invalid_argument("EMC operand stack underflow");
        const auto result = values.back();
        values.pop_back();
        return result;
    }

    uint16_t& slot(bool local, uint16_t index)
    {
        if (local) {
            if (!index || index > values.size() - base())
                throw std::invalid_argument("EMC local out of range");
            return values[base() + index - 1];
        }
        const auto callerBase = frames.size() < 2 ? 0 : frames[frames.size() - 2].base;
        if (!index || index > base() - callerBase)
            throw std::invalid_argument("EMC parameter out of range");
        return values[base() - index];
    }
};

uint16_t evaluate(unsigned operation,uint16_t a,uint16_t b)
{
    const auto signedA=static_cast<int16_t>(a);
    const auto signedB=static_cast<int16_t>(b);
    switch(operation) {
    // The historical comparison mnemonics name the complementary branch.
    // The VM computes the value before the conditional jump.
    case 0: return a && b;
    case 1: return a || b;
    case 2: return a==b;
    case 3: return a!=b;
    case 4: return signedA < signedB;
    case 5: return signedA <= signedB;
    case 6: return signedA > signedB;
    case 7: return signedA >= signedB;
    case 8: return static_cast<uint16_t>(uint32_t(a)+b);
    case 9: return static_cast<uint16_t>(uint32_t(a)-b);
    case 10: return static_cast<uint16_t>(uint32_t(a)*b);
    case 11:
        if(b==0) throw std::invalid_argument("EMC division by zero");
        return static_cast<uint16_t>(signedA/signedB);
    case 12: return static_cast<uint16_t>(signedA >> (b & 15));
    case 13: return static_cast<uint16_t>(uint32_t(a)<<(b&15));
    case 14: return a&b;
    case 15: return a|b;
    case 16:
        if(b==0) throw std::invalid_argument("EMC modulo by zero");
        return static_cast<uint16_t>(signedA%signedB);
    case 17: return a^b;
    default: throw std::invalid_argument("Unknown EMC evaluation");
    }
}
} // namespace

EmcVm::EmcVm(std::span<const uint8_t> file)
{
    if(file.size()<28 || !tag(file,0,"FORM") ||
        !tag(file,8,"EMC2") || !tag(file,12,"ORDR"))
        throw std::invalid_argument("Invalid EMC FORM/EMC2/ORDR header");

    // Historical assembler writes the full file length, but a standard
    // IFF FORM size omits its eight-byte prefix. Accept either.
    const auto formSize=be32(file,4);
    if(formSize!=file.size() && uint64_t(formSize)+8!=file.size())
        throw std::invalid_argument("EMC FORM length does not match input");
    const auto orderSize=be32(file,16);
    if(!orderSize || orderSize%2 || orderSize>512 || orderSize>file.size()-28)
        throw std::invalid_argument("Invalid EMC pointer table");
    const auto dataTag=20+orderSize;
    if(!tag(file,dataTag,"DATA"))
        throw std::invalid_argument("Missing EMC DATA chunk");
    const auto codeBytes=be32(file,dataTag+4);
    const auto codeAt=dataTag+8;
    if(codeBytes%2 || codeBytes>65535 || codeBytes>file.size()-codeAt)
        throw std::invalid_argument("Invalid EMC DATA size");
    for(std::size_t i=0;i<orderSize;i+=2)
        entries_.push_back(be16(file,20+i));
    for(std::size_t i=0;i<codeBytes;i+=2)
        code_.push_back(be16(file,codeAt+i));
    if(code_.empty())
        throw std::invalid_argument("Empty EMC script");

    boundary_.resize(code_.size());
    for (std::size_t pc = 0; pc < code_.size();) {
        boundary_[pc] = 1;
        const detail::EmcInstruction instruction{code_[pc++]};
        if (instruction.hasWord()) {
            if (pc == code_.size())
                throw std::invalid_argument("Truncated EMC word operand");
            ++pc;
        }
    }

    for (auto entry : entries_)
        checkTarget(entry);

    // Validate forward branches as well as backward and untaken ones.
    for (std::size_t pc = 0; pc < code_.size();) {
        const detail::EmcInstruction instruction{code_[pc++]};
        const auto arg = instruction.value(instruction.hasWord() ? code_[pc++] : 0);
        if (instruction.opcode() == 0)
            checkTarget(arg);
        if (instruction.opcode() == 15)
            checkTarget(arg & 0x7fff);
        if (instruction.opcode() == 2 && arg == 1) {
            if (pc >= code_.size() || !(code_[pc] & 0x8000))
                throw std::invalid_argument("Expected compact jump after EMC call");
            checkTarget(pc + 1);
        }
    }
}

void EmcVm::checkTarget(std::size_t pc) const
{
    if (pc >= boundary_.size() || !boundary_[pc])
        throw std::invalid_argument("EMC target not on an instruction boundary");
}

script_t EmcVm::type() const noexcept
{
    return detail::emcScriptType(entries_.size());
}

struct EmcVm::Execution {
    EmcVmState state;
    Stack stack{state.stack};
    std::size_t pc;
    std::size_t limit;
    std::optional<uint16_t> pending;

    Execution(const EmcVm& program, std::size_t entry, std::size_t budget)
        : limit(budget)
    {
        if (entry >= program.entries_.size())
            throw std::out_of_range("EMC entry index out of range");
        pc = program.entries_[entry];
        if (!limit)
            throw std::invalid_argument("EMC instruction budget must be nonzero");
    }

    // Stack refers to state.stack. Keep both at a stable address.
    Execution(const Execution&) = delete;
    Execution& operator=(const Execution&) = delete;

    // A null handler requests suspension. run() always supplies its callback,
    // including the empty callback which rejects game instructions.
    void advance(const EmcVm& program, const EmcVmExecute* callback);
};

void EmcVm::Execution::advance(const EmcVm& program, const EmcVmExecute* callback)
{
    const auto& code = program.code_;
    auto executed = state.executed;
    while (pc < code.size()) {
        if (executed >= limit)
            throw std::length_error("EMC instruction budget exceeded");
        state.executed = ++executed;
        const detail::EmcInstruction instruction{code[pc++]};
        const auto argument = instruction.value(instruction.hasWord() ? code[pc++] : 0);
        const auto opcode = instruction.opcode();
        switch (opcode) {
        case 0: pc = argument; break;
        case 1: state.returnValue = argument; break;
        case 2:
            if (argument == 0) stack.push(state.returnValue);
            else if (argument == 1) stack.enter(pc + 1);
            else throw std::invalid_argument("Unknown EMC pushOp mode");
            break;
        case 3: case 4: stack.push(argument); break;
        case 5: case 9:
            if (argument >= state.registers.size())
                throw std::invalid_argument("EMC register out of range");
            if (opcode == 5) stack.push(state.registers[argument]);
            else state.registers[argument] = stack.pop();
            break;
        case 6: case 7:
            stack.push(stack.slot(opcode == 6, argument));
            break;
        case 8:
            if (argument == 0) {
                state.returnValue = stack.pop();
            } else if (argument != 1) {
                throw std::invalid_argument("Unknown EMC popret mode");
            } else if (stack.inCall()) {
                pc = stack.leave();
            } else {
                // Standalone entry points use popret (Return) to finish.
                state.returnValue = stack.pop();
                return;
            }
            break;
        case 10: case 11: {
            const auto value = stack.pop();
            stack.slot(opcode == 10, argument) = value;
            break;
        }
        // EMC's stack pointer grows down, the operand vector grows up.
        case 12: stack.discard(argument); break;
        case 13: stack.reserveSlots(argument); break;
        case 14: {
            const auto slot = static_cast<uint16_t>(argument & 0xff);
            if (!callback) {
                if (slot >= detail::emcFunctionCount(program.type()))
                    throw std::invalid_argument("Invalid EMC function for script type");
                pending = slot;
                return;
            }
            if (!*callback)
                throw std::invalid_argument("EMC game callback not installed");
            (*callback)(slot, state);
            stack.validate();
            state.executed = executed;
            break;
        }
        case 15:
            if (!stack.pop()) pc = argument & 0x7fff;
            break;
        case 16: {
            const auto value = stack.pop();
            switch (argument) {
            case 0: stack.push(!value); break;
            case 1: stack.push(static_cast<uint16_t>(0u - value)); break;
            case 2: stack.push(static_cast<uint16_t>(~value)); break;
            default: throw std::invalid_argument("Unknown EMC unary operation");
            }
            break;
        }
        case 17: {
            const auto rhs = stack.pop();
            const auto lhs = stack.pop();
            stack.push(evaluate(argument, lhs, rhs));
            break;
        }
        case 18: // Return from a subroutine with a stacked word address.
            state.returnValue = stack.pop();
            pc = stack.pop();
            program.checkTarget(pc);
            break;
        default:
            throw std::invalid_argument("Unsupported EMC virtual-machine opcode");
        }
    }
    if (stack.inCall())
        throw std::invalid_argument("EMC call fell through without returning");
}

EmcVmState EmcVm::run(std::size_t entry, std::size_t limit,
                      const EmcVmExecute& callback) const
{
    Execution execution(*this, entry, limit);
    execution.advance(*this, &callback);
    return std::move(execution.state);
}

EmcVmSession::EmcVmSession(EmcVm program, std::size_t entry, std::size_t budget)
    : program_(std::move(program)),
      execution_(std::make_unique<EmcVm::Execution>(program_, entry, budget))
{
    if (type() == script_INVALID)
        throw std::invalid_argument("Unknown EMC script type");
    execution_->advance(program_, nullptr);
}

EmcVmSession::~EmcVmSession() = default;
EmcVmSession::EmcVmSession(EmcVmSession&&) noexcept = default;
EmcVmSession& EmcVmSession::operator=(EmcVmSession&&) noexcept = default;

const EmcVmState& EmcVmSession::state() const
{
    if (!execution_)
        throw std::logic_error("Moved-from EMC session");
    return execution_->state;
}

std::optional<uint16_t> EmcVmSession::function() const noexcept
{
    return execution_ ? execution_->pending : std::nullopt;
}

uint16_t EmcVmSession::argument(std::size_t position) const
{
    if (!function())
        throw std::logic_error("No pending EMC function");
    return execution_->stack.argument(position);
}

void EmcVmSession::resume(uint16_t result)
{
    if (!function())
        throw std::logic_error("No pending EMC function");
    execution_->pending.reset();
    execution_->state.returnValue = result;
    execution_->advance(program_, nullptr);
}

} // namespace eastwood
