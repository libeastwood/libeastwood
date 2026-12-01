#ifndef EASTWOOD_ISOFILE_H
#define EASTWOOD_ISOFILE_H

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace eastwood {

// Read regular files in the primary ISO 9660 tree of a 2048-byte-sector image.
// Rock Ridge/Joliet names and interleaved or multi-extent files are not exposed.
class IsoFile {
public:
    explicit IsoFile(const std::filesystem::path& path);
    [[nodiscard]] std::vector<std::string> names() const;
    [[nodiscard]] std::vector<uint8_t> read(std::string_view path);

private:
    struct Extent { uint64_t offset; uint32_t size; };
    std::ifstream _stream;
    std::map<std::string, Extent, std::less<>> _members;
};

} // namespace eastwood

#endif
