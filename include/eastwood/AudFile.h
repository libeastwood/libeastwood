#ifndef EASTWOOD_AUDFILE_H
#define EASTWOOD_AUDFILE_H

#include <cstdint>
#include <iosfwd>
#include <vector>

#include "eastwood/Sound.h"

namespace eastwood {

// Decode Westwood AUD files with mono 8-bit SND1 or 16-bit IMA ADPCM samples.
class AudFile {
public:
    explicit AudFile(std::istream& input);
    [[nodiscard]] Sound getSound() const;

private:
    uint16_t _frequency;
    uint8_t _channels;
    uint8_t _sampleBits;
    std::vector<uint8_t> _pcm;
};

} // namespace eastwood

#endif
