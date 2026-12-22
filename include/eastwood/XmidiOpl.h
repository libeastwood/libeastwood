#ifndef EASTWOOD_XMIDI_OPL_H
#define EASTWOOD_XMIDI_OPL_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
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

// Optional IBK/SBI fields kept separate so that existing OplPatch and
// OplBank objects keep their layout. Voice 0 follows the input note.
// On MIDI channel 10, voices 6..10 use a fixed pitch before transposition.
struct OplPatchSettings {
    uint8_t voice{}; // 6 bass drum, 7 snare, 8 tom, 9 cymbal, 10 hi-hat
    int8_t transpose{};
    uint8_t pitch{};

    void validate() const;
};

struct OplBankSettings {
    std::array<OplPatchSettings, 128> programs{};
    std::array<OplPatchSettings, 128> percussion{};
    bool rhythmMode{false}; // Reserve OPL channels 6..8 for the entire track.
};

// Register-only readers for complete, caller-owned files. Invalid sizes or
// signatures, missing instruments and unsupported layouts throw std::invalid_argument.
[[nodiscard]] std::array<OplPatch, 128> readOplIbk(std::span<const uint8_t> data);
[[nodiscard]] OplPatch readOplSbi(std::span<const uint8_t> data);

// These overloads also decode and validate the optional playback fields.
// The destination settings are unchanged on failure.
[[nodiscard]] std::array<OplPatch, 128> readOplIbk(
    std::span<const uint8_t> data, std::array<OplPatchSettings, 128>& settings);
[[nodiscard]] OplPatch readOplSbi(std::span<const uint8_t> data, OplPatchSettings& settings);

// Westwood ADL has no layout signature. Select the number of entries in
// each pointer table explicitly (150, 250 for Dune II, or 500).
[[nodiscard]] OplPatch readOplAdl(std::span<const uint8_t> data,
                                  std::size_t instrument, std::size_t tableEntries = 250);

// The sink runs on the calling thread and borrows 1..1024 mono frames
// until it returns. Return false to stop immediately. A successful stream
// returns true. Input errors can occur after earlier blocks were delivered.
// Sink exceptions propagate to the caller. Use a producer thread, not the
// audio device callback, as decoding and synthesis can allocate or block.
using OplSampleSink = std::function<bool(std::span<const int16_t>)>;

[[nodiscard]] bool streamMidiOpl(
    std::span<const uint8_t> midi, const OplBank& bank, const OplSampleSink& sink,
    uint32_t sampleRate = 44100, uint32_t maxDurationSeconds = 300);

[[nodiscard]] bool streamXmidiOpl(
    std::istream& xmi, const OplBank& bank, const OplSampleSink& sink,
    std::size_t track = 0, uint32_t sampleRate = 44100, uint32_t maxDurationSeconds = 300);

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

// Pass settings alongside the bank to enable pitch metadata and, optionally,
// chip rhythm mode. All arguments are borrowed for this call only.
[[nodiscard]] bool streamMidiOpl(
    std::span<const uint8_t> midi, const OplBank& bank, const OplBankSettings& settings,
    const OplSampleSink& sink, uint32_t sampleRate = 44100, uint32_t maxDurationSeconds = 300);

[[nodiscard]] bool streamXmidiOpl(
    std::istream& xmi, const OplBank& bank, const OplBankSettings& settings,
    const OplSampleSink& sink, std::size_t track = 0, uint32_t sampleRate = 44100,
    uint32_t maxDurationSeconds = 300);

[[nodiscard]] std::vector<int16_t> renderMidiOpl(
    std::span<const uint8_t> midi, const OplBank& bank, const OplBankSettings& settings,
    uint32_t sampleRate = 44100, uint32_t maxDurationSeconds = 300);

[[nodiscard]] std::vector<int16_t> renderXmidiOpl(
    std::istream& xmi, const OplBank& bank, const OplBankSettings& settings,
    std::size_t track = 0, uint32_t sampleRate = 44100, uint32_t maxDurationSeconds = 300);

} // namespace eastwood
#endif
