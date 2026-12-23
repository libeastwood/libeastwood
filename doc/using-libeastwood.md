# Working with Westwood assets

The command-line tool is `eastwood`; the Python extension is `pyeastwood`.
See [INSTALL](../INSTALL) for build and installation instructions. Run
`eastwood --help` to see the installed modes and `eastwood --pcx --help`
(or another mode) to see its options.

## Command line

```sh
eastwood --pcx INPUT.PCX --scale 2x -o OUTPUT.BMP
eastwood --aud INPUT.AUD -o OUTPUT.WAV
eastwood --xmi INPUT.XMI --count
eastwood --xmi INPUT.XMI --index 0 -o OUTPUT.MID
eastwood --xmi INPUT.XMI --index 0 --opl --sample-rate 44100 -o OUTPUT.WAV
eastwood --iso DISC.ISO --list
eastwood --isz DATA.Z --read SUBDIR/FILE.BIN > FILE.BIN
```

Track indices start at zero. PCX conversion works without `--scale` and
uses the palette stored in the image. For PCX, AUD and XMI, you can also
pass `ARCHIVE.PAK:MEMBER` instead of a standalone filename. Quote paths
that contain spaces. For ISO and InstallShield, `--read` writes the named
member's exact bytes to standard output; `--list` shows the names to use.

## Python

The file-format constructors below accept bytes-like data, not filenames.
Use `Path.read_bytes()` for a standalone file.

```python
from pathlib import Path
from pyeastwood import AudFile, PcxFile, Surface, XmiFile

image = PcxFile(Path("INPUT.PCX").read_bytes()).getSurface()
bmp_image = Surface.fromBMP(Path("INPUT.BMP").read_bytes())
Path("OUTPUT.BMP").write_bytes(image.saveBMP())

sound = AudFile(Path("INPUT.AUD").read_bytes()).getSound()
Path("OUTPUT.WAV").write_bytes(sound.saveWAV())

music = XmiFile(Path("INPUT.XMI").read_bytes())
if len(music):
    Path("OUTPUT.MID").write_bytes(music.saveMIDI(0))
```

The ISO and InstallShield readers take paths instead. Both expose
`names()` and `read(name)` without extracting to disk:

```python
from pyeastwood import InstallShieldFile, IsoFile

for archive in (IsoFile("DISC.ISO"), InstallShieldFile("DATA.Z")):
    for name in archive.names():
        print(name, len(archive.read(name)))
```

Additional Python operations:

| Data | Operations |
| --- | --- |
| Indexed PCX and CPS | `Surface.savePCX()`, `Surface.saveCPS(embed_palette=True)` |
| Dune II sprites and animations | `ShpFile.saveDuneSHP(frames)`, `WsaFile.saveDuneWSA(frames)` |
| PAL | `PalFile(data).getPalette()`, `palette.savePAL()`; use `full_rgb=True` at both ends for exact 8-bit RGB |
| TMP terrain | `TmpFile(data).getTile(index, palette)` or `.getSurface(palette)` for an atlas |
| VQP blends | `VqpFile(data).getAverage(a, b)` or `VqpFile.fromPalette(palette, metric="redmean")` |
| FNT fonts | `FntFile(data).measure(text_bytes)`; `.render(text_bytes, surface)` returns a drawn copy |
| INI configuration | `IniFile(data).get(section, key)`, `.set(section, key, value)` and `.saveINI()` |

## Measuring Format80 and Super-xBR

