#include <eastwood/EmcFileAssemble.h>
#include <eastwood/EmcFileDisassemble.h>

#include <iostream>
#include <sstream>
#include <string>

int main()
{
    std::istringstream source("[Team]\n[Normal]\npush 42\npopret (Return)\n");
    std::ostringstream encoded;
    eastwood::EmcFileAssemble assembler(source, encoded);
    if (!assembler.execute() || !encoded.str().starts_with("FORM")) {
        std::cerr << "Failed to assemble the example EMC script\n";
        return 1;
    }

    std::istringstream input(encoded.str());
    std::ostringstream disassembled;
    eastwood::EmcFileDisassemble disassembler(input, disassembled);
    if (!disassembler.execute() || !disassembled.str().starts_with("[Team]")) {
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
