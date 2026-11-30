#include <eastwood/IStream.h>
#include <eastwood/XmiFile.h>

#include <iostream>
#include <sstream>
#include <string>

int main()
{
    // One directory-less XMID track. Program 5 at time 0; note 60 starts
    // after 2 XMI ticks and lasts 4, then the track ends after 90 more.
    constexpr char xmi[] =
        "FORM\x00\x00\x00\x18" "XMID"
        "EVNT\x00\x00\x00\x0c"
        "\xc0\x05" "\x02\x90\x3c\x64\x04" "\x28\x32\xff\x2f\x00";
    std::stringbuf input(std::string(xmi, sizeof(xmi) - 1), std::ios::in | std::ios::binary);
    eastwood::IStream stream(&input);
    eastwood::XmiFile file(stream);

    // This exercises the type-0 header, 60 PPQN, synthesized note-off
    // (MIDI running status) and a two-byte MIDI delta before End of Track.
    constexpr char midi[] =
        "MThd\x00\x00\x00\x06\x00\x00\x00\x01\x00\x3c"
        "MTrk\x00\x00\x00\x0f"
        "\x00\xc0\x05" "\x06\x90\x3c\x64" "\x0c\x3c\x00" "\x82\x02\xff\x2f\x00";
    std::ostringstream output(std::ios::binary);
    const auto bytes = file.retrieve(0, output);
    if (file.number_of_tracks() != 1 || bytes != sizeof(midi) - 1 ||
        output.str() != std::string(midi, sizeof(midi) - 1)) {
        std::cerr << "XMI conversion did not produce the expected MIDI track\n";
        return 1;
    }
}
