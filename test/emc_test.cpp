#include <eastwood/EmcFileAssemble.h>
#include <eastwood/EmcFileDisassemble.h>

#include <iostream>
#include <sstream>
#include <string>
#include <utility>

bool otherScriptTypes()
{
    for (const auto &[type, section] : {std::pair{"Build", "Concrete"}, std::pair{"Unit", "Carryall"}}) {
        const std::string prefix = std::string("[") + type + "]\n";
        std::istringstream source(prefix + "[" + section + "]\npush 42\npopret (Return)\n");
        std::ostringstream encoded;
        eastwood::EmcFileAssemble assembler(source, encoded);
        if (!assembler.execute())
            return false;
        const auto original = encoded.str();

        // Use an ordinary IFF FORM size on the input, excluding its tag and length.
        auto standardForm = original;
        if (standardForm.size() < 8 || standardForm.size() >= 256)
            return false;
        standardForm[7] = static_cast<char>(standardForm.size() - 8);
        std::istringstream input(standardForm);
        std::ostringstream listing;
        eastwood::EmcFileDisassemble disassembler(input, listing);
        if (!disassembler.execute() || !listing.str().starts_with(prefix) ||
            listing.str().find("push                42\n") == std::string::npos)
            return false;

        std::istringstream replay(listing.str());
        std::ostringstream reencoded;
        eastwood::EmcFileAssemble reassembler(replay, reencoded);
        if (!reassembler.execute() || reencoded.str() != original)
            return false;
    }
    return true;
}

bool serializesLegacyHeader()
{
    constexpr auto script = "[Team]\n[General]\npush 42\n[Staging]\npush 7\npopret (Return)\n";
    const std::string expected(
        "FORM\x00\x00\x00\x2e" "EMC2ORDR\x00\x00\x00\x0c"
        "\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00"
        "DATA\x00\x00\x00\x06\x44\x2a\x44\x07\x48\x01", 46);
    std::istringstream source(script);
    std::ostringstream encoded;
    eastwood::EmcFileAssemble assembler(source, encoded);
    if (!assembler.execute() || encoded.str() != expected)
        return false;

    std::istringstream retry(script);
    std::ostringstream failedOutput;
    failedOutput.setstate(std::ios::badbit);
    eastwood::EmcFileAssemble failedAssembler(retry, failedOutput);
    return !failedAssembler.execute();
}

bool resolvesJumpLabels()
{
    std::istringstream source(
        "[Team]\n[Normal]\nstart:\npush 42\nifnotgoto finish\ngoto start\nfinish:\npopret (Return)\n");
    std::ostringstream encoded;
    eastwood::EmcFileAssemble assembler(source, encoded);
    if (!assembler.execute())
        return false;
    const std::string bytecode("\x44\x2a\x2f\x00\x80\x04\x80\x00\x48\x01", 10);
    return encoded.str().ends_with(bytecode);
}

bool serializesInstructionOperands()
{
    std::istringstream source(
        "[Team]\n[Normal]\npush 255\npush 256\npushWord 4660\npushreg 3\npopreg 7\n"
        "spadd 2\nspsub 1\nnegate 0\nevaluate Add\nexecute Delay\npopret (Return)\n");
    std::ostringstream encoded;
    eastwood::EmcFileAssemble assembler(source, encoded);
    const std::string bytecode(
        "\x44\xff\x24\x00\x01\x00\x23\x00\x12\x34\x45\x03\x49\x07"
        "\x4c\x02\x4d\x01\x50\x00\x51\x08\x4e\x00\x48\x01", 26);
    return assembler.execute() && encoded.str().ends_with(bytecode);
}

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
    if (!otherScriptTypes()) {
        std::cerr << "Build or Unit EMC round trip failed\n";
        return 1;
    }
    if (!serializesLegacyHeader()) {
        std::cerr << "EMC header bytes or output error reporting changed unexpectedly\n";
        return 1;
    }
    if (!resolvesJumpLabels()) {
        std::cerr << "EMC forward or backward jump encoding changed unexpectedly\n";
        return 1;
    }
    if (!serializesInstructionOperands()) {
        std::cerr << "EMC operand encoding changed unexpectedly\n";
        return 1;
    }
}
