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

The installed <eastwood/CApi.h> header compiles in C. The three
eastwood_c_encode_format* functions return status codes and allocate
eastwood_c_buffer results with malloc. Pass a fresh empty output buffer,
then release it with eastwood_c_buffer_free(). No C++ exceptions cross the
C boundary. eastwood_c_api_version() currently returns 1.

## Dune II seeded terrain (optional GPL add-on)

The Dune Legacy-derived seed algorithm cannot silently be relicensed to LGPL.
The independent eastwood-dunemap static library is an optional
GPL-2.0-or-later component and is not included in the default build.
Configure with -DLIBEASTWOOD_BUILD_GPL_DUNEMAP=ON, link the separate
eastwood-dunemap library, and include <eastwood/DuneMapSeed.h> to call
eastwood::generateDune2Map(seed). It has no SDL dependency and returns
all 4,096 tile words using independent PRNG state per call.
Review GPL obligations before distributing software linked against it.

## Offline XMIDI/OPL2 sound-effect rendering

Include <eastwood/XmidiOpl.h> and call
eastwood::renderXmidiOpl(xmiStream,trackIndex,sampleRate) for one
XMIDI music or SFX track, or eastwood::renderMidiOpl(midiBytes,sampleRate)
for standard format-0 MIDI. Both render synchronous mono, signed 16-bit
PCM using libeastwood's existing OPL2 emulator. The output is a vector
of individual samples, not a WAV file. Note-on, note-off, tempo,
running status, a maximum of nine OPL2 voices and all-notes-off are
supported. A bounded trailing release is included. The instrument
is intentionally generic: GM bank changes, percussion mapping and
Westwood-specific patch banks are not yet faithfully reproduced.
The call is synchronous and never takes ownership of the input stream.

## EMC interpreter (bounded scripting subset)

Use the GPL-3.0-or-later EMC bytecode VM by loading a validated byte span
into eastwood::EmcVm, then calling run(entryIndex,instructionBudget,onExecute).
It understands the original FORM/EMC2/ORDR/DATA header and instruction
word encoding used by the assembler and disassembler. The runtime implements
bounded stack, registers, immediate and word pushes, jumps, conditional jumps,
arithmetic, return values and host execute callbacks.
Unimplemented frame, stack-frame and engine-specific instructions report
an error rather than silently changing game logic. A callback is mandatory
for game-specific execute instructions. Entry points and branches must
target instruction boundaries. The instruction budget defaults to 100,000.
This is a conservative baseline interpreter, not a drop-in implementation
of all original Dune II unit/building/team scripting semantics.

## Executable API examples

Opt in with -DLIBEASTWOOD_BUILD_EXAMPLES=ON and build the examples targets:
eastwood-example-bmp prints dimensions/pixel depth of a BMP;
eastwood-example-capi demonstrates the ISO C encoder and buffer ownership;
eastwood-example-xmi converts an XMIDI track to mono PCM16 WAV using OPL2;
eastwood-example-emc safely runs an EMC program's supported scalar subset.
When the optional GPL Dune map component is also enabled,
eastwood-example-dune-map prints the first and last tile for a seed.
All examples fail explicitly on invalid inputs. They do not include
copyrighted game assets.
