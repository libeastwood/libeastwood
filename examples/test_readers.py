"""Run the example programs on synthetic inputs without a game installation."""
from pathlib import Path
from struct import pack
from subprocess import run
import sys
import tempfile
import wave


def invoke(*command, expected=0):
    result = run(command, capture_output=True, text=True, timeout=10)
    if result.returncode != expected:
        raise RuntimeError(f"{command} returned {result.returncode}\n{result.stderr}")
    return result.stdout


def chunk(tag, payload):
    return tag + pack(">I", len(payload)) + payload


def main(folder, bmp_reader, xmi_reader, emc_reader, player=None):
    bitmap = folder / "test.bmp"
    header = pack("<2sIII", b"BM", 58, 0, 54)
    dib = pack("<IiiHHIIIIII", 40, 1, 1, 1, 24, 0, 4, 0, 0, 0, 0)
    bitmap.write_bytes(header + dib + b"\0\x80\xff\0")
    if "1 x 1 / 24bpp" not in invoke(bmp_reader, bitmap):
        raise RuntimeError("Unexpected BMP dimensions")
    bitmap.write_bytes(b"BM")
    invoke(bmp_reader, bitmap, expected=1)

    script = folder / "test.emc"
    code = bytes.fromhex("44 2a 48 01")
    script.write_bytes(chunk(b"FORM", b"EMC2" + chunk(b"ORDR", bytes(12)) + chunk(b"DATA", code)))
    if "Return 42 after 2 instructions" not in invoke(emc_reader, script):
        raise RuntimeError("Unexpected EMC result")

    def write_delay(entries, slot):
        # Two delays, with explicit argument cleanup and a stacked result.
        call = bytes((0x4E, slot, 0x4C, 1))
        code = b"\x44\x1b" + call + b"\x44\x0e" + call + b"\x42\x00\x48\x01"
        script.write_bytes(chunk(b"FORM", b"EMC2" + chunk(b"ORDR", bytes(2 * entries))
                                 + chunk(b"DATA", code)))

    for entries, slot in ((6, 0), (19, 0), (27, 16)):
        write_delay(entries, slot)
        invoke(emc_reader, script, expected=1)
        result = invoke(emc_reader, script, "--simulate-delay")
        if result.splitlines() != ["Simulated 7 ticks", "Return 2 after 8 instructions"]:
            raise RuntimeError("Unexpected EMC delay or return value")
    write_delay(27, 0)  # Unit slot zero is GetDetail.
    invoke(emc_reader, script, "--simulate-delay", expected=1)

    source = folder / "sound.xmi"
    dest = folder / "sound.wav"
    events = bytes.fromhex("c0 00 90 3c 64 04 04 ff 2f 00")
    source.write_bytes(chunk(b"FORM", b"XMID" + chunk(b"EVNT", events)))
    invoke(xmi_reader, source, source, expected=1)
    invoke(xmi_reader, source, dest)
    with wave.open(str(dest), "rb") as audio:
        if (audio.getnchannels(), audio.getsampwidth(), audio.getframerate()) != (1, 2, 44100):
            raise RuntimeError("Unexpected WAV format")
        if not any(audio.readframes(audio.getnframes())):
            raise RuntimeError("Silent WAV output")
        frames = audio.getnframes()
    if player:
        bank = folder / "programs.ibk"
        patch = bytes.fromhex("01 02 3f 00 f2 f2 77 77 00 00 01") + bytes(5)
        bank.write_bytes(b"IBK\x1a" + patch * 128 + bytes(9 * 128))
        for args in ((), (bank,)):
            if invoke(player, source, *args).strip() != f"Played {frames} frames":
                raise RuntimeError("Playback and WAV frame counts differ")
        drums = folder / "drums.ibk"
        kick = patch[:11] + bytes((6, 0, 48, 0, 0))
        drums.write_bytes(b"IBK\x1a" + kick * 128 + bytes(9 * 128))
        hit = bytes.fromhex("c0 00 99 3c 64 04 04 ff 2f 00")
        source.write_bytes(chunk(b"FORM", b"XMID" + chunk(b"EVNT", hit)))
        result = invoke(player, source, bank, "--drum-ibk", drums, "--opl-rhythm")
        if result.strip() != f"Played {frames} frames":
            raise RuntimeError("Unexpected percussion frame count")
        invoke(player, source, "--drum-ibk", expected=2)
        bank.write_bytes(bank.read_bytes() + b"x")
        invoke(player, source, bank, expected=1)
        bank.write_bytes(b"IBK")
        invoke(player, source, bank, expected=1)
    before = dest.read_bytes()
    source.write_bytes(b"FORM")
    if player:
        invoke(player, source, expected=1)
    invoke(xmi_reader, source, dest, expected=1)
    if dest.read_bytes() != before:
        raise RuntimeError("Bad input changed the destination")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        main(Path(temp), *sys.argv[1:])
