// SPDX-License-Identifier: GPL-3.0-or-later
#include "eastwood/EmcVm.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>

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

std::uint16_t pop(EmcVmState& state)
{
    if(state.stack.empty())
        throw std::invalid_argument("EMC operand stack underflow");
    const auto value=state.stack.back();
    state.stack.pop_back();
    return value;
}

void push(EmcVmState& state,uint16_t value)
{
    if(state.stack.size()>=1024)
        throw std::length_error("EMC operand stack overflow");
    state.stack.push_back(value);
}

uint16_t evaluate(unsigned operation,uint16_t a,uint16_t b)
{
    const auto signedA=static_cast<int16_t>(a);
    const auto signedB=static_cast<int16_t>(b);
    switch(operation) {
    case 0: case 1: return a || b;
    case 2: return a==b;
    case 3: return a!=b;
    case 4: return signedA>=signedB;
    case 5: return signedA>signedB;
    case 6: return signedA<=signedB;
    case 7: return signedA<signedB;
    case 8: return static_cast<uint16_t>(uint32_t(a)+b);
    case 9: return static_cast<uint16_t>(uint32_t(a)-b);
    case 10: return static_cast<uint16_t>(uint32_t(a)*b);
    case 11:
        if(b==0) throw std::invalid_argument("EMC division by zero");
        return static_cast<uint16_t>(signedA/signedB);
    case 12: return static_cast<uint16_t>(a>>(b&15));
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
    if(orderSize%2 || orderSize>512 || orderSize>file.size()-28)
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
    for(std::size_t pc=0;pc<code_.size();) {
        boundary_[pc]=1;
        const auto instruction=code_[pc++];
        if (!(instruction&0x8000) && (instruction&0x2000)) {
            if(pc>=code_.size())
                throw std::invalid_argument("Truncated EMC word operand");
            ++pc;
        }
    }
    for(auto entry:entries_)
        if(entry>=code_.size() || !boundary_[entry])
            throw std::invalid_argument("EMC entry is not an instruction boundary");
}

EmcVmState EmcVm::run(std::size_t entry,std::size_t limit,
                      const EmcVmExecute& callback) const
{
    if(entry>=entries_.size())
        throw std::out_of_range("EMC entry index out of range");
    if(!limit)
        throw std::invalid_argument("EMC instruction budget must be nonzero");
    EmcVmState state;
    std::size_t pc=entries_[entry];

    const auto jump=[&](std::size_t target) {
        if(target>=code_.size() || !boundary_[target])
            throw std::invalid_argument("EMC jump target not on instruction boundary");
        return target;
    };

    while(pc<code_.size()) {
        if(state.executed>=limit)
            throw std::length_error("EMC instruction budget exceeded");
        ++state.executed;
        const auto word=code_[pc++];
        unsigned opcode=(word>>8)&0x1f;
        uint16_t argument=0;
        if(word&0x8000) {
            opcode=0;
            argument=word&0x7fff;
        } else if(word&0x4000) {
            argument=word&0xff;
        } else if(word&0x2000) {
            if(pc>=code_.size())
                throw std::invalid_argument("Truncated EMC operand");
            argument=code_[pc++];
        }
        switch(opcode) {
        case 0: pc=jump(argument);break; // goto
        case 1: state.returnValue=argument;break; // setreturn
        case 3: case 4: push(state,argument);break; // pushWord / push
        case 5: // pushreg
            if(argument>=state.registers.size())
                throw std::invalid_argument("EMC register out of range");
            push(state,state.registers[argument]);
            break;
        case 8: // popret (Return)
            state.returnValue=pop(state);
            return state;
        case 9: // popreg
            if(argument>=state.registers.size())
                throw std::invalid_argument("EMC register out of range");
            state.registers[argument]=pop(state);
            break;
        case 12: // spadd
            for(unsigned i=0;i<(argument&15);++i) push(state,0);
            break;
        case 13: // spsub
            for(unsigned i=0;i<(argument&15);++i) (void)pop(state);
            break;
        case 14: // execute: external game callback
            if(!callback)
                throw std::invalid_argument("EMC game callback not installed");
            callback(argument,state);
            break;
        case 15: // ifnotgoto: pop condition
            if(!pop(state)) pc=jump(argument&0x7fff);
            break;
        case 16: { // negate
            const auto value=pop(state);
            push(state,static_cast<uint16_t>(0u-value));
            break;
        }
        case 17: { // evaluate: binary operation
            const auto rhs=pop(state);
            const auto lhs=pop(state);
            push(state,evaluate(argument,lhs,rhs));
            break;
        }
        case 18: // return
            if(!state.stack.empty()) state.returnValue=state.stack.back();
            return state;
        default:
            throw std::invalid_argument("Unsupported EMC virtual-machine opcode");
        }
    }
    // Old scripts may fall through to end of DATA.
    return state;
}

} // namespace eastwood