The graphics parity test compares compressed bytes and RGB24 output against
the implementations from `f406492`. It also checks individual RGB components
near vector boundaries and every possible start of a four-byte fill within
a Format80 literal block.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DLIBEASTWOOD_BUILD_BENCHMARKS=ON
cmake --build build --target eastwood-graphics-parity-test eastwood-graphics-benchmark
ctest --test-dir build -R graphics-format80-superxbr-parity --output-on-failure
./build/test/eastwood-graphics-benchmark test
```

The benchmark checks output first, then alternates the order of the old
and current implementations for nine pairs. It reports the median time per
operation on synthetic 320×200 frames. Passing the optional `test` directory
also measures two CPS images, a PCX image and all 11 frames of the WSA
fixture. The WSA result covers the complete batch, with Format40 deltas
prepared before timing Format80. The ratio is the reference median
divided by the current median. Values above one mean faster execution.
Results include the full encoder or all three scaling passes. Frame rate
in a game also depends on rendering, asset access and the mix of images.

## Bitmap decoding

`eastwood::BmpFile(stream).getSurface()` reads uncompressed Windows BMP
(8-bit indexed or 24-bit RGB, including bottom-up and top-down rows) without
requiring a seekable input stream. In Python use `Surface.fromBMP(data)` with
bytes-like input. Other BMP depths and compression methods are intentionally
rejected rather than silently misdecoded.

## Scope

- PCX reading and writing here is for 8-bit indexed images.
- AUD supports 8-bit mono SND1 and 16-bit IMA ADPCM (mono and stereo).
- ISO supports the primary ISO 9660 tree with 2048-byte sectors, not
  Rock Ridge or Joliet names or multi-extent files.
- InstallShield supports single-volume version 3 archives, not later CAB variants.
- The WSA writer produces original Dune II WSA with an external palette.
  The SHP writer targets Dune II rather than C&C SHP.

## Format40 literal scanning

The Format40 XOR delta encoder uses bounded AVX2 or AVX-512BW comparisons
to locate the earliest unchanged byte or four-equal-byte XOR run in nonzero
literal segments. Short segments and machines without those instruction sets
use the scalar implementation. The command limits, order, output bytes and
public API remain unchanged. The scanner checks an additional three bytes
only when the input contains that lookahead; otherwise it uses scalar tails.

The independent original Format40 encoder in
`test/format40_prior_reference.cpp` is used by the optional full-encoder
benchmark (not a gameplay frame-rate test). Build with
`-DLIBEASTWOOD_BUILD_BENCHMARKS=ON` and run
`./build/test/eastwood-format40-literal-benchmark`.
The benchmark compares whole encoded streams before recording paired
timings for five 320x200 synthetic XOR-delta patterns.

## C encoder API, version 1

The installed `eastwood/CApi.h` header compiles in C. The three
`eastwood_c_encode_format*` functions return status codes and allocate
`eastwood_c_buffer` results with `malloc`. Pass a fresh empty output buffer,
then release it with `eastwood_c_buffer_free()`. The API translates exceptions
into error codes. `eastwood_c_api_version()` currently returns 1.

## Dune II seeded terrain

Include `<eastwood/DuneMapSeed.h>` and link libeastwood.
`eastwood::generateDune2Map(seed)` returns all 4,096 tile words in row order.
Each call has independent PRNG state and requires no SDL runtime.

## MIDI and XMIDI sound effects

The CLI normally exports MIDI. Use `--opl` to render a mono PCM16 WAV file
directly from a standalone XMI file or a PAK member. `--sample-rate` accepts
8,000 to 96,000 Hz (default 44,100). `--max-duration` sets a limit of 1 to
300 seconds (default 300). A longer score raises an error before the CLI opens
the output. The final release lasts up to 160 ms within that limit.

In C++, include `<eastwood/XmidiOpl.h>`. Both functions run synchronously
and return `std::vector<int16_t>`. The caller retains ownership of the input.
`renderMidiOpl` accepts format-0 MIDI with a ticks-per-quarter-note timebase.
`renderXmidiOpl` converts one zero-based XMIDI track before synthesis.

```cpp
eastwood::OplBank bank;
bank.programs[5].registers[1] = 2; // Double the carrier multiplier.
bank.percussion[60] = bank.programs[5];
auto samples = eastwood::renderXmidiOpl(inputStream, bank, 0, 44100);
auto effect = eastwood::renderMidiOpl(midiBytes, bank, 16000);
```

Omit the bank for a generic instrument. Program changes affect subsequent
notes on that channel. MIDI channel 10 uses a separate table indexed by note.
Each table has 128 entries numbered 0 to 127. The first ten bytes of a patch
are modulator/carrier pairs for registers `0x20`, `0x40`, `0x60`, `0x80`
and `0xe0`. The last byte sets feedback and connection at `0xc0`. Velocity
attenuates the operators routed to the output. Unmapped entries retain the
generic sound. The synthesizer supports nine melodic voices, running status,
tempo changes and controllers 120 and 123. Drum patches also use melodic
voices by default. Supply your own instrument data to change their sound.

Python accepts dictionaries of 11-byte patches and returns signed mono
PCM16LE bytes. This example changes program 5 and percussion note 60.

```python
from pathlib import Path
from pyeastwood import XmiFile

track = XmiFile(Path("INPUT.XMI").read_bytes())
patch = bytes.fromhex("01 02 3f 00 f2 f2 77 77 00 00 01")
pcm = track.renderOpl(track=0, sampleRate=16000, maxDurationSeconds=10,
                      programs={5: patch}, percussion={60: patch})
