#include <eastwood/IStream.h>
#include <eastwood/XmiFile.h>

#include <algorithm>
#include <iostream>
#include <sstream>
#include <streambuf>
#include <string>
#include <string_view>

namespace {

class NonSeekableOutput : public std::streambuf {
public:
    std::string bytes;
    std::size_t writeCalls = 0;

private:
    int_type overflow(int_type value) override
    {
        if (!traits_type::eq_int_type(value, traits_type::eof()))
            bytes.push_back(traits_type::to_char_type(value));
        return traits_type::not_eof(value);
    }

    std::streamsize xsputn(const char *data, std::streamsize count) override
    {
        ++writeCalls;
        bytes.append(data, static_cast<std::size_t>(count));
        return count;
    }
};

class LimitedOutput : public std::streambuf {
public:
    explicit LimitedOutput(std::streamsize limit) : remaining_(limit) {}
    std::string bytes;

private:
    std::streamsize xsputn(const char *data, std::streamsize count) override
    {
        const auto accepted = std::min(count, remaining_);
        remaining_ -= accepted;
        bytes.append(data, static_cast<std::size_t>(accepted));
        return accepted;
    }

    std::streamsize remaining_;
};

bool failedWritesAreReported(eastwood::XmiFile &file, std::string_view midi)
{
    // Enough room for both headers and the first few event bytes.
    constexpr std::streamsize limit = 25;
    LimitedOutput limited(limit);
    std::ostream output(&limited);
    if (file.retrieve(0, output) != -1 || !output.bad() ||
        limited.bytes != midi.substr(0, limit))
        return false;
    if (file.retrieve(0, output) != -1 || limited.bytes.size() != limit)
        return false;

    LimitedOutput shortHeader(13);
    std::ostream partial(&shortHeader);
    if (file.retrieve(0, partial) != -1 || !partial.bad() ||
        shortHeader.bytes != midi.substr(0, 13))
        return false;

    LimitedOutput blocked(0);
    std::ostream throwing(&blocked);
    throwing.exceptions(std::ios::badbit);
    try {
        file.retrieve(0, throwing);
    } catch (const std::ios_base::failure &) {
        return throwing.bad() && blocked.bytes.empty();
    }
    return false;
}

bool exportsMultipleTracksIndependently()
{
    // Track 0 starts at 500,000 us/quarter and ignores a subsequent
    // tempo; track 1 starts at 400,000. Their MIDI divisions are 180 and 144.
    constexpr char xmi[] =
        "FORM\x00\x00\x00\x0e" "XDIR"
        "INFO\x00\x00\x00\x02\x02\x00"
        "CAT \x00\x00\x00\x4a" "XMID"
        "FORM\x00\x00\x00\x1e" "XMID"
        "EVNT\x00\x00\x00\x12" "\xff\x51\x03\x07\xa1\x20"
        "\xc0\x05" "\xff\x51\x03\x06\x1a\x80" "\x04\xff\x2f\x00"
        "FORM\x00\x00\x00\x18" "XMID"
        "EVNT\x00\x00\x00\x0c" "\xff\x51\x03\x06\x1a\x80"
        "\xc1\x08\x07\xff\x2f\x00";
    constexpr char first[] =
        "MThd\x00\x00\x00\x06\x00\x00\x00\x01\x00\xb4"
        "MTrk\x00\x00\x00\x0e" "\x00\xff\x51\x03\x07\xa1\x20"
        "\x00\xc0\x05\x0c\xff\x2f\x00";
    constexpr char second[] =
        "MThd\x00\x00\x00\x06\x00\x00\x00\x01\x00\x90"
        "MTrk\x00\x00\x00\x0e" "\x00\xff\x51\x03\x06\x1a\x80"
        "\x00\xc1\x08\x15\xff\x2f\x00";
    std::istringstream input(std::string(xmi, sizeof(xmi) - 1), std::ios::binary);
    eastwood::XmiFile file(input);
    if (file.number_of_tracks() != 2)
        return false;
    const auto matches = [&file](uint32_t index, std::string_view expected) {
        std::ostringstream output(std::ios::binary);
        return file.retrieve(index, output) == static_cast<int32_t>(expected.size()) &&
               output.view() == expected;
    };
    // Spot accidental reuse of the last track or advancing of shared state.
    return matches(1, {second, sizeof(second) - 1}) &&
           matches(0, {first, sizeof(first) - 1}) &&
           matches(1, {second, sizeof(second) - 1});
}

bool noteDurationAtVlqBoundary()
{
    // XMI time is scaled by three, so 42 and 43 XMI ticks export as
    // 126 and 129 MIDI ticks, straddling the one-byte VLQ limit.
    for (unsigned char ticks : {42, 43}) {
        char xmi[] =
            "FORM\x00\x00\x00\x14" "XMID"
            "EVNT\x00\x00\x00\x08" "\x90\x3c\x64\x00\x2c\xff\x2f\x00";
        xmi[23] = static_cast<char>(ticks);
        std::stringbuf buffer(std::string(xmi, sizeof(xmi) - 1), std::ios::in | std::ios::binary);
        eastwood::IStream input(&buffer);
        eastwood::XmiFile file(input);
        std::ostringstream output(std::ios::binary);
        constexpr char oneByte[] =
            "MThd\x00\x00\x00\x06\x00\x00\x00\x01\x00\x3c"
            "MTrk\x00\x00\x00\x0b" "\x00\x90\x3c\x64\x7e\x3c\x00\x06\xff\x2f\x00";
        constexpr char twoBytes[] =
            "MThd\x00\x00\x00\x06\x00\x00\x00\x01\x00\x3c"
            "MTrk\x00\x00\x00\x0c" "\x00\x90\x3c\x64\x81\x01\x3c\x00\x03\xff\x2f\x00";
        const auto expected = ticks == 42 ? std::string_view(oneByte, sizeof(oneByte) - 1)
                                          : std::string_view(twoBytes, sizeof(twoBytes) - 1);
        if (file.retrieve(0, output) != static_cast<int32_t>(expected.size()) ||
            output.view() != expected)
            return false;
    }
    return true;
}

bool exportsLongSystemEvent()
{
    // Two program changes share running status, but the third must
    // repeat its status after a SysEx message with a two-byte length.
    std::string payload(127, '\x01');
    payload += static_cast<char>(0xf7);
    std::string xmi("FORM\0\0\0\x98" "XMIDEVNT\0\0\0\x8c", 20);
    xmi.append("\xc0\x05\xc0\x06\xf0\x81\0", 7);
    xmi += payload;
    xmi.append("\xc0\x07\xff\x2f\0", 5);

    std::string expected("MThd\0\0\0\x06\0\0\0\x01\0\x3c"
                         "MTrk\0\0\0\x90", 22);
    expected.append("\0\xc0\x05\0\x06\0\xf0\x81\0", 9);
    expected += payload;
    expected.append("\0\xc0\x07\0\xff\x2f\0", 7);
    std::istringstream input(xmi, std::ios::binary);
    eastwood::XmiFile file(input);
    std::ostringstream output(std::ios::binary);
    return file.retrieve(0, output) == static_cast<int32_t>(expected.size()) &&
           output.view() == expected;
}

} // namespace

