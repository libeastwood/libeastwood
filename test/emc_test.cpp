#include <eastwood/EmcFileAssemble.h>
#include <eastwood/EmcFileDisassemble.h>

#include <iostream>
#include <sstream>
#include <string>

int main()
{
    std::istringstream source("[Team]\n[Normal]\npush 42\npushWord 4660\ngoto done\npush 7\ndone:\npopret (Return)\n");
    std::ostringstream encoded;
    eastwood::EmcFileAssemble assembler(source, encoded);
    if (!assembler.execute() || !encoded.str().starts_with("FORM")) {
        std::cerr << "Failed to assemble the example EMC script\n";
        return 1;
    }

    std::istringstream input(encoded.str());
    std::ostringstream disassembled;
    eastwood::EmcFileDisassemble disassembler(input, disassembled);
    const std::string expected = "[Team]\n[General]\n\n[Normal]\n[Staging]\n[Flee]\n"
        "[Kamikaze]\n[Guard]\n[Unknown]\n"
        "push                42\npushWord            4660\ngoto                l5\n"
        "push                7\nl5:\npopret               (Return)\n";
    if (!disassembler.execute() || disassembled.str() != expected) {
        std::cerr << "Failed to disassemble the example EMC script\n";
        return 1;
    }

    std::istringstream replay(disassembled.str());
    std::ostringstream reencoded;
    eastwood::EmcFileAssemble reassembler(replay, reencoded);
    if (!reassembler.execute() || reencoded.str() != encoded.str()) {
        std::cerr << "EMC round trip changed the assembled script\n";
        return 1;
    }
}
