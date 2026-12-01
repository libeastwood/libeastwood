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

    // Old callers can copy-construct XmiFile. A copy must still export the
    // same bytes after the original has gone out of scope.
    std::istringstream copyInput(std::string(xmi, sizeof(xmi) - 1), std::ios::binary);
    const auto copyAfterOriginalDies = [&] {
        const eastwood::XmiFile original(copyInput);
        return eastwood::XmiFile(original);
    };
    auto copy = copyAfterOriginalDies();
    std::ostringstream copiedOutput(std::ios::binary);
    if (copy.number_of_tracks() != 1 || copy.retrieve(0, copiedOutput) != bytes ||
        copiedOutput.view() != output.view()) {
        std::cerr << "Copied XMI lost events when the original was destroyed\n";
        return 1;
    }
}