```

### Import instruments

Load an IBK bank by program number or by percussion note. Override a program
with an SBI file or an instrument from a Westwood ADL file. All numbers are
zero-based. The following command assigns SBI to program 5 and ADL
instrument 7 to program 12.

```sh
eastwood --xmi INPUT.XMI --opl --ibk MELODY.IBK --drum-ibk DRUMS.IBK \
  --sbi 5 PIANO.SBI --adl 12 7 SOUND.PAK:TRACK.ADL -o OUTPUT.WAV
```

All instrument options accept standalone files and PAK members. The CLI
applies the IBK bank first, then repeated `--sbi` overrides and finally
`--adl` overrides. The last assignment in each group wins. Use
`--drum-sbi NOTE FILE` to override one percussion note after `--drum-ibk`.

```python
programs = XmiFile.readOplIbk(Path("MELODY.IBK").read_bytes())
programs[5] = XmiFile.readOplSbi(Path("PIANO.SBI").read_bytes())
patch = XmiFile.readOplAdl(Path("TRACK.ADL").read_bytes(), 7)
pcm = track.renderOpl(programs=programs, percussion={60: patch})
```

The corresponding C++ functions take byte spans and return values that
remain valid after releasing the file data.

```cpp
eastwood::OplBank custom;
custom.programs = eastwood::readOplIbk(ibkBytes);
custom.programs[5] = eastwood::readOplSbi(sbiBytes);
custom.percussion[60] = eastwood::readOplAdl(adlBytes, 7);
```

The reader for [IBK files](https://moddingwiki.shikadi.net/wiki/IBK_Format) expects
3,204 bytes including the name table. [SBI files](https://moddingwiki.shikadi.net/wiki/SBI_Format)
may omit up to five padding bytes (47 to 52 bytes total). Both readers
import the 11 OPL2 register bytes by default. Program order comes from
the supplied bank. Names are ignored and no General MIDI mapping is inferred.

[Westwood ADL](https://moddingwiki.shikadi.net/wiki/ADL_Format) lacks a layout
signature. Supply the number of pointers per table as the third argument
or with `--adl-entries`. The default is 250 (Dune II). Use 150 for the early
layout or 500 for the layout with a 500-byte primary index. The reader checks
the selected instrument pointer and record bounds. It does not execute track
commands or validate unrelated entries. Choosing the wrong layout can still
produce a plausible offset.

### Instrument tuning and rhythm mode

Use `--opl-metadata` to apply signed semitone offsets from IBK or extended
SBI records. A marked drum on MIDI channel 10 starts from its fixed pitch
(including zero), then applies the offset. Other notes start at the incoming
key. The result is clamped to 0..127 before the chip's frequency limits.
Note-off still matches the original MIDI key. Use the default register-only
import with banks that store unrelated data in the optional fields.

`--opl-rhythm` also enables metadata and reserves OPL channels 6, 7 and 8
for five percussion voices for the whole track. Six melodic voices remain.
Untagged drums use the melodic voice pool. With metadata alone, all nine
melodic voices remain available and tagged drums still use their fixed pitch.

```sh
eastwood --xmi INPUT.XMI --opl --ibk GM.IBK --drum-ibk KIT.IBK \
  --drum-sbi 36 KICK.SBI --opl-rhythm -o SONG.WAV
