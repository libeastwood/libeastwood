#ifndef EASTWOOD_XMIDI_OPL_H
#define EASTWOOD_XMIDI_OPL_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <span>
#include <vector>

namespace eastwood {

// Register pairs for modulator/carrier at 0x20, 0x40, 0x60, 0x80, 0xe0,
// followed by the channel feedback/connection register at 0xc0.
struct OplPatch {
    std::array<uint8_t, 11> registers{
        0x01, 0x01, 0x3f, 0x00, 0xf2, 0xf2, 0x77, 0x77, 0x00, 0x00, 0x01
    };
};

// Program numbers are zero-based. Channel 10 uses note numbers instead.
// Unspecified entries use the same generic instrument as the no-bank API.
struct OplBank {
    std::array<OplPatch, 128> programs{};
    std::array<OplPatch, 128> percussion{};
};

// Render standard MIDI format 0 as mono signed 16-bit PCM. The optional
// caller-supplied bank is borrowed for this synchronous call. Throws
// std::invalid_argument for malformed MIDI and std::length_error when
// the score exceeds the duration cap, including fractional sample time.
[[nodiscard]] std::vector<int16_t> renderMidiOpl(
    std::span<const uint8_t> midi, uint32_t sampleRate = 44100,
    uint32_t maxDurationSeconds = 300);

[[nodiscard]] std::vector<int16_t> renderMidiOpl(
    std::span<const uint8_t> midi, const OplBank& bank,
    uint32_t sampleRate = 44100, uint32_t maxDurationSeconds = 300);

// Convert one XMI track to standard MIDI and render through the existing OPL2
// emulator. The input stream is borrowed for this synchronous call only.
[[nodiscard]] std::vector<int16_t> renderXmidiOpl(
    std::istream& xmi, std::size_t track = 0, uint32_t sampleRate = 44100,
    uint32_t maxDurationSeconds = 300);

[[nodiscard]] std::vector<int16_t> renderXmidiOpl(
    std::istream& xmi, const OplBank& bank, std::size_t track = 0,
    uint32_t sampleRate = 44100, uint32_t maxDurationSeconds = 300);

} // namespace eastwood
#endif
