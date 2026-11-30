#include <eastwood/IniFile.h>

#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <utility>

namespace {

class NonSeekableInput : public std::streambuf {
public:
    explicit NonSeekableInput(std::string bytes) : bytes_(std::move(bytes))
    {
        setg(bytes_.data(), bytes_.data(), bytes_.data() + bytes_.size());
    }

private:
    std::string bytes_;
};

class InterruptedInput : public NonSeekableInput {
public:
    using NonSeekableInput::NonSeekableInput;

private:
    int_type underflow() override
    {
        throw std::runtime_error("simulated input failure");
    }
};

bool interruptedReadPropagates()
{
    InterruptedInput buffer("; comment before any section\nmode = stereo\n"
                            "[Sound]\nvolume = 40\n; trailing comment\n");
    std::istream stream(&buffer);
    stream.exceptions(std::ios::badbit);
    try {
        eastwood::IniFile ini(stream);
    } catch (const std::runtime_error &error) {
        return stream.bad() && std::string(error.what()) == "simulated input failure";
    }
    return false;
}

class LimitedOutput : public std::streambuf {
public:
    explicit LimitedOutput(std::streamsize limit) : remaining_(limit) {}
    std::string written;

private:
    std::streamsize xsputn(const char *data, std::streamsize count) override
    {
        const auto accepted = std::min(count, remaining_);
        written.append(data, static_cast<std::size_t>(accepted));
        remaining_ -= accepted;
        return accepted;
    }

    std::streamsize remaining_;
};

bool writeFailuresAreReported()
{
    std::istringstream input("first = 1\nsecond = 2\n");
    eastwood::IniFile ini(input);
    LimitedOutput buffer(15);
    std::ostream output(&buffer);
    if (ini.SaveChangesTo(output) || !output.bad() || buffer.written != "first = 1\r\nseco")
        return false;

    std::istringstream empty;
    eastwood::IniFile emptyIni(empty);
    if (emptyIni.SaveChangesTo(output))
        return false;

    LimitedOutput blocked(0);
    std::ostream throwing(&blocked);
    throwing.exceptions(std::ios::badbit);
    try {
        ini.SaveChangesTo(throwing);
    } catch (const std::ios_base::failure &) {
        return throwing.bad() && blocked.written.empty();
    }
    return false;
}

bool editsPreservePresentation()
{
    // Deliberately mix line endings, and omit the final terminator.
    NonSeekableInput buffer("; audio config\r\nmode = stereo\n\r\n[Sound]\n"
                            "  volume = 40  ; percent\r\n"
                            "  title = \"A # theme\"  # keep this\n"
                            "  enabled = On");
    std::istream stream(&buffer);
    eastwood::IniFile ini(stream);
    if (ini.getStringValue("", "mode") != "stereo" ||
        ini.getStringValue("Sound", "title") != "A # theme" ||
        !ini.getBoolValue("Sound", "enabled") || ini.getIntValue("Sound", "volume") != 40)
        return false;

    auto key = ini.KeyList_Open("Sound");
    for (const char *expected : {"volume", "title", "enabled"})
        if (ini.KeyList_EOF(key) || ini.KeyList_GetNextKey(&key) != expected)
            return false;
    if (!ini.KeyList_EOF(key))
        return false;

    ini.setIntValue("Sound", "volume", 75);
    ini.setStringValue("Sound", "title", "A ; theme");
    std::ostringstream output;
    return ini.SaveChangesTo(output) &&
           output.str() == "; audio config\r\nmode = stereo\r\n\r\n[Sound]\r\n"
                           "  volume = 75  ; percent\r\n"
                           "  title = \"A ; theme\"  # keep this\r\n"
                           "  enabled = On\r\n";
}

bool emptyInputAndCurrentPosition()
{
    std::istringstream empty;
    eastwood::IniFile emptyIni(empty);
    std::ostringstream output;
    if (emptyIni.getIntValue("absent", "key", 42) != 42 ||
        !emptyIni.SaveChangesTo(output) || !output.str().empty())
        return false;

    std::istringstream positioned("header\nnumber=81\n");
    std::string header;
    std::getline(positioned, header);
    eastwood::IniFile ini(positioned);
    return ini.getIntValue("", "number") == 81 &&
           ini.SaveChangesTo(output) && output.str() == "number=81\r\n";
}

bool repeatedEditsAndGlobalKeys()
{
    std::istringstream input("; preamble\n[Display]\n  name = \"X\"  ; retain this\n");
    eastwood::IniFile ini(input);
    ini.setStringValue("Display", "name", "Longer # title");
    if (ini.getStringValue("Display", "name") != "Longer # title")
        return false;
    ini.setStringValue("Display", "name", "");
    if (!ini.getStringValue("Display", "name").empty())
        return false;
    ini.setStringValue("Display", "name", "Y");
    ini.setIntValue("", "width", 1280);
    ini.setIntValue("", "height", 720);
    ini.setBoolValue("Audio", "enabled", true);

    std::ostringstream saved;
    if (!ini.SaveChangesTo(saved) ||
        saved.str() != "; preamble\r\nwidth = 1280\r\nheight = 720\r\n[Display]\r\n"
                       "  name = \"Y\"  ; retain this\r\n[Audio]\r\nenabled = true\r\n")
        return false;

    std::istringstream serialized(saved.str());
    eastwood::IniFile copy(serialized);
    return copy.getIntValue("", "width") == 1280 &&
           copy.getIntValue("", "height") == 720 &&
           copy.getStringValue("Display", "name") == "Y" &&
           copy.getBoolValue("Audio", "enabled");
}

bool firstKeyInEmptyFile()
{
    std::istringstream input;
    eastwood::IniFile ini(input);
    ini.setIntValue("", "lives", 3);
    std::ostringstream output;
    return ini.SaveChangesTo(output) && output.str() == "lives = 3\r\n";
}

} // namespace

int main()
{
    if (!editsPreservePresentation() || !emptyInputAndCurrentPosition() ||
        !repeatedEditsAndGlobalKeys() || !firstKeyInEmptyFile() ||
        !interruptedReadPropagates() || !writeFailuresAreReported()) {
        std::cerr << "INI stream or formatting regression\n";
        return 1;
    }
}
