#include <eastwood/IniFile.h>

#include <iostream>
#include <sstream>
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

} // namespace

int main()
{
    if (!editsPreservePresentation() || !emptyInputAndCurrentPosition()) {
        std::cerr << "INI stream or formatting regression\n";
        return 1;
    }
}
