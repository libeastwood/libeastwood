#include <algorithm>
#include <array>
#include <cstdio>
#include <iostream>
#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"
#include "eastwood/StringFile.h"

namespace eastwood {

namespace {

// High-bit tokens each expand to two bytes. Keep one row per high nibble.
constexpr char compressedPairs[] =
    " t" " a" " s" " i" " o" "  " " w" " b" "e " "er" "en" "es" "ed" "ea" "el" "em" // 0x80-0x8f
    "th" "t " "ti" "te" "to" "tr" "ta" "ts" "an" "ar" "at" "al" "ac" "a " "as" "ay" // 0x90-0x9f
    "in" "is" "it" "ic" "il" "io" "ie" "ir" "n " "nd" "nt" "ng" "ne" "ns" "ni" "no" // 0xa0-0xaf
    "on" "or" "o " "ou" "of" "om" "os" "ow" "s " "st" "se" "sp" "s." "si" "sc" "sa" // 0xb0-0xbf
    "re" "r " "ro" "ri" "ra" "rd" "ru" "rr" "l " "ll" "la" "le" "li" "le" "lo" "ld" // 0xc0-0xcf
    "he" "hi" "ha" "h " "ho" "ht" "hr" "hu" "ce" "ct" "co" "ca" "ck" "ch" "cl" "cr" // 0xd0-0xdf
    "d " "de" "di" "du" "d," "d." "do" "da" "un" "us" "ur" "uc" "ut" "ul" "ua" "ui" // 0xe0-0xef
    "pl" "pe" "po" "pi" "pr" "pa" "pt" "pp" "me" "ma" "mo" "mi" "mp" "m " "mb" "mm"; // 0xf0-0xff
static_assert(sizeof(compressedPairs) == 2 * 128 + 1);

uint16_t readU16LE(std::istream& stream)
{
    unsigned char bytes[2]{};
    if (!stream.read(reinterpret_cast<char*>(bytes), sizeof(bytes)))
        throw(Exception(LOG_ERROR, "StringFile", "Incomplete string table"));
    return static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
}

}

StringFile::StringFile(std::istream& stream)
    : _strings(0), _compressed(true)
{
    //FIXME: This is a "bit" poor detection...
    if(stream.peek() == 0x2)
        _compressed = false;
    else {
        const auto tableSize = readU16LE(stream);
        if (tableSize < 2)
            throw(Exception(LOG_ERROR, "StringFile", "Invalid string table size"));
        _strings.resize(tableSize / 2 - 1);
    }

    readHeader(stream);
}

StringFile::~StringFile()
{
}

void StringFile::readHeader(std::istream& stream)
{
    if(_compressed) {
        std::vector<uint16_t> offsets(_strings.size());

        for(auto &offset : offsets)
            offset = readU16LE(stream);

        auto i = 0;
        for(auto &string : _strings)
            string = decodeString(stream, offsets[i++]);
    }
    else {
        std::array<char, 4096> block;
        const auto printable = [](char byte) { return byte >= 0x20 && byte <= 0x7e; };
        _strings.emplace_back();

        while (stream.read(block.data(), block.size()) || stream.gcount() != 0) {
            auto pos = block.data();
            const auto end = pos + stream.gcount();
            while (pos != end) {
                if (!printable(*pos)) {
                    if (!_strings.back().empty())
                        _strings.emplace_back();
                    pos = std::find_if(pos + 1, end, printable);
                    continue;
                }
                const auto next = std::find_if_not(pos, end, printable);
                _strings.back().append(pos, static_cast<std::size_t>(next - pos));
                pos = next;
            }
        }
        if (stream.bad() || !stream.eof())
            throw Exception(LOG_ERROR, "StringFile", "Cannot read uncompressed strings");

        // EOF acts like a separator, even if the last string lacked one.
        if (!_strings.back().empty())
            _strings.emplace_back();
    }
}

std::string StringFile::decodeString(std::istream& stream, uint16_t offset)
{
    std::string out;
    const auto start = stream.tellg();
    if (start == std::streampos(-1))
        throw Exception(LOG_ERROR, "StringFile", "Cannot determine string offset");

    // Never read past this string's end. Keep parsing state across refills
    // so an escape can start in one block and end in the next.
    std::array<uint8_t, 256> buffer;
    std::size_t next = 0;
    std::size_t available = 0;
    auto position = static_cast<std::streamoff>(start);
    const auto readByte = [&] {
        if (next == available) {
            available = std::min<std::streamoff>(offset - position, buffer.size());
            next = 0;
            if (!stream.read(reinterpret_cast<char*>(buffer.data()),
                             static_cast<std::streamsize>(available)))
                throw Exception(LOG_ERROR, "StringFile", "Incomplete compressed string");
        }
        ++position;
        return buffer[next++];
    };
    while (position < offset) {
        const auto databyte = readByte();
        if (databyte >= 0x80) {
            out.append(compressedPairs + 2 * (databyte - 0x80), 2);
            continue;
        }

        switch(databyte) {
            case 0x00: break;
            case 0x04: break;
            case 0x03: break;
            case 0x0C: out += "\n"; break;
            case 0x0D: out += "\n"; break;

            case 0x1B: {
                           // special character
                           if (position == offset)
                               throw (Exception(LOG_ERROR, "StringFile", "decodeString: Special character escape sequence at end of string!"));

                           const auto special = readByte();
                           switch(special) {
                               // e.g. german "umlaute"
                               case 0x02: out += static_cast<uint8_t>(252) /*"ue"*/; break;
                               case 0x05: out += static_cast<uint8_t>(228) /*"ae"*/; break;
                               case 0x0F: out += static_cast<uint8_t>(197) /*"Ae"*/; break;
                               case 0x15: out += static_cast<uint8_t>(246) /*"oe"*/; break;
                               case 0x1B: out += static_cast<uint8_t>(220) /*"Ue"*/; break;
                               case 0x62: out += static_cast<uint8_t>(223) /*"ss"*/; break;
                               default: {
                                            char tmp[24];
                                            std::snprintf(tmp, sizeof(tmp), "---Unknown char:%X---", static_cast<unsigned>(special));
                                            out += tmp;
                                        } break;
                           };

                       } break;

            case 0x1F: out += "."; break;

            default: out += databyte; break;
        }
    }

    return out;
}

void StringFile::list()
{
    auto i = 0;
    for(auto &text : _strings)
        std::cout << i++ << ":" << text << std::endl;
}

}
// vim:ts=8:sw=4:et