```

| IBK/SBI voice | Instrument | OPL channel (zero-based) | Operator |
| --- | --- | --- | --- |
| 6 | Bass drum | 6 | Both |
| 7 | Snare | 7 | Carrier |
| 8 | Tom | 8 | Modulator |
| 9 | Cymbal | 8 | Carrier |
| 10 | Hi-hat | 7 | Modulator |

Snare and hi-hat share a pitch, as do tom and cymbal. The latest hit
sets that channel's pitch. Each drum has a separate gate. When different
MIDI keys trigger the same drum, only the most recent key can release it.
The emulator now generates percussion noise per chip. Raw rhythm playback
can therefore differ from earlier builds that consumed the process RNG.
The tests compare playback with direct register writes on the same emulator.

In Python, `metadata=True` returns 14 bytes per patch. The extra bytes
are the voice (0 for melodic, or 6..10), signed transpose and fixed pitch.
The renderer accepts both 11- and 14-byte patches in the same dictionary.
A tagged drum must have a pitch in 0..127. Malformed metadata raises
`ValueError` in Python or `std::invalid_argument` in C++.

```python
programs = XmiFile.readOplIbk(Path("GM.IBK").read_bytes(), metadata=True)
drums = XmiFile.readOplIbk(Path("KIT.IBK").read_bytes(), metadata=True)
drums[36] = XmiFile.readOplSbi(Path("KICK.SBI").read_bytes(), metadata=True)
pcm = track.renderOpl(programs=programs, percussion=drums, rhythmMode=True)
```

The C++ readers can fill a separate settings table. Keep settings and
patches together when replacing an entry. Clear that entry's settings
when replacing it with a register-only patch.

```cpp
eastwood::OplBank kit;
eastwood::OplBankSettings settings;
kit.programs = eastwood::readOplIbk(programBytes, settings.programs);
kit.percussion = eastwood::readOplIbk(drumBytes, settings.percussion);
kit.percussion[36] = eastwood::readOplSbi(kickBytes, settings.percussion[36]);
settings.rhythmMode = true;
auto audio = eastwood::renderMidiOpl(midiBytes, kit, settings, 44100);
```

### Stream audio

`streamMidiOpl` and `streamXmidiOpl` run synchronously. They deliver the same
signed 16-bit mono samples as offline rendering without holding the entire
PCM output. XMIDI conversion still decodes MIDI tracks first. Pass an
`OplBank` or `{}` for the generic instrument.

```cpp
bool complete = eastwood::streamXmidiOpl(inputStream, custom,
    [&](std::span<const int16_t> frames) {
        return writeToDevice(frames); // Copy or consume before returning.
    }, 0, 44100);
