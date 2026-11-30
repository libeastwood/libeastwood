#include <eastwood/ExeFile.h>
#include <iostream>
#include <sstream>
#include <string>

bool readsSegments(bool reversedSignature, bool withRelocation)
{
    std::string bytes(56, '\0');
    bytes[0] = reversedSignature ? 'Z' : 'M';
    bytes[1] = reversedSignature ? 'M' : 'Z';
    bytes[2] = static_cast<char>(bytes.size());
    bytes[4] = 1;
    bytes[6] = withRelocation ? 1 : 0;
    bytes[8] = 2;
    bytes[24] = 28;
    if (withRelocation) {
        bytes[28] = 2; // Offset 2.
        bytes[30] = 1; // Segment 1.
    }
    bytes[32] = 'S';
    bytes[50] = 'X';
    bytes[51] = 'Y';
    bytes.replace(53, 3, "END");
    std::istringstream input(bytes, std::ios::binary);
    eastwood::ExeFile file(input);
    std::vector<uint8_t> twoBytes{88, 89};
    return file.tellg() == (withRelocation ? 32 : 28) &&
           file.seekSegOff(0, 0).get() == 'S' &&
           file.seekSegOff(1, 2).get() == 'X' &&
           file.seekSegOff(0x00010003).get() == 'Y' &&
           file.findOff(1, std::string("END")) == 5 &&
           file.findOff(1, std::string("NO")) == 0xffff &&
           file.findOff(1, std::string()) == 0xffff &&
           file.findOff(1, twoBytes) == 2 &&
           file.seekSegOff(1, 2).get() == 'X';
}

int main()
{
    if (!readsSegments(false, false) || !readsSegments(true, true)) {
        std::cerr << "MZ header or segment:offset positioning changed\n";
        return 1;
    }
}
