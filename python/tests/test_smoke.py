"""Smoke tests that do not require a Dune II installation."""
from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile
import unittest

from pyeastwood import CpsFile, PakFile, PalFile, StringFile

CLI = Path(__file__).resolve().parents[1] / "eastwood.py"
FIXTURES = Path(__file__).resolve().parents[2] / "test"
PAYLOAD = b"\x00\x01\r\n\xffEastwood\x00"


class SmokeTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)

    def run_cli(self, *args, check=True):
        launcher = [sys.executable, "-B", str(CLI)] if CLI.suffix == ".py" else [str(CLI)]
        return subprocess.run(
            [*launcher, *map(str, args)], cwd=self.directory,
            capture_output=True, text=True, check=check,
            env={**os.environ, "PYTHONDONTWRITEBYTECODE": "1"},
        )

    def test_palette_and_cps(self):
        palette = PalFile(bytes(768)).getPalette()
        self.assertEqual(len(palette), 256)
        self.assertEqual(palette[0], (0, 0, 0))
        self.assertEqual(palette.savePAL(), bytes(768))
        src = FIXTURES / "palette.cps"
        surface = CpsFile(src.read_bytes()).getSurface()
        self.assertEqual((surface.width, surface.height), (320, 200))
        self.assertEqual(len(surface.getPixels()), 64000)
        bmp = surface.saveBMP()
        self.assertEqual(bmp[:2], b"BM")
        self.assertEqual(struct.unpack_from("<ii", bmp, 18), (320, 200))
        output = self.directory / "out.bmp"
        self.run_cli("--cps", src, "-o", output)
        self.assertEqual(output.read_bytes(), bmp)

    def test_pak_binding(self):
        name = "DATA.BIN"
        path = self.directory / "data.pak"
        pak = PakFile(str(path), create=True)
        self.assertTrue(pak.closed)
        with self.assertRaises(ValueError):
            pak.read()
        pak.open(name, "w")
        with self.assertRaises(TypeError):
            pak.write("not bytes")
        pak.write(memoryview(PAYLOAD))
        pak.close()
        del pak

        pak = PakFile(str(path))
        self.assertEqual(pak.listfiles(), (name,))
        pak.open(name)
        self.assertEqual(pak.read(0), b"")
        self.assertEqual(pak.read(2), PAYLOAD[:2])
        self.assertEqual(pak.read(), PAYLOAD[2:])
        self.assertEqual(pak.read(), b"")

    def test_pak_cli(self):
        name = "DATA.BIN"
        source = self.directory / name
        source.write_bytes(PAYLOAD)
        path = self.directory / "data.pak"
        self.assertIn("--pak", self.run_cli("--help").stdout)
        self.assertIn("--extract-all", self.run_cli("--pak", "--help").stdout)
        self.run_cli("--pak", path, "--add", source)
        original = path.read_bytes()
        self.assertEqual(self.run_cli("--pak", "--pak", path, "--list").stdout.strip(), name)
        target = self.directory / "out.bin"
        self.run_cli("--pak", path, "--extract", name, "--output", target)
        self.assertEqual(target.read_bytes(), PAYLOAD)
        extracted = self.directory / "extracted"
        self.run_cli("--pak", path, "--extract-all", extracted)
        self.assertEqual((extracted / name).read_bytes(), PAYLOAD)
        self.assertNotEqual(self.run_cli("--pak", path, "--extract-all", extracted, check=False).returncode, 0)
        self.assertEqual(path.read_bytes(), original)

    def test_decoded_string_is_text(self):
        # One compressed string containing the game's escape for ü.
        strings = StringFile(b"\x04\x00\x06\x00\x1b\x02")
        self.assertEqual(strings.getString(0), "ü")


if __name__ == "__main__":
    if len(sys.argv) > 1 and not sys.argv[1].startswith("-"):
        CLI = Path(sys.argv.pop(1)).resolve()
    unittest.main()
