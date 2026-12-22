/* Based on:
 * DST  -  Dune 2 Script Tools
 *  
 * Copyright (C) 2009 segra		<segra@strobs.com>

 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *  
 */

#include <charconv>
#include <memory>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>

#include "eastwood/StdDef.h"
#include "EmcInstruction.h"

#include "eastwood/EmcFileBase.h"
#include "eastwood/EmcFileAssemble.h"
#include "eastwood/Exception.h"

namespace eastwood {

namespace {

constexpr std::size_t tagSize = 4;
constexpr std::size_t chunkLengthSize = 4;
constexpr std::size_t wordSize = 2;

constexpr std::size_t scriptDataOffset(uint16_t pointerCount)
{
    return sizeof(emcHeader) + chunkLengthSize + pointerCount * wordSize + tagSize + chunkLengthSize;
}

void writeEmcWord(uint8_t *out, uint16_t value)
{
    out[0] = static_cast<uint8_t>(value >> 8);
    out[1] = static_cast<uint8_t>(value);
}

void writeEmcLength(uint8_t *out, uint32_t value)
{
    writeEmcWord(out, static_cast<uint16_t>(value >> 16));
    writeEmcWord(out + wordSize, static_cast<uint16_t>(value));
}

uint8_t *instructionBytes(uint16_t *cursor)
{
    return reinterpret_cast<uint8_t *>(cursor);
}

uint16_t *nextInstructionWord(uint16_t *cursor)
{
    return reinterpret_cast<uint16_t *>(instructionBytes(cursor) + wordSize);
}

void writeInstruction(uint16_t *cursor, uint16_t opcode, uint16_t operands = 0)
{
    writeEmcWord(instructionBytes(cursor), static_cast<uint16_t>((opcode << 8) | operands));
}

void writeByteOperand(uint16_t *cursor, uint16_t opcode, uint16_t value)
{
    if (value > 0xff)
        throw FileException(LOG_ERROR, "EmcFileAssemble", "Invalid byte operand or operation");
    writeInstruction(cursor, opcode, static_cast<uint16_t>(0x4000 | value));
}

uint16_t numericOperand(const std::string &token)
{
    int value = 0;
    const auto end = token.data() + token.size();
    const auto result = std::from_chars(token.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || value < -32768 || value > 65535)
        throw FileException(LOG_ERROR, "EmcFileAssemble", "Invalid EMC operand: " + token);
    return static_cast<uint16_t>(value);
}

uint16_t jumpTarget(std::size_t position, const std::string &label, bool sizingPass)
{
    if (position == std::numeric_limits<std::size_t>::max()) {
        if (sizingPass)
            return 0; // A forward reference does not change the instruction size.
        throw FileException(LOG_ERROR, "EmcFileAssemble", "Undefined EMC jump label: " + label);
    }
    if (position > 0x7FFF)
        throw FileException(LOG_ERROR, "EmcFileAssemble", "EMC jump target out of range: " + label);
    return static_cast<uint16_t>(position);
}

} // namespace

EmcFileAssemble::EmcFileAssemble(std::istream &input, std::ostream &output) :
    EmcFileBase(input, output), _currentLine(""), _opcodeCurrent(""), _data(""),
    _opcode(0)
{
}

EmcFileAssemble::~EmcFileAssemble() {
}


bool EmcFileAssemble::headerCreate()
{
    // Script positions are still counted in 16-bit words by the assembler.
    if (_scriptSize > std::numeric_limits<uint16_t>::max())
        return false;
    const auto fileSize = scriptDataOffset(_pointerCount) + _scriptSize;
    std::memcpy(_scriptBuffer, emcHeader, sizeof(emcHeader));

    // Preserve the historical FORM convention: count the entire file.
    writeEmcLength(_scriptBuffer + tagSize, static_cast<uint32_t>(fileSize));

    auto *out = _scriptBuffer + sizeof(emcHeader);
    writeEmcLength(out, static_cast<uint32_t>(_pointerCount * wordSize));
    out += chunkLengthSize;
    for (std::size_t i = 0; i < _pointerCount; ++i) {
        writeEmcWord(out, _headerPointers[i]);
        out += wordSize;
    }
    std::memcpy(out, "DATA", tagSize);
    writeEmcLength(out + tagSize, static_cast<uint32_t>(_scriptSize));
    return true;
}

bool EmcFileAssemble::scriptSave()
{
    if (!headerCreate())
        return false;
    const auto fileSize = scriptDataOffset(_pointerCount) + _scriptSize;
    return static_cast<bool>(_outputStream.write(reinterpret_cast<const char *>(_scriptBuffer),
                                                 static_cast<std::streamsize>(fileSize)));
}

int EmcFileAssemble::scriptSectionCheck() {
    int count = 0;
    size_t posStart = _currentLine.find("["),
       	   posEnd;

    // Not a section header
    if(posStart == std::string::npos)
	return -2;

    ++posStart;
    posEnd = _currentLine.find("]", posStart);

    // Read the section name
    const std::string &name = _currentLine.substr(posStart, posEnd - posStart);

    // Check for the section name
    for(const char **namePtr = _objectNames; *namePtr; count++)
	if(name.compare(*namePtr++) == 0)
	    return count;

    // General Section
    return -1;
}

bool EmcFileAssemble::execute() {

    delete[] _headerPointers;
    _headerPointers = nullptr;
    _scriptLabels.clear();
    _modePreProcess = true;

    // Run the script assembler in pre process mode (find all jump locations)
    if(!scriptAssemble())
	return false;

    // Cleanup header pointers
    delete[] _headerPointers;
    _headerPointers = nullptr;

    // Disable PreProcess mode
    _modePreProcess = false;

    // Properly assemble the script
    if(!scriptAssemble())
	return false;

    // Save the _scriptBuffer to disk
    return scriptSave();
}

// -1 Disassembles the script at _scriptStart
bool EmcFileAssemble::scriptAssemble() {
    int	objectID = 0;
    if (_inputStream.eof() && !_inputStream.bad())
        _inputStream.clear();
    const auto lastOffset = inputSize() - 1;

    _lineCount = 0;

    // Reset the script position and the size
    _scriptSize	= 0;
    _scriptPos	= 0;

    if (!_inputStream.seekg(0, std::ios::beg))
        return false;

    // Read file type line
    _inputStream >> _currentLine;
    _lineCount++;

    const auto previousCount = _pointerCount;
    opcodesSetup(_currentLine);
    if (!_modePreProcess && previousCount != _pointerCount)
        throw FileException(LOG_ERROR, "EmcFileAssemble", "EMC script type changed between passes");

    // A two-word instruction can cross the DATA size limit by one word.
    // Leave room for that word, then reject the oversized script below.
    if (_modePreProcess) {
        auto buffer = std::make_unique_for_overwrite<uint8_t[]>(
            scriptDataOffset(_pointerCount) + 65536);
        delete[] _scriptBuffer;
        _scriptBuffer = buffer.release();
    }
    // One offset per object, including objects sharing the same script.
    _headerPointers = new uint16_t[_pointerCount]{};

    // Set the script pointer to the script starting position (in buffer)
    _scriptPtr = reinterpret_cast<uint16_t*>(_scriptBuffer + scriptDataOffset(_pointerCount));

    // Loop until end of source file
    while(_inputStream && static_cast<std::streamoff>(_inputStream.tellg()) < lastOffset) {

	// Read next line from sourcecode file
	_inputStream >> _currentLine;

	// Find the opcode in the opcode table
	_opcode = 0xFFFF;
	while(_opcode == 0xFFFF) {
	    // Check for a header pointer
	    objectID = scriptSectionCheck();

	    // object script pointer location found
	    if(objectID >= 0)
		_headerPointers[objectID] = _scriptPos;		

	    // Find the opcode
	    _opcode = scriptOpcodeFind(_currentLine, _opcodes);

	    // Check for label
	    if(_modePreProcess &&  (_currentLine.find(":") != std::string::npos)) {

		// Add the label to the labels vector
		scriptLabelAdd(_currentLine, _scriptPos);
	    }

	    // Did we reach end of file?
	    if(_inputStream.eof())
		break;

	    // Check if the opcode is valid
	    if(_opcode == 0xFFFF) {
		_inputStream >> _currentLine;
		continue;
	    }

            // An optional operand belongs to this line only.
            auto next = _inputStream.peek();
            while (next == ' ' || next == '\t') {
                _inputStream.get();
                next = _inputStream.peek();
            }
            if (next != '\r' && next != '\n' && next != std::char_traits<char>::eof())
                _inputStream >> _currentLine;
	}

	if(_opcode == 0xFFFF)
	    break;

	_lineCount++;

	// Write bytecode
	writeInstruction(_scriptPtr, _opcode);

	// Execute opcode call
	dispatchOpcode(_opcodes[_opcode].function);

        if (++_scriptPos > std::numeric_limits<uint16_t>::max() / wordSize)
            throw FileException(LOG_ERROR, "EmcFileAssemble", "EMC DATA is too large");
        _scriptPtr = nextInstructionWord(_scriptPtr);
    }

    // Set the size of the script to the Line numbers * 2 (sizeof uint16_t)
    _scriptSize = _scriptPos * 2;

    return true;
}

void EmcFileAssemble::o_goto()
{
    const auto target = jumpTarget(scriptLabelGet(_currentLine), _currentLine, _modePreProcess);
    writeEmcWord(instructionBytes(_scriptPtr), static_cast<uint16_t>(0x8000 | target));
}

void EmcFileAssemble::o_setreturn()
{
    // An omitted operand is the historical zero-value encoding.
    if (_currentLine == "setreturn") return;
    const auto value = numericOperand(_currentLine);
    if (value > 127) return o_pushWord();
    if (value) writeByteOperand(_scriptPtr, _opcode, value);
}

void EmcFileAssemble::o_pushOp() {
    writeByteOperand(_scriptPtr, _opcode, numericOperand(_currentLine));
}

void EmcFileAssemble::o_pushWord()
{
    writeInstruction(_scriptPtr, _opcode, 0x2000);
    _scriptPtr = nextInstructionWord(_scriptPtr);
    writeEmcWord(instructionBytes(_scriptPtr), numericOperand(_currentLine));
    ++_scriptPos;
}

void EmcFileAssemble::o_push()
{
    const auto value = numericOperand(_currentLine);
    if (value > 0xFF)
        return o_pushWord();
    writeByteOperand(_scriptPtr, _opcode, value);
}

void EmcFileAssemble::o_pushreg() {
    writeByteOperand(_scriptPtr, _opcode, numericOperand(_currentLine));
}

void EmcFileAssemble::o_pushframeMinArg() {
    writeByteOperand(_scriptPtr, _opcode, numericOperand(_currentLine));
}

void EmcFileAssemble::o_pushframePluArg() {
    writeByteOperand(_scriptPtr, _opcode, numericOperand(_currentLine));
}

void EmcFileAssemble::o_popret()
{
    if (_currentLine == "(Return)" || _currentLine == "1")
        writeByteOperand(_scriptPtr, _opcode, 1);
    else if (_currentLine == "popret" || _currentLine == "0")
        writeByteOperand(_scriptPtr, _opcode, 0);
    else
        throw FileException(LOG_ERROR, "EmcFileAssemble", "Invalid EMC popret mode");
}

void EmcFileAssemble::o_popreg() {
    writeByteOperand(_scriptPtr, _opcode, numericOperand(_currentLine));
}

void EmcFileAssemble::o_popframeMinArg() {
    writeByteOperand(_scriptPtr, _opcode, numericOperand(_currentLine));
}

void EmcFileAssemble::o_popframePluArg() {
    writeByteOperand(_scriptPtr, _opcode, numericOperand(_currentLine));
}

void EmcFileAssemble::o_spadd() {
    writeByteOperand(_scriptPtr, _opcode, numericOperand(_currentLine));
}

void EmcFileAssemble::o_spsub() {
    writeByteOperand(_scriptPtr, _opcode, numericOperand(_currentLine));
}

void EmcFileAssemble::o_execute()
{
    auto opcode = scriptOpcodeFind(_currentLine, _opcodesExecute);
    if (opcode == 0xffff && !_currentLine.empty() &&
        _currentLine.front() >= '0' && _currentLine.front() <= '9') {
        const auto slot = numericOperand(_currentLine);
        if (slot < detail::emcFunctionCount(_scriptType))
            opcode = slot;
    }
    if (opcode == 0xffff)
        throw FileException(LOG_ERROR, "EmcFileAssemble", "Unknown EMC operation: " + _currentLine);
    writeByteOperand(_scriptPtr, _opcode, opcode);
    dispatchOpcode(_opcodesExecute[opcode].function);
}

void EmcFileAssemble::o_ifnotgoto()
{
    const auto target = jumpTarget(scriptLabelGet(_currentLine), _currentLine, _modePreProcess);
    writeInstruction(_scriptPtr, _opcode, 0x2000);
    _scriptPtr = nextInstructionWord(_scriptPtr);
    writeEmcWord(instructionBytes(_scriptPtr), static_cast<uint16_t>(0x8000 | target));
    ++_scriptPos;
}

void EmcFileAssemble::o_negate() {
    writeByteOperand(_scriptPtr, _opcode, numericOperand(_currentLine));
}

void EmcFileAssemble::o_evaluate()
{
    const auto opcode = scriptOpcodeFind(_currentLine, _opcodesEvaluate);
    if (opcode == 0xffff)
        throw FileException(LOG_ERROR, "EmcFileAssemble", "Unknown EMC operation: " + _currentLine);
    writeByteOperand(_scriptPtr, _opcode, opcode);
}

void EmcFileAssemble::o_return() {

}

#if 0
void EmcFileAssemble::o_execute_Unit_GetDetail() {
    /* What's this for??
    static std::string	detailName;
    *_inputStream >> detailName;*/
}
#endif

}