int main()
{
    // One directory-less XMID track. Program 5 at time 0; note 60 starts
    // after 2 XMI ticks and lasts 4, then the track ends after 90 more across four delay bytes.
    constexpr char xmi[] =
        "FORM\x00\x00\x00\x20" "XMID"
        "EVNT\x00\x00\x00\x14"
        "\xff\x03\x03" "Dun" "\xc0\x05" "\x02\x90\x3c\x64\x04" "\x0a\x14\x1e\x1e\xff\x2f\x00";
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
    if (file.retrieve(0, pipe) != bytes || buffer.bytes != output.str() || buffer.writeCalls != 2) {
        std::cerr << "MIDI bytes changed when writing to a non-seekable stream\n";
        return 1;
    }
    if (!failedWritesAreReported(file, std::string_view(midi, sizeof(midi) - 1))) {
        std::cerr << "MIDI export did not report a failed stream write\n";
        return 1;
    }
    if (!exportsMultipleTracksIndependently()) {
        std::cerr << "XMI directory did not export both tracks independently\n";
        return 1;
    }
    if (!exportsLongSystemEvent()) {
        std::cerr << "MIDI system payload or running status changed\n";
        return 1;
    }
    if (!noteDurationAtVlqBoundary()) {
        std::cerr << "MIDI note duration changed at the VLQ byte boundary\n";
        return 1;
    }
}
