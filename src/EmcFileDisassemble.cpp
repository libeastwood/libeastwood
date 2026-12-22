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

#include <iostream>
#include <iomanip>
#include <iterator>
#include <span>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

#include "eastwood/EmcFileBase.h"
#include "eastwood/EmcFileDisassemble.h"

#include "eastwood/Exception.h"
#include "EmcInstruction.h"

namespace eastwood {

namespace {

uint32_t emcChunkSize(std::span<const uint8_t, 4> bytes)
{
    return (uint32_t{bytes[0]} << 24) | (uint32_t{bytes[1]} << 16) |
           (uint32_t{bytes[2]} << 8) | bytes[3];
}

uint16_t takeInstructionWord(std::span<const uint8_t> &bytes)
{
    if (bytes.size() < 2)
        throw FileException(LOG_ERROR, "EmcFileDisassemble", "Incomplete EMC instruction word");
    const auto value = static_cast<uint16_t>((uint16_t{bytes[0]} << 8) | bytes[1]);
    bytes = bytes.subspan(2);
    return value;
}

const _Opcode& checkedOpcode(const _Opcode* table, uint16_t index)
{
    for (unsigned i = 0; table[i].description; ++i)
        if (i == index) return table[i];
    throw FileException(LOG_ERROR, "EmcFileDisassemble", "Invalid EMC operation");
}

} // namespace

EmcFileDisassemble::EmcFileDisassemble(std::istream &input, std::ostream &output) :
    EmcFileBase(input, output), _scriptLastPush(0), _opcodeCurrent(0), _stackCount(0),
    _scriptData(0), _scriptDataNext(0), _scriptPtrEnd(nullptr)
{
}

EmcFileDisassemble::~EmcFileDisassemble() {
}

bool EmcFileDisassemble::scriptLoad()
{
    const auto end = inputSize();
    const auto start = _inputStream.tellg() - std::streampos(0);
    const auto available = end - start;
    if (available < static_cast<std::streamoff>(sizeof(emcHeader)))
        throw FileException(LOG_ERROR, __FUNCTION__, "File is too small!");

    char header[sizeof(emcHeader)];
    if (!_inputStream.read(header, sizeof(header)) ||
        std::memcmp(header, "FORM", 4) != 0 ||
        std::memcmp(header + 8, "EMC2ORDR", 8) != 0)
        throw FileException(LOG_ERROR, __FUNCTION__, "Invalid header!");

    // The assembler writes the whole file size in FORM; other IFF writers
    // may exclude the eight-byte FORM prefix. Use the actual stream extent.
    const auto remaining = available - static_cast<std::streamoff>(sizeof(header));
    if (!std::in_range<std::size_t>(remaining) || !std::in_range<std::streamsize>(remaining))
        throw FileException(LOG_ERROR, __FUNCTION__, "EMC file is too large");
    const auto size = static_cast<std::size_t>(remaining);
    auto buffer = std::make_unique_for_overwrite<uint8_t[]>(size);
    if (!_inputStream.read(reinterpret_cast<char *>(buffer.get()), static_cast<std::streamsize>(size)))
        return false;

    delete[] _scriptBuffer;
    _scriptBuffer = buffer.release();
    _scriptSize = size; // Available bytes until headerRead finds the DATA extent.
    return true;
}

bool EmcFileDisassemble::headerRead()
{
    std::span<const uint8_t> bytes(_scriptBuffer, _scriptSize);
    constexpr std::size_t sizeField = 4;
    constexpr std::size_t dataHeader = 8;
    if (bytes.size() < sizeField + dataHeader)
        throw FileException(LOG_ERROR, __FUNCTION__, "Incomplete EMC chunk header");

    const auto ordrSize = emcChunkSize(bytes.first<4>());
    bytes = bytes.subspan(sizeField);
    if (ordrSize % 2 != 0 || ordrSize > bytes.size() - dataHeader ||
        ordrSize / 2 > std::numeric_limits<uint16_t>::max())
        throw FileException(LOG_ERROR, __FUNCTION__, "Invalid EMC ORDR size");

    auto pointerBytes = bytes.first(ordrSize);
    bytes = bytes.subspan(ordrSize);
    if (std::memcmp(bytes.data(), "DATA", sizeField) != 0)
        throw FileException(LOG_ERROR, __FUNCTION__, "Missing EMC DATA chunk");
    const auto dataSize = emcChunkSize(bytes.subspan<4, 4>());
    bytes = bytes.subspan(dataHeader);
    if (dataSize % 2 != 0 || dataSize > bytes.size() ||
        dataSize > std::numeric_limits<uint16_t>::max())
        throw FileException(LOG_ERROR, __FUNCTION__, "Invalid EMC DATA size");

    _pointerCount = static_cast<uint16_t>(ordrSize / 2);
    auto pointers = std::make_unique_for_overwrite<uint16_t[]>(_pointerCount);
    for (std::size_t i = 0; i < _pointerCount; ++i)
        pointers[i] = takeInstructionWord(pointerBytes);

    delete[] _headerPointers;
    _headerPointers = pointers.release();
    _scriptStart = _scriptBuffer + (_scriptSize - bytes.size());
    _scriptSize = dataSize;

    opcodesSetup();

    switch(_scriptType) {
	case script_TEAM:
    	    _outputStream << "[Team]" << std::endl;
	    break;
	case script_BUILD:
    	    _outputStream << "[Build]" << std::endl;
	    break;
	case script_UNIT:
    	    _outputStream << "[Unit]" << std::endl;
	    break;
	default:
	    return false;
    }

    return true;
}

bool EmcFileDisassemble::scriptNextStart() {
    bool found = false;

    // Loop through each pointer and write the section names out
    for(int count = 0; count < _pointerCount; count++) {

	// In TEAM.EMC for example, two objects use the same script
	if(_scriptPos == static_cast<uint16_t>(_headerPointers[count])) {
	    if(!found)
		_outputStream << std::endl;

	    // Write the section name in square brackets
	    _outputStream << "[" << _objectNames[count] << "]" << std::endl;
	    found = true;
	}
    }

    return found;
}

bool EmcFileDisassemble::execute() {

    // Load the script into a _scriptBuffer, then read the header information
    if (!scriptLoad() || !headerRead())
        return false;

    // Map out all labels
    _scriptLabels.clear();
    _modePreProcess = true;
    if(!scriptDisassemble())
	return false;

    // Disassemble the script 
    _modePreProcess = false;

    _outputStream << "[General]" << std::endl;

    return scriptDisassemble();
}

bool EmcFileDisassemble::scriptDisassemble()
{
    _scriptLastPush = 0;
    _scriptPos = 0;
    _scriptPtr = reinterpret_cast<uint16_t *>(_scriptStart);
    _scriptPtrEnd = reinterpret_cast<uint16_t *>(_scriptStart + _scriptSize);
    std::span<const uint8_t> remaining(_scriptStart, _scriptSize);

    while (!remaining.empty()) {
        if (!_modePreProcess) {
            scriptNextStart();
            if (scriptLabel(_scriptPos) != static_cast<size_t>(-1))
                _outputStream << "l" << _scriptPos << ":" << std::endl;
        }

        const detail::EmcInstruction instruction{takeInstructionWord(remaining)};
        _opcodeCurrent = instruction.opcode();
        _scriptDataNext = instruction.hasWord() ? takeInstructionWord(remaining) : 0;
        _scriptData = instruction.operand(_scriptDataNext);
        _scriptPos += instruction.hasWord() ? 2 : 1;

        // Keep the inherited cursor up to date for opcode handlers.
        _scriptPtr = reinterpret_cast<uint16_t *>(_scriptStart + (_scriptSize - remaining.size()));
        const auto &opcode = checkedOpcode(_opcodes, _opcodeCurrent);
        if (!_modePreProcess)
            _outputStream << std::setw(20) << std::left << opcode.description;
        dispatchOpcode(opcode.function);
        if (!_modePreProcess)
            _outputStream << std::endl;
        ++_lineCount;
    }
    return true;
}

void EmcFileDisassemble::o_goto() {
    size_t labelPos = scriptLabel(_scriptData);

    if(!_modePreProcess) {

	if(labelPos == static_cast<size_t>(-1))
	    dataPrint(_scriptData);
	else
	    _outputStream << "l" << _scriptLabels[labelPos]._scriptPos;

    } else {
	if(labelPos == static_cast<size_t>(-1))
	    scriptLabelAdd("", _scriptData);
    }
}

void EmcFileDisassemble::o_setreturn() { dataPrint(_scriptData); }
void EmcFileDisassemble::o_pushOp() { dataPrint(_scriptData); }

void EmcFileDisassemble::o_push()
{
    _scriptLastPush = _scriptData;
    dataPrint(_scriptData);
}

void EmcFileDisassemble::o_pushWord() { o_push(); }
void EmcFileDisassemble::o_pushreg() { dataPrint(_scriptData); }
void EmcFileDisassemble::o_pushframeMinArg() { dataPrint(_scriptData); }
void EmcFileDisassemble::o_pushframePluArg() { dataPrint(_scriptData); }

void EmcFileDisassemble::o_popret()
{
    if (_scriptData > 1)
        throw FileException(LOG_ERROR, "EmcFileDisassemble", "Invalid EMC popret mode");
    if (_scriptData == 1 && !_modePreProcess)
        _outputStream << " (Return)";
}

void EmcFileDisassemble::o_popreg() { dataPrint(_scriptData); }
void EmcFileDisassemble::o_popframeMinArg() { dataPrint(_scriptData); }
void EmcFileDisassemble::o_popframePluArg() { dataPrint(_scriptData); }
void EmcFileDisassemble::o_spadd() { dataPrint(_scriptData); }
void EmcFileDisassemble::o_spsub() { dataPrint(_scriptData); }

void EmcFileDisassemble::o_execute()
{
    const auto& op = checkedOpcode(_opcodesExecute, _scriptData);
    if (!_modePreProcess) {
        // Several slots are named Null. Only the first can be addressed by name.
        if (scriptOpcodeFind(op.description, _opcodesExecute) == _scriptData)
            _outputStream << op.description;
        else
            _outputStream << std::to_string(_scriptData);
        _outputStream << " ";
    }
    dispatchOpcode(op.function);
}

void EmcFileDisassemble::o_ifnotgoto()
{
    _scriptData &= 0x7fff;
    o_goto();
}

void EmcFileDisassemble::o_negate() { dataPrint(_scriptData); }

void EmcFileDisassemble::o_evaluate()
{
    const auto& op = checkedOpcode(_opcodesEvaluate, _scriptData);
    if (!_modePreProcess) _outputStream << op.description;
    dispatchOpcode(op.function);
}

void EmcFileDisassemble::o_return() {

}


void EmcFileDisassemble::o_execute_Unit_GetDetail() {
    if(!_modePreProcess)
    {
	// Unit GetDetail Function DetailNames
	static const char *nameUnitDetails[] = {
	    "HitPointRepairCalc?",
	    "HoldingTypeIndex",
	    "WeaponRange",
	    "IndexGet",
	    "Anim1NewAngle",
	    "TargetScriptObject",
	    "Return",
	    "TypeIndex",
	    "IndexGetAsObject",
	    "Field6BGet",
	    "Anim1AngleToMove",
	    "IsMoving",
	    "WeaponCoolDownTimer",
	    "GetExplosionBits",
	    "HouseIDGet",
	    "CheckState200",
	    "anim2NewAngle",
	    "anim2AngleToMove",
	    "CanTurretRotates",
	    "CheckIfHuman"
	};
        if (_scriptLastPush < std::size(nameUnitDetails))
            _outputStream << "(" << nameUnitDetails[_scriptLastPush] << ")";
    }
}

}
