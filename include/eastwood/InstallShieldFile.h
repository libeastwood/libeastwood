#ifndef EASTWOOD_INSTALLSHIELDFILE_H
#define EASTWOOD_INSTALLSHIELDFILE_H

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace eastwood {

// Read-only InstallShield 3 .Z archives (single volume, stored or DCL-compressed).
class InstallShieldFile {
public:
    explicit InstallShieldFile(const std::filesystem::path& path);
    [[nodiscard]] std::vector<std::string> names() const;
    [[nodiscard]] std::vector<uint8_t> read(std::string_view path);

private:
    struct Entry { uint32_t offset; uint32_t packed; uint32_t unpacked; bool stored; };
    std::ifstream _stream;
    std::map<std::string, Entry, std::less<>> _members;
};

} // namespace eastwood

#endif
