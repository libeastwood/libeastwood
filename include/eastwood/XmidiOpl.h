#ifndef EASTWOOD_XMIDI_OPL_H
#define EASTWOOD_XMIDI_OPL_H

#include <cstddef>
#include <cstdint>
#include <istream>
#include <span>
#include <vector>

namespace eastwood {

// Decode an existing standard MIDI format-0 stream to mono signed 16-bit PCM.
// Intended for simple MIDI sound effects. A fixed generic OPL2 instrument is
// used: this does not emulate General MIDI patches or provide accurate
// reproduction of Westwood sound banks. Raises std::invalid_argument for
// unsupported or truncated MIDI and std::length_error for excessive duration.
[[nodiscard]] std::vector<int16_t> renderMidiOpl(
    std::span<const uint8_t> midi, uint32_t sampleRate = 44100,
    uint32_t maxDurationSeconds = 300);

// Convert one XMI track to standard MIDI and render through the existing OPL2
// emulator. The input stream is borrowed for this synchronous call only.
[[nodiscard]] std::vector<int16_t> renderXmidiOpl(
    std::istream& xmi, std::size_t track = 0, uint32_t sampleRate = 44100,
    uint32_t maxDurationSeconds = 300);

} // namespace eastwood
#endif