```

The sink borrows 1 to 1,024 frames per call. Return `false` to cancel
immediately, including during the release tail. The stream returns `false`
on cancellation and `true` on completion. Exceptions propagate to the
caller. Earlier samples may already have been delivered if parsing fails.
Keep the input and bank valid and unchanged until the call returns.
Run synthesis on a producer thread because decoding and the emulator can
allocate or block.

The standalone playback example requires SDL3 3.2 or newer. Only this
executable links to SDL3. The optional second argument is an IBK program
bank. The player also accepts `--drum-ibk`, `--opl-metadata` and `--opl-rhythm`.

```sh
cmake -S . -B build -DLIBEASTWOOD_BUILD_EXAMPLES=ON -DLIBEASTWOOD_BUILD_SDL3_PLAYER=ON
cmake --build build --target eastwood-example-play
./build/examples/eastwood-example-play INPUT.XMI MELODY.IBK --drum-ibk KIT.IBK --opl-rhythm
```

## EMC interpreter

Construct `eastwood::EmcVm` from a byte span containing an EMC2 file with
ORDR and DATA chunks. `run(entryIndex, instructionBudget, onExecute)` returns
the register values, stack, return value and instruction count. Each run
starts fresh. The default budget is 100,000 instructions. The stack holds
up to 1,024 words including two reserved words per call. The VM checks
entry points and branch destinations against instruction boundaries.

`pushOp 1` followed by a compact `goto` starts a call. Arguments remain
on the caller's stack. `pushframePluArg 1` reads the last argument.
`spsub n` reserves zeroed locals, `pushframeMinArg 1` reads the first
and `spadd n` discards them. Use the corresponding `popframe` instructions
to store values. Balance the stack before returning from a nested call.

`popret` stores a result and continues. `pushOp 0` reads that result.
`popret (Return)` restores a saved frame. At the outermost level this
operation takes the top value and ends the run. `return` instead pops a
result and a word address to resume at. This small Team script returns 42.

```text
[Team]
[Normal]
push 21
pushOp 1
goto twice
spadd 1
pushOp 0
popret (Return)
twice:
pushframePluArg 1
push 2
evaluate Multiply
popret
popret (Return)
```

Byte immediates are sign-extended. Use `pushWord 255` for positive 255.
Historical listing names for evaluation operations 0 and 1 mean logical AND
and OR. Operations 4 through 7 produce `<`, `<=`, `>` and `>=` respectively.
The opcode conventions were cross-checked against the
[OpenDUNE script engine](https://github.com/OpenDUNE/OpenDUNE/blob/5b3905d59e80c85ef0e0e6d8123b9934b0da29ac/src/script/script.c).

### Hosting game functions

`run()` calls the supplied handler synchronously on `execute`. It receives
the function number and a mutable `EmcVmState` and can set `returnValue`.
This interface still accepts custom tables. `EmcVm::type()` returns
`script_INVALID` for an unrecognized ORDR length.

For delayed answers, construct `eastwood::EmcVmSession` with an `EmcVm`,
an optional entry index and an optional instruction budget. It owns the
program and runs to the first `execute` or the end of the script. Each
`resume(result)` writes a 16-bit return value and continues to the next
call or the end. The same instruction budget covers the entire session,
including every `execute`. The host controls scheduling and its own resource
use. After an execution error, discard the session.

* `function()` returns an optional slot number. Zero is a valid slot.
  An empty optional after successful execution means the script has ended.
  `state()` exposes the current registers, operand stack and result for inspection.
* `argument(1)` peeks at the top word, `argument(2)` at the word below it.
  A peek cannot cross a call frame. The host determines how many arguments
  a function takes. The script cleans them up with `spadd`.
* A session checks the slot against the script type before handing it to
  the host. In assembly, `execute` accepts either a name or a decimal slot.
  `execute Null` selects the first matching slot. Later slots with the same
  name are printed numerically to preserve them across reassembly.

| Script | ORDR entries | Slots | Delay | Example query |
| --- | ---: | ---: | ---: | --- |
| Team | 6 | 0–14 | 0 | 2, number of members |
| Build | 19 | 0–24 | 0 | 13, current state |
| Unit | 27 | 0–63 | 16 | 0, detail selected by argument 1 |

`eastwood-example-emc input.emc --simulate-delay` answers only `Delay`.
It advances a simulated clock by `argument(1) / 5` ticks and returns that
count, following [OpenDUNE's Delay function](https://github.com/OpenDUNE/OpenDUNE/blob/5b3905d59e80c85ef0e0e6d8123b9934b0da29ac/src/script/general.c).
A real host can defer `resume` until those ticks have passed. Without the
flag, the example rejects all engine calls.

### Saving an EMC session

```cpp
auto bytes = session.serialize();
auto loaded = eastwood::EmcVmSession::restore(bytes, 100000, &program);
if (auto slot = loaded.function()) {
    // Supply the result of this pending call exactly once, when due.
    loaded.resume(hostReply(*slot));
}
```

A snapshot owns the script and can be restored with just `restore(bytes)`.
Restoration never executes instructions or invokes the host. A pending
`execute` has already consumed one instruction. Loading preserves both the
count and the original limit. The optional second argument caps the original
limit (default: the largest local `size_t`), and the third requires an exact
match of the ORDR and DATA words with a known script. Use both for game loads.
An invalid snapshot raises `std::invalid_argument`. A successfully finished
session stays finished. Saving a moved-from or failed session raises
`std::logic_error`.

Save the host's game state, random stream, tick, object identity and pending
reply or wake-up time in the same transaction. If the host has already
applied the side effects of a call, restore the recorded result without
applying those effects again. A snapshot does not capture host state.
Keep mission-start save slots separate from full game saves. For lockstep,
hash the canonical bytes in stable object order along with host state and
agree on the snapshot version before starting. No change to a game's
existing file or network protocol is implied.

#### EVMS version 1

All integers are unsigned and big-endian. No padding or native objects are
written. Offsets are in bytes.

| Offset | Field |
| ---: | --- |
| 0 | ASCII `EVMS`, u16 version 1 |
| 6 | u16 pending slot (0 is valid, 65535 means finished) |
| 8 | u16 next DATA word index, u16 return value |
| 12 | u64 executed instructions, u64 original budget |
| 28 | u16 operand count, u16 frame count |
| 32 | 16 u16 registers in index order |
| 64 | u16 operands from bottom to top, then pairs of u16 base and return word index from outermost frame inward |
| variable | Canonical FORM/EMC2 program with ORDR and DATA chunks, standard FORM size excluding the first eight bytes |
| last 4 | CRC-32/ISO-HDLC of all preceding bytes |

Each frame costs two of the 1024 stack words. The reader rejects unknown
versions, excess bytes and malformed program, counter and frame data.
The CRC detects accidental damage. It cannot authenticate a save or prove
that a particular game state was reached by legitimate play. Do not accept
authoritative state from untrusted peers.

## Executable API examples

Configure with `-DLIBEASTWOOD_BUILD_EXAMPLES=ON` to build the consumers.

| Program | Operation |
| --- | --- |
| `eastwood-example-bmp` | Prints dimensions and pixel depth |
| `eastwood-example-capi` | Encodes a buffer in C and releases it |
| `eastwood-example-xmi` | Writes an OPL2 PCM16 WAV file |
| `eastwood-example-play` | Plays an XMIDI track through SDL3 when enabled |
| `eastwood-example-emc` | Runs an EMC entry and optionally simulates Delay |
| `eastwood-example-dune-map` | Prints the first and last tile of a generated map |

With testing enabled, run `ctest --test-dir build -R example- --output-on-failure`.
The reader tests generate their own input files using the Python standard library.
