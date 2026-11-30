#include <eastwood/IStream.h>
#include <eastwood/XmiFile.h>

#include <iostream>
#include <sstream>
#include <streambuf>
#include <string>

namespace {

class NonSeekableOutput : public std::streambuf {
public:
    std::string bytes;

private:
    int_type overflow(int_type value) override
    {
        if (!traits_type::eq_int_type(value, traits_type::eof()))
            bytes.push_back(traits_type::to_char_type(value));
        return traits_type::not_eof(value);
    }

    std::streamsize xsputn(const char *data, std::streamsize count) override
    {
        bytes.append(data, static_cast<std::size_t>(count));
        return count;
    }
};

} // namespace

int main()
{
    // One directory-less XMID track. Program 5 at time 0; note 60 starts
    // after 2 XMI ticks and lasts 4, then the track ends after 90 more.
    constexpr char xmi[] =
        "FORM\x00\x00\x00\x1e" "XMID"
        "EVNT\x00\x00\x00\x12"
        "\xff\x03\x03" "Dun" "\xc0\x05" "\x02\x90\x3c\x64\x04" "\x28\x32\xff\x2f\x00";
    std::stringbuf input(std::string(xmi, sizeof(xmi) - 1), std::ios::in | std::ios::binary);
    eastwood::IStream stream(&input);
    eastwood::XmiFile file(stream);

    // This exercises the type-0 header, 60 PPQN, synthesized note-off
    // (MIDI running status) and a two-byte MIDI delta before End of Track.
    constexpr char midi[] =
        "MThd\x00\x00\x00\x06\x00\x00\x00\x01\x00\x3c"
        "MTrk\x00\x00\x00\x16"
        "\x00\xff\x03\x03" "Dun" "\x00\xc0\x05" "\x06\x90\x3c\x64" "\x0c\x3c\x00" "\x82\x02\xff\x2f\x00";
    std::ostringstream output(std::ios::binary);
    const auto bytes = file.retrieve(0, output);
    if (file.number_of_tracks() != 1 || bytes != sizeof(midi) - 1 ||
        output.str() != std::string(midi, sizeof(midi) - 1)) {
        std::cerr << "XMI conversion did not produce the expected MIDI track\n";
        return 1;
    }
    NonSeekableOutput buffer;
    std::ostream pipe(&buffer);
    pipe.exceptions(std::ios::failbit | std::ios::badbit);
    if (file.retrieve(0, pipe) != bytes || buffer.bytes != output.str()) {
        std::cerr << "MIDI bytes changed when writing to a non-seekable stream\n";
        return 1;
    }
}
