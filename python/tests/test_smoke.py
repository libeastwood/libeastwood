"""Smoke tests that do not require a Dune II installation."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import hashlib
import io
import os
import stat
import struct
import subprocess
import sys
import tempfile
import unittest
import wave

# The installed Windows extension and DLL live in different directories.
# Keep the search handles alive until the test process exits.
install_path = os.environ.get("EASTWOOD_TEST_INSTALL_PREFIX")
INSTALL_PREFIX = Path(install_path).resolve() if install_path else None
if INSTALL_PREFIX and os.name == "nt":
    _dll_handles = [os.add_dll_directory(str(path)) for path in
                    dict.fromkeys((INSTALL_PREFIX / "bin", Path(sys.executable).resolve().parent))]

import pyeastwood
from pyeastwood import AudFile, FMT_U8, FntFile, IniFile, InstallShieldFile, IsoFile, PcxFile, TmpFile, VqpFile, XmiFile, __version__
from pyeastwood import CpsFile, EmcFile, FMT_S16LE, FMT_S8, FMT_U16BE, FMT_U16LE, Hq4X, I_LINEAR, IcnFile, MapFile, MISSION_DESCRIPTION, Mmpx2X, Scale2X, PakFile, PalFile, ShpFile, StringFile, SuperXbr2X, Surface, VocFile, WsaFile

if INSTALL_PREFIX:
    expected_module_dir = (INSTALL_PREFIX / "lib" / "eastwood-ci-python").resolve()
    if Path(pyeastwood.__file__).resolve().parent != expected_module_dir:
        raise RuntimeError("Python smoke tests did not load the installed pyeastwood extension")

CLI = Path(__file__).resolve().parents[1] / "eastwood.py"
FIXTURES = Path(__file__).resolve().parents[2] / "test"
PAYLOAD = b"\x00\x01\r\n\xffEastwood\x00"


class SmokeTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)

    def run_cli(self, *args, check=True, text=True):
        # The extensionless installed launcher is a Python script; unlike
        # POSIX, Windows cannot execute it directly via its shebang.
        if CLI.suffix == ".py" or (os.name == "nt" and INSTALL_PREFIX):
            launcher = [sys.executable, "-B", str(CLI)]
        else:
            launcher = [str(CLI)]
        child_env = {**os.environ, "PYTHONDONTWRITEBYTECODE": "1"}
        if INSTALL_PREFIX:
            child_env.pop("PYTHONPATH", None)
        return subprocess.run(
            [*launcher, *map(str, args)], cwd=self.directory,
            capture_output=True, text=text, check=check,
            env=child_env,
        )

    def test_cli_version_matches_binding(self):
        result = self.run_cli("--version")
        self.assertEqual(result.stdout.strip().split()[-1], __version__)

    def test_input_buffers_release_after_success_and_failure(self):
        data = bytearray(768)
        palette = PalFile(data).getPalette()
        data.clear()
        self.assertEqual(len(palette), 256)

        data = bytearray(b"sample")
        with self.assertRaises(TypeError):
            EmcFile(data, "not-one-character")
        data.clear()   # The argument parser acquired the first argument before the second failed.

        data = bytearray(b"short")
        with self.assertRaises(ValueError):
            PalFile(data)
        data.clear()   # The decoder raises after taking its snapshot.

        archive = PakFile(str(self.directory / "input-buffer.pak"), create=True)
        data = bytearray(b"payload")
        with self.assertRaises(ValueError):
            archive.write(data)
        archive.open("DATA", "w")
        archive.write(data)
        data.clear()
        archive.close()
        archive.open("DATA")
        self.assertEqual(archive.read(), b"payload")
        archive.close()

    def test_ini_edits_keep_comments_and_roundtrip(self):
        source = bytearray(b"; audio config\r\nmode = stereo\n\r\n[Sound]\n"
                           b"  volume = 40  ; percent\r\n"
                           b"  title = A  # keep this\n"
                           b"  original = \"Caf\xe9\"\n"
                           b"  enabled = On")
        ini = IniFile(memoryview(source))
        source.clear()
        self.assertEqual(ini.get("", "mode"), "stereo")
        self.assertEqual(ini.get("Sound", "missing", "fallback"), "fallback")
        self.assertEqual(ini.keys("Sound"), ["volume", "title", "original", "enabled"])
        self.assertEqual(ini.keys("absent"), [])
        self.assertEqual(ini.get("Sound", "original"), "Caf\udce9")
        ini.set("Sound", "volume", "75")
        ini.set("Sound", "title", "A ; theme")
        self.assertEqual(ini.get("Sound", "title"), "A ; theme")
        ini.set("Sound", "title", "")
        self.assertEqual(ini.get("Sound", "title"), "")
        ini.set("Sound", "title", "  A # theme  ")
        ini.set("Sound", "copy", ini.get("Sound", "original"))
        ini.set("", "width", "1280")
        ini.set("Audio", "enabled", "true")
        before = ini.saveINI()
        self.assertEqual(before, b"; audio config\r\nmode = stereo\r\nwidth = 1280\r\n"
                                 b"\r\n[Sound]\r\n"
                                 b"  volume = 75  ; percent\r\n"
                                 b"  title = \"  A # theme  \"  # keep this\r\n"
                                 b"  original = \"Caf\xe9\"\r\n"
                                 b"  enabled = On\r\ncopy = Caf\xe9\r\n"
                                 b"[Audio]\r\nenabled = true\r\n")
        reparsed = IniFile(before)
        self.assertEqual(reparsed.get("Sound", "title"), "  A # theme  ")
        self.assertEqual(reparsed.get("Sound", "copy"), "Caf\udce9")
        for section, key, value in (("Audio", "", "ok"), ("bad]", "ok", "ok"),
                                    ("Audio", "ok", "a\nb"), ("Audio", "ok", 'a"b')):
            with self.assertRaises(ValueError):
                ini.set(section, key, value)
        self.assertEqual(ini.saveINI(), before)

    def test_ini_empty_file_accepts_first_global_key(self):
        ini = IniFile(b"")
        self.assertEqual(ini.saveINI(), b"")
        ini.set("", "lives", "3")
        self.assertEqual(ini.saveINI(), b"lives = 3\r\n")

    def test_pal_roundtrip_vga_and_full_rgb(self):
        rgb = bytes((i * channel) % 256 for i in range(256) for channel in (17, 31, 79))
        vga = bytes(value >> 2 for value in rgb)
        full = PalFile(rgb, full_rgb=True).getPalette()
        self.assertEqual(len(full), 256)
        self.assertEqual(bytes(channel for i in range(len(full)) for channel in full[i]), rgb)
        self.assertEqual(full.savePAL(full_rgb=True), rgb)
        self.assertEqual(full.savePAL(), vga)

        reader = PalFile(vga)
        scaled = reader.getPalette()
        self.assertEqual(scaled.savePAL(), vga)
        self.assertEqual(scaled.savePAL(full_rgb=True), bytes(value << 2 for value in vga))
        # Keep the default reader's historical wrapping for bytes above 63.
        wrapped = PalFile(rgb).getPalette()
        self.assertEqual(wrapped.savePAL(full_rgb=True), bytes((value << 2) & 255 for value in rgb))
        with self.assertRaises(ValueError):
            reader.__init__(rgb[:-1], full_rgb=True)
        self.assertEqual(reader.getPalette().savePAL(), vga)
        reader.__init__(rgb, full_rgb=True)
        self.assertEqual(reader.getPalette().savePAL(full_rgb=True), rgb)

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

    def test_mmpx_binding_and_cli(self):
        source = FIXTURES / "palette.cps"
        image = CpsFile(source.read_bytes()).getSurface()
        scaled = image.getScaled(Mmpx2X)
        self.assertEqual((scaled.width, scaled.height), (640, 400))
        self.assertNotEqual(scaled.getPixels(), image.getScaled(Scale2X).getPixels())
        output = self.directory / "mmpx.bmp"
        self.run_cli("--cps", source, "--scale", "mmpx", "-o", output)
        self.assertEqual(output.read_bytes(), scaled.saveBMP())

    def test_super_xbr_binding_and_cli(self):
        source = FIXTURES / "palette.cps"
        surface = CpsFile(source.read_bytes()).getSurface().getScaled(SuperXbr2X)
        self.assertEqual((surface.width, surface.height), (640, 400))
        self.assertEqual(surface.bpp, 24)
        self.assertEqual(len(surface.getPixels()), 640 * 400 * 3)
        bmp = surface.saveBMP()
        self.assertEqual(struct.unpack_from("<I", bmp, 10)[0], 54)
        self.assertEqual(struct.unpack_from("<H", bmp, 28)[0], 24)
        output = self.directory / "super-xbr.bmp"
        self.run_cli("--cps", source, "--scale", "super-xbr", "-o", output)
        self.assertEqual(output.read_bytes(), bmp)

    def test_hq4x_binding_and_cli(self):
        source = FIXTURES / "palette.cps"
        surface = CpsFile(source.read_bytes()).getSurface().getScaled(Hq4X)
        self.assertEqual((surface.width, surface.height, surface.bpp), (1280, 800, 24))
        bmp = surface.saveBMP()
        self.assertEqual(struct.unpack_from("<I", bmp, 10)[0], 54)
        self.assertEqual(struct.unpack_from("<H", bmp, 28)[0], 24)
        output = self.directory / "hq4x.bmp"
        self.run_cli("--cps", source, "--scale", "hq4x", "-o", output)
        self.assertEqual(output.read_bytes(), bmp)

    def test_concurrent_surface_scaling(self):
        data = (FIXTURES / "palette.cps").read_bytes()
        source = CpsFile(data).getSurface()
        methods = (Mmpx2X, SuperXbr2X, Scale2X, Hq4X)
        expected = [source.getScaled(method).getPixels() for method in methods]

        def scale(method):
            # The unsupported method exercises restoration before translation.
            with self.assertRaisesRegex(ValueError, "Unsupported scaler"):
                source.getScaled(0)
            return source.getScaled(method).getPixels()

        with ThreadPoolExecutor(max_workers=4) as executor:
            self.assertEqual(list(executor.map(scale, methods * 2)), expected * 2)

    def test_bmp_bytes_match_source_pixels(self):
        image = CpsFile((FIXTURES / "palette.cps").read_bytes()).getSurface()
        for surface, pixel_offset in ((image, 1078), (image.getScaled(SuperXbr2X), 54)):
            with self.subTest(bpp=surface.bpp):
                bmp = surface.saveBMP()
                self.assertIs(type(bmp), bytes)
                self.assertEqual(struct.unpack_from("<I", bmp, 2)[0], len(bmp))
                self.assertEqual(struct.unpack_from("<I", bmp, 10)[0], pixel_offset)
                pitch = surface.width * (surface.bpp // 8)
                stride = (pitch + 3) & ~3
                self.assertEqual(len(bmp), pixel_offset + stride * surface.height)
                pixels = surface.getPixels()
                for row in (0, surface.height // 2, surface.height - 1):
                    scanline = pixels[row * pitch:(row + 1) * pitch]
                    if surface.bpp == 24:
                        bgr = bytearray(pitch)
                        bgr[::3], bgr[1::3], bgr[2::3] = scanline[2::3], scanline[1::3], scanline[::3]
                        scanline = bytes(bgr)
                    start = pixel_offset + (surface.height - 1 - row) * stride
                    self.assertEqual(bmp[start:start + stride], scanline + bytes(stride - pitch))

    def test_surface_from_bmp(self):
        for bpp in (8, 24):
            source = CpsFile((FIXTURES / "palette.cps").read_bytes()).getSurface()
            if bpp == 24:
                source = source.getScaled(SuperXbr2X)
            bmp = source.saveBMP()
            decoded = Surface.fromBMP(memoryview(bmp))
            self.assertEqual((decoded.width, decoded.height, decoded.bpp),
                             (source.width, source.height, source.bpp))
            self.assertEqual(decoded.getPixels(), source.getPixels())
            self.assertEqual(decoded.saveBMP(), bmp)
            with self.assertRaises(ValueError):
                Surface.fromBMP(bmp[:-1])
            with self.assertRaises(ValueError):
                Surface.fromBMP(b"not a bitmap")

    def test_surface_memoryview_lifetime_and_layout(self):
        data = (FIXTURES / "palette.cps").read_bytes()
        for scaler in (None, SuperXbr2X):
            surface = CpsFile(data).getSurface()
            if scaler is not None:
                surface = surface.getScaled(scaler)
            expected = surface.getPixels()
            view = memoryview(surface)
            self.assertIs(view.obj, surface)
            self.assertTrue(view.readonly)
            self.assertEqual(view.format, "B")
            self.assertEqual(view.shape, (len(expected),))
            self.assertEqual(view.nbytes, surface.width * surface.height * (surface.bpp // 8))
            with self.assertRaises(TypeError):
                view[0] = 0
            del surface
            self.assertEqual(view.tobytes(), expected)
            view.release()

    @staticmethod
    def make_fnt(count, width, offset, rows, bitmap, font_height):
        offsets = 20
        widths = offsets + 2 * count
        metrics = widths + count
        start = metrics + 2 * count
        data = bytearray(start + len(bitmap))
        struct.pack_into("<8H", data, 0, len(data), 0x0500, 0x000e, offsets,
                         widths, start, metrics, 0x1012)
        data[17:20] = bytes((count - 1, font_height, width))
        struct.pack_into("<H", data, offsets + 2 * (count - 1), start)
        data[widths + count - 1] = width
        data[metrics + 2 * (count - 1):metrics + 2 * count] = bytes((offset, rows))
        data[start:] = bitmap
        return data

    def test_fnt_measures_and_draws_last_glyph(self):
        bitmap = bytes.fromhex("21 03 54 76")
        for count, text in ((1, b"A\x00\xff"), (256, b"\xff")):
            with self.subTest(count=count):
                source = self.make_fnt(count, 3, 1, 2, bitmap, 5)
                font = FntFile(memoryview(source))
                source.clear()
                self.assertEqual(font.measure(text), (5, 5))
                self.assertEqual(font.measure(bytes((count - 1,)) * 20000), (100000, 5))
                self.assertEqual(font.measure(b""), (0, 5))
                base = Surface.fromPixels(8, 5, 8, bytes([42]) * 40)
                pixels = font.render(text, base, x=1, y=1, palette_offset=8).getPixels()
                self.assertEqual(pixels[:16], bytes([42]) * 16)
                self.assertEqual(pixels[16:24], bytes([42, 9, 10, 11, 42, 42, 42, 42]))
                self.assertEqual(pixels[24:32], bytes([42, 12, 13, 14, 15, 42, 42, 42]))
                self.assertEqual(base.getPixels(), bytes([42]) * 40)
                clipped = Surface.fromPixels(3, 3, 8, bytes(9))
                self.assertEqual(font.render(text, clipped, 2, 1, 8).getPixels(), bytes(8) + b"\x09")
                with self.assertRaises(ValueError):
                    font.__init__(b"")
                self.assertEqual(font.measure(text), (5, 5))

    def test_fnt_glyph_longer_than_255_packed_bytes(self):
        packed = bytearray(16 * 17)
        packed[0], packed[256], packed[-1] = 0x21, 0x43, 0x65
        font = FntFile(self.make_fnt(1, 32, 0, 17, packed, 17))
        base = Surface.fromPixels(32, 17, 8, bytes(32 * 17))
        rendered = font.render(b"\x00", base).getPixels()
        self.assertEqual(rendered[:32], b"\x01\x02" + bytes(30))
        self.assertEqual(rendered[-32:], b"\x03\x04" + bytes(28) + b"\x05\x06")

    def test_pcx_roundtrip_preserves_odd_width_pixels_and_rgb_palette(self):
        width, height, stride = 65, 2, 66
        header = bytearray(128)
        header[:4] = b"\x0a\x05\x01\x08"
        struct.pack_into("<HH", header, 8, width - 1, height - 1)
        header[65] = 1
        struct.pack_into("<H", header, 66, stride)
        rgb = bytearray(768)
        rgb[193 * 3:194 * 3] = bytes((11, 129, 254))
        pixels = bytes([193]) * width + bytes(range(width))
        payload = bytes.fromhex("ff c1 c2 c1 00") + bytes(range(width)) + b"\0"
        source = bytearray(header + payload + bytes([12]) + rgb)
        image = PcxFile(memoryview(source))
        source.clear()
        decoded = image.getSurface()
        self.assertEqual((decoded.width, decoded.height, decoded.bpp), (width, height, 8))
        self.assertEqual(decoded.getPixels(), pixels)

        encoded = decoded.savePCX()
        self.assertEqual(struct.unpack_from("<H", encoded, 66)[0], stride)
        self.assertEqual(encoded[128:133], bytes.fromhex("ff c1 c2 c1 00"))
        self.assertEqual(encoded[-769:], bytes([12]) + rgb)
        result = PcxFile(encoded).getSurface()
        self.assertEqual(result.getPixels(), pixels)
        self.assertEqual(result.saveBMP(), decoded.saveBMP())

        with self.assertRaises(ValueError):
            image.__init__(encoded[:128])
        self.assertEqual(image.getSurface().getPixels(), pixels)
        del image
        self.assertEqual(decoded.getPixels(), pixels)
        with self.assertRaises(ValueError):
            Surface.fromPixels(1, 1, 24, bytes(3)).savePCX()

    def test_pcx_writer_run_limits_padding_and_row_boundaries(self):
        palette = PalFile(bytes(768), full_rgb=True).getPalette()
        for width, pixels, expected in (
            (1, bytes(2), "c2 00 c2 00"),
            (63, bytes(63), "ff 00 00"),
            (65, bytes([7]) * 3 + bytes(62), "c3 07 ff 00"),
            (64, bytes([193]) * 64, "ff c1 c1 c1"),
            (2, bytes([192, 191, 191, 192]), "c1 c0 bf bf c1 c0"),
        ):
            with self.subTest(width=width, expected=expected):
                surface = Surface.fromPixels(width, len(pixels) // width, 8, pixels, palette)
                encoded = surface.savePCX()
                self.assertEqual(encoded[128:-769], bytes.fromhex(expected))
                self.assertEqual(PcxFile(encoded).getSurface().getPixels(), pixels)

    def test_pcx_cli_conversion_scaling_and_pak_source(self):
        rgb = bytes(range(256)) * 3
        palette = PalFile(rgb, full_rgb=True).getPalette()
        surface = Surface.fromPixels(3, 2, 8, b"\x00\xc1\x01\x02\x00\xff", palette)
        source = self.directory / "picture.pcx"
        output = self.directory / "picture.bmp"
        encoded = surface.savePCX()
        source.write_bytes(encoded)
        self.run_cli("--pcx", source, "-o", output)
        self.assertEqual(output.read_bytes(), surface.saveBMP())
        self.run_cli("--pcx", source, "--scale", "2x", "-o", output)
        self.assertEqual(output.read_bytes(), surface.getScaled(Scale2X).saveBMP())
        reject = self.run_cli("--pcx", source, "-o", source, check=False)
        self.assertEqual(reject.returncode, 2)
        self.assertIn("cannot overwrite", reject.stderr)
        self.assertEqual(source.read_bytes(), encoded)
        self.assertEqual(self.run_cli("--pcx", source, check=False).returncode, 2)

        archive = self.directory / "graphics.pak"
        self.run_cli("--pak", archive, "--add", source)
        member = f"{archive}:{source.name}"
        self.run_cli("--pcx", member, "-o", output)
        self.assertEqual(output.read_bytes(), surface.saveBMP())
        before = archive.read_bytes()
        self.assertEqual(self.run_cli("--pcx", member, "-o", archive, check=False).returncode, 2)
        self.assertEqual(archive.read_bytes(), before)

    def test_surface_from_packed_pixels(self):
        palette = PalFile((FIXTURES / "temperat.pal").read_bytes()).getPalette()
        original = bytes(i % 4 for i in range(320 * 200))
        buffer = bytearray(original)
        generated = Surface.fromPixels(320, 200, 8, buffer, palette=palette)
        buffer.clear()
        self.assertEqual((generated.width, generated.height, generated.bpp), (320, 200, 8))
        self.assertEqual(generated.getPixels(), original)
        self.assertTrue(memoryview(generated).readonly)
        self.assertEqual(CpsFile(generated.saveCPS()).getSurface().getPixels(), original)

        rgb = Surface.fromPixels(width=2, height=1, bpp=24, data=b"\x01\x02\x03\x04\x05\x06")
        self.assertEqual(rgb.saveBMP()[54:], b"\x03\x02\x01\x06\x05\x04\0\0")
        with self.assertRaisesRegex(ValueError, "Pixel data length"):
            Surface.fromPixels(2, 1, 24, b"\x01")
        with self.assertRaisesRegex(TypeError, "palette must be a Palette"):
            Surface.fromPixels(1, 1, 8, b"\x01", palette=object())

    def test_cps_lcw_repeated_sequences(self):
        palette = PalFile(bytes(768)).getPalette()
        for motif in (bytes(range(4)), bytes(range(37)), bytes(range(251))):
            with self.subTest(period=len(motif)):
                pixels = (motif * (64000 // len(motif) + 1))[:64000]
                source = Surface.fromPixels(320, 200, 8, pixels, palette)
                encoded = source.saveCPS()
                self.assertLess(len(encoded), 1200)
                self.assertEqual(CpsFile(encoded).getSurface().getPixels(), pixels)

    def test_cps_surface_export_roundtrip(self):
        original = CpsFile((FIXTURES / "palette.cps").read_bytes()).getSurface()
        encoded = original.saveCPS()
        self.assertIsInstance(encoded, bytes)
        self.assertEqual(struct.unpack_from("<H", encoded, 8)[0], 768)
        embedded = CpsFile(encoded).getSurface()
        self.assertEqual(embedded.getPixels(), original.getPixels())
        self.assertEqual(embedded.saveBMP(), original.saveBMP())

        palette = PalFile((FIXTURES / "temperat.pal").read_bytes()).getPalette()
        encoded = original.saveCPS(embed_palette=False)
        self.assertEqual(struct.unpack_from("<H", encoded, 8)[0], 0)
        external = CpsFile(encoded, palette).getSurface()
        self.assertEqual(external.getPixels(), original.getPixels())

        with self.assertRaisesRegex(ValueError, "320x200 indexed surface"):
            original.getScaled(Scale2X).saveCPS()

    def test_cps_interrupted_copy(self):
        shortened = (FIXTURES / "palette.cps").read_bytes()[:-1]
        with self.assertRaisesRegex(ValueError, "Invalid file size"):
            CpsFile(shortened)
        source = self.directory / "interrupted.cps"
        source.write_bytes(shortened)
        output = self.directory / "output.bmp"
        result = self.run_cli("--cps", source, "-o", output, check=False)
        self.assertEqual(result.returncode, 2)
        self.assertIn("Invalid file size", result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        self.assertFalse(output.exists())

        output.write_bytes(b"previous export")
        result = self.run_cli("--cps", source, "-o", output, check=False)
        self.assertEqual(result.returncode, 2)
        self.assertEqual(output.read_bytes(), b"previous export")

    def test_compressed_cps_preserves_pixels_and_bmp(self):
        # Golden digests from the previous release build.
        cases = (
            ("palette.cps",
             "4f7868a0d01726307a55eb4a35be43050c709c9d8224fe9701e7f9e58e11993e",
             "9765848c9d785a571ab9d441b328c1acd792cb774cac1af044a3b8d0031e4eaa"),
            ("sovpaper.cps",
             "3326e926dd4307207ed654475b377bcb977b6d158df2976d5c581f85d7f9e9ef",
             "4ee95c49d71dbc3822e923f3cfd4baf4602d38a673c105ac37de284b57f5149c"),
        )
        for filename, pixel_hash, bmp_hash in cases:
            with self.subTest(filename=filename):
                source = FIXTURES / filename
                surface = CpsFile(source.read_bytes()).getSurface()
                self.assertEqual((surface.width, surface.height), (320, 200))
                self.assertEqual(hashlib.sha256(surface.getPixels()).hexdigest(), pixel_hash)
                output = self.directory / f"{filename}.bmp"
                self.run_cli("--cps", source, "-o", output)
                self.assertEqual(hashlib.sha256(output.read_bytes()).hexdigest(), bmp_hash)

    def test_cps_reinitialization(self):
        def make_cps(pixel, palette):
            pixels = bytes([pixel]) * (320 * 200)
            # Uncompressed CPS: size excludes its own 16-bit field.
            header = struct.pack("<5H", 8 + len(palette) + len(pixels),
                                 0, len(pixels), 0, len(palette))
            return bytearray(header + palette + pixels)

        original = make_cps(1, bytes(768))
        cps_file = CpsFile(original)
        original.clear()
        old_surface = cps_file.getSurface()
        self.assertEqual(old_surface.getPixels(), bytes([1]) * 64000)

        replacement = make_cps(2, bytes(768))
        cps_file.__init__(replacement)
        replacement.clear()
        # A palette-less CPS is valid with a supplied palette, but not alone.
        needs_palette = make_cps(3, b"")
        with self.assertRaisesRegex(Exception, "No palette provided"):
            cps_file.__init__(needs_palette)
        needs_palette.extend(b"\0")
        del needs_palette[-1]
        self.assertEqual(cps_file.getSurface().getPixels(), bytes([2]) * 64000)
        self.assertEqual(old_surface.getPixels(), bytes([1]) * 64000)

        palette = PalFile(bytes(768)).getPalette()
        cps_file.__init__(needs_palette, palette)
        del palette
        needs_palette.clear()
        self.assertEqual(cps_file.getSurface().getPixels(), bytes([3]) * 64000)

    def test_cps_deferred_bytes_stream(self):
        original = (FIXTURES / "palette.cps").read_bytes()
        expected = CpsFile(original).getSurface().getPixels()
        image = CpsFile(original)
        del original

        with self.assertRaisesRegex(ValueError, "Invalid file size"):
            image.__init__(b"", PalFile(bytes(768)).getPalette())
        self.assertEqual(image.getSurface().getPixels(), expected)

        mutable = bytearray((FIXTURES / "palette.cps").read_bytes())
        view = memoryview(mutable).toreadonly()
        image.__init__(view)
        view.release()
        mutable.clear()
        self.assertEqual(image.getSurface().getPixels(), expected)

    def test_palette_interrupted_copy(self):
        complete = (FIXTURES / "temperat.pal").read_bytes()
        self.assertEqual(len(complete), 768)
        palette = PalFile(complete)
        previous = palette.getPalette().savePAL()
        shortened = bytearray(complete[:-1])

        with self.assertRaisesRegex(ValueError, "Incomplete palette"):
            palette.__init__(shortened)
        self.assertEqual(palette.getPalette().savePAL(), previous)
        source = self.directory / "interrupted.pal"
        source.write_bytes(shortened)
        shortened.clear()

        output = self.directory / "sprite.bmp"
        result = self.run_cli("--shp", FIXTURES / "mouse.shp", "-p", source,
                              "-i", 0, "-o", output, check=False)
        self.assertEqual(result.returncode, 2)
        self.assertIn("Incomplete palette", result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        self.assertFalse(output.exists())

    def test_palette_reinitialization(self):
        original = bytes(768)
        replacement = bytearray(b"\x01\x02\x03" * 256)
        expected = bytes(replacement)
        original_references = sys.getrefcount(original)
        pal_file = PalFile(original)
        self.assertEqual(sys.getrefcount(original), original_references)
        old_palette = pal_file.getPalette()

        with memoryview(replacement).toreadonly() as view:
            pal_file.__init__(view)
        replacement.clear()  # The binding must release the exported buffer.
        self.assertEqual(pal_file.getPalette().savePAL(), expected)
        self.assertEqual(old_palette.savePAL(), original)

        with self.assertRaises(TypeError):
            pal_file.__init__("not a bytes-like object")
        self.assertEqual(pal_file.getPalette().savePAL(), expected)

    def test_map_lazy_sequence_preserves_indexing_and_snapshots(self):
        raw = struct.pack("<6H", 3, 5, 5, 10, 20, 30)
        table = MapFile(raw)
        self.assertEqual(len(table), 3)
        self.assertEqual(table[:], ((10, 20), (), (30,)))
        first = table[0]
        self.assertIs(first, table[0])
        self.assertEqual(table[-1], (30,))
        self.assertEqual(table[::-1], ((30,), (), (10, 20)))
        with self.assertRaises(IndexError):
            table[3]
        with self.assertRaises(TypeError):
            table["1"]

        replacement = struct.pack("<2H", 1, 42)

        class ReplacingIndex:
            def __index__(self):
                table.__init__(replacement)
                return 0

        self.assertIs(table[ReplacingIndex()], first)
        self.assertEqual(len(table), 1)
        self.assertEqual(table[0], (42,))
        self.assertEqual(first, (10, 20))

    def test_map_bytes_and_mutable_exporters(self):
        encoded = struct.pack("<7H", 3, 5, 5, 0, 0x1234, 0xff, 0xabcd)
        expected = ((0, 0x1234), (), (0xff, 0xabcd))
        from_bytes = MapFile(encoded)
        mutable = bytearray(encoded)
        from_mutable = MapFile(mutable)
        mutable.clear()
        self.assertEqual(from_bytes[:], expected)
        self.assertEqual(from_mutable[:], expected)

    @staticmethod
    def make_icn():
        def chunk(tag, payload):
            return tag + struct.pack(">I", len(payload)) + payload

        # Two 8-by-8 indexed tiles, both using the first reference palette.
        content = b"ICON" + b"".join((
            chunk(b"SINF", bytes((1, 1, 3, 4))),
            chunk(b"SSET", struct.pack("<HHI", 0, 64, 0) + bytes(64)),
            chunk(b"RPAL", bytes(range(16))),
            chunk(b"RTBL", bytes(2)),
        ))
        return chunk(b"FORM", content)

    def test_icn_count_and_rendering(self):
        icn = self.directory / "tiles.icn"
        icn.write_bytes(self.make_icn())
        self.assertEqual(self.run_cli("--icn", icn, "-n").stdout.strip(), "2")
        archive = self.directory / "tiles.pak"
        self.run_cli("--pak", archive, "--add", icn)
        self.assertEqual(self.run_cli("--icn", f"{archive}:{icn.name}", "-n").stdout.strip(), "2")

        missing_palette = self.run_cli("--icn", icn, "-i", "0", check=False)
        self.assertEqual(missing_palette.returncode, 2)
        self.assertIn("A palette is required", missing_palette.stderr)
        missing_map = self.run_cli("--icn", icn, "--tiles", "0", check=False)
        self.assertEqual(missing_map.returncode, 2)
        self.assertIn("Tile map (--map) is required", missing_map.stderr)

        palette = self.directory / "tiles.pal"
        palette.write_bytes(bytes(768))
        output = self.directory / "tile.bmp"
        self.run_cli("--icn", icn, "-p", palette, "-i", "0", "-o", output)
        bmp = output.read_bytes()
        self.assertEqual(bmp[:2], b"BM")
        self.assertEqual(struct.unpack_from("<ii", bmp, 18), (8, 8))

        tilemap = self.directory / "tiles.map"
        tilemap.write_bytes(struct.pack("<HHH", 1, 0, 1))
        self.run_cli("--icn", icn, "-p", palette, "-m", tilemap, "--tiles", "0", "-o", output)
        self.assertEqual(struct.unpack_from("<ii", output.read_bytes(), 18), (16, 8))

    def test_icn_tile_rows_across_input_blocks(self):
        def chunk(tag, payload):
            return tag + struct.pack(">I", len(payload)) + payload

        count = 150  # More than one 4096-byte block of tiles.
        packed = bytes((0x12, 0x34, 0x56, 0x78)) * 8
        refs = bytes(i % 2 for i in range(count))
        data = chunk(b"FORM", b"ICON" + b"".join((
            chunk(b"SINF", bytes((1, 1, 3, 4))),
            chunk(b"SSET", struct.pack("<HHI", 0, 32 * count, 0) + packed * count),
            chunk(b"RPAL", bytes(range(32))),
            chunk(b"RTBL", refs),
        )))
        palette = PalFile(bytes(768)).getPalette()
        icn = IcnFile(data, palette)
        self.assertEqual(icn.size, count)
        for i in (0, 127, 128, count - 1):
            first = 1 + 16 * refs[i]
            expected = bytes(range(first, first + 8)) * 8
            self.assertEqual(bytes(memoryview(icn.getSurface(i))), expected)

    def test_icn_sheet_layout_keeps_frame_and_row_order(self):
        data = self.make_icn()
        start = data.index(b"SSET") + 16
        data = data[:start] + b"\x11" * 32 + b"\x22" * 32 + data[start + 64:]
        palette = PalFile(bytes(768)).getPalette()
        cases = ((6, False, 1, 1), (5, True, 1, 1), (8, True, 2, 2),
                 (12, True, 3, 2), (18, True, 3, 3), (24, True, 2, 2),
                 (55, True, 11, 5))
        for count, framed, columns, rows in cases:
            with self.subTest(count=count, framed=framed):
                tiles = tuple(int(i % 5 < 2) for i in range(count))
                tilemap = MapFile(struct.pack(f"<{count + 1}H", 1, *tiles))
                sheet = IcnFile(data, palette, tilemap).getTiles(0, framed)
                frames = count // (columns * rows)
                self.assertEqual((sheet.width, sheet.height), (8 * columns * frames, 8 * rows))
                expected = b"".join(
                    b"".join(bytes((tiles[f * columns * rows + y * columns + x] + 1,)) * 8
                             for f in range(frames) for x in range(columns)) * 8
                    for y in range(rows)
                )
                self.assertEqual(bytes(memoryview(sheet)), expected)

    def test_icn_binding_ownership(self):
        original = bytearray(self.make_icn())
        palette = PalFile(bytes(768)).getPalette()
        tilemap = MapFile(struct.pack("<HHH", 1, 0, 1))
        references = sys.getrefcount(tilemap)
        image = IcnFile(original, palette, tilemap)
        original.extend(b"\x00")
        self.assertEqual(sys.getrefcount(tilemap), references)
        self.assertEqual(image.size, 2)
        self.assertEqual(image.getTiles(0).width, 16)

        rejected = bytearray(self.make_icn())
        with self.assertRaises(TypeError):
            image.__init__(rejected, palette, object())
        rejected.extend(b"\x00")
        self.assertEqual(image.getTiles(0).width, 16)

        image.__init__(self.make_icn(), palette)
        self.assertEqual(image.getSurface(0).width, 8)
        self.assertEqual(sys.getrefcount(tilemap), references)

    def test_icn_buffer_kinds_preserve_tile_pixels(self):
        data = self.make_icn()
        start = data.index(b"SSET") + 16  # chunk header and SSET header
        tile_bytes = bytes((0x12, 0x34, 0x56, 0x78)) * 8
        data = data[:start] + tile_bytes + data[start + len(tile_bytes):]
        palette = PalFile(bytes(768)).getPalette()
        mutable = bytearray(data)
        writable_view = memoryview(mutable)
        readonly_view = writable_view.toreadonly()
        original_references = sys.getrefcount(data)
        images = [IcnFile(buf, palette) for buf in
                  (data, mutable, writable_view, readonly_view)]
        self.assertEqual(sys.getrefcount(data), original_references)
        readonly_view.release()
        writable_view.release()
        mutable[start:start + len(tile_bytes)] = bytes(len(tile_bytes))
        mutable.extend(b"extra")  # decoder must not retain a buffer export
        expected = bytes(range(1, 9)) * 8
        for image in images:
            self.assertEqual(image.size, 2)
            self.assertEqual(bytes(memoryview(image.getSurface(0))), expected)
            self.assertEqual(bytes(memoryview(image.getSurface(1))), bytes(64))

    @staticmethod
    def make_wsa(first, second):
        header = struct.pack("<6H3I", 2, 4, 4, 1024, 24, 0, 0, 0, 0)
        frames = b"".join(bytes((0x85, 1, color, 0x80, 0, 0, 0x80))
                          for color in (first, second))
        return header + frames

    def test_wsa_save_generated_frames(self):
        palette = PalFile(bytes(768)).getPalette()
        first = bytes(1 + i % 251 for i in range(33 * 9))
        second = bytes([7]) + first[1:-1] + bytes([77])
        frame0 = Surface.fromPixels(33, 9, 8, first)
        frame1 = Surface.fromPixels(33, 9, 8, second)
        encoded = WsaFile.saveDuneWSA((frame0, frame1, frame1))
        self.assertIsInstance(encoded, bytes)
        animation = WsaFile(encoded, palette)
        self.assertEqual(animation.size, 3)
        for i, expected in ((2, second), (0, first), (1, second), (2, second)):
            frame = animation.getSurface(i)
            self.assertEqual((frame.width, frame.height), (33, 9))
            self.assertEqual(frame.getPixels(), expected)
        with self.assertRaisesRegex(ValueError, "equally sized indexed frames"):
            WsaFile.saveDuneWSA([frame0, Surface.fromPixels(1, 1, 8, b"\x01")])

    def test_wsa_count_index_and_continuation(self):
        palette = self.directory / "test.pal"
        palette.write_bytes(bytes(768))
        first = self.directory / "first.wsa"
        second = self.directory / "second.wsa"
        first.write_bytes(self.make_wsa(0x11, 0x22))
        second.write_bytes(self.make_wsa(0x44, 0x88))
        pal = PalFile(palette.read_bytes()).getPalette()
        animation = WsaFile(first.read_bytes(), pal)
        self.assertEqual(animation.getSurface(1).getPixels()[0], 0x33)
        self.assertEqual(animation.getSurface(0).getPixels()[0], 0x11)
        self.assertEqual(animation.getSurface(1).getPixels()[0], 0x33)
        self.assertEqual(self.run_cli("--wsa", first, "-p", palette, "-c", second, "-n").stdout.strip(), "4")

        continued = WsaFile(second.read_bytes(), pal, animation.getSurface(1))
        output = self.directory / "last.bmp"
        self.run_cli("--wsa", first, "-p", palette, "-c", second, "-i", "-1", "-o", output)
        self.assertEqual(output.read_bytes(), continued.getSurface(1).saveBMP())
        self.run_cli("--wsa", first, "-p", palette, "-c", second, "--all", "frame")
        self.assertEqual((self.directory / "frame-02.bmp").read_bytes(),
                         continued.getSurface(0).saveBMP())
        self.run_cli("--wsa", first, "-p", palette, "-c", second, "--all", "rgb",
                     "--scale", "super-xbr")
        self.assertEqual((self.directory / "rgb-02.bmp").read_bytes(),
                         continued.getSurface(0).getScaled(SuperXbr2X).saveBMP())
        self.run_cli("--wsa", first, "-p", palette, "-c", second, "--all", "scale2x",
                     "--scale", "2x")
        scaled = (self.directory / "scale2x-02.bmp").read_bytes()
        self.assertEqual(struct.unpack_from("<ii", scaled, 18), (8, 8))
        self.assertEqual(scaled, continued.getSurface(0).getScaled(Scale2X).saveBMP())

    def test_wsa_reinitialization(self):
        palette = PalFile(bytes(768)).getPalette()
        original = bytearray(self.make_wsa(0x11, 0x22))
        animation = WsaFile(original, palette)
        original.clear()
        previous = animation.getSurface(1)
        self.assertEqual(previous.getPixels()[0], 0x33)

        replacement = bytearray(self.make_wsa(0x44, 0x88))
        animation.__init__(replacement, palette)
        replacement.clear()
        self.assertEqual(animation.getSurface(1).getPixels()[0], 0xcc)
        state = animation.size, animation.fpms

        rejected = bytearray(self.make_wsa(0x11, 0x22))
        with self.assertRaisesRegex(TypeError, "third argument"):
            animation.__init__(rejected, palette, None)
        rejected.clear()
        self.assertEqual((animation.size, animation.fpms), state)
        self.assertEqual(animation.getSurface(0).getPixels()[0], 0x44)
        self.assertEqual(animation.getSurface(1).getPixels()[0], 0xcc)
        self.assertEqual(previous.getPixels()[0], 0x33)

    def test_wsa_bytes_stream_ownership(self):
        palette = PalFile(bytes(768)).getPalette()
        original = self.make_wsa(0x11, 0x22)
        animation = WsaFile(original, palette)
        del original

        with self.assertRaisesRegex(Exception, "Invalid WSA header"):
            animation.__init__(bytes(2) + self.make_wsa(0x11, 0x22)[2:], palette)
        self.assertEqual(animation.getSurface(1).getPixels(), bytes([0x33]) + bytes(15))

        mutable = bytearray(self.make_wsa(0x44, 0x88))
        view = memoryview(mutable).toreadonly()
        animation.__init__(view, palette)
        view.release()
        mutable.clear()
        self.assertEqual(animation.getSurface(1).getPixels(), bytes([0xcc]) + bytes(15))

        animation.__init__(self.make_wsa(0x55, 0xaa), palette)
        self.assertEqual(animation.getSurface(1).getPixels(), bytes([0xff]) + bytes(15))

    def test_shp_save_generated_frames(self):
        palette = PalFile(bytes(768)).getPalette()
        first = bytes([7]) * 257 + bytes(255)
        second = bytes(range(1, 61))
        frames = [Surface.fromPixels(32, 16, 8, first), Surface.fromPixels(12, 5, 8, second)]
        encoded = ShpFile.saveDuneSHP(frames)
        self.assertIsInstance(encoded, bytes)
        sprites = ShpFile(encoded, palette)
        self.assertEqual(sprites.size, 2)
        for i, width, height, pixels in ((1, 12, 5, second), (0, 32, 16, first)):
            frame = sprites.getSurface(i)
            self.assertEqual((frame.width, frame.height), (width, height))
            self.assertEqual(frame.getPixels(), pixels)
        with self.assertRaisesRegex(ValueError, "frame count"):
            ShpFile.saveDuneSHP([])
        with self.assertRaisesRegex(TypeError, r"frames\[1\] must be a Surface"):
            ShpFile.saveDuneSHP([frames[0], first])

    def test_shp_reused_frames_and_cli_tiles(self):
        palette = FIXTURES / "temperat.pal"
        sprite = FIXTURES / "mouse.shp"
        shp = ShpFile(sprite.read_bytes(), PalFile(palette.read_bytes()).getPalette())
        self.assertGreater(shp.getSurface(31).width, 0)
        first = shp.getSurface(0)
        output = self.directory / "tiles.bmp"
        self.run_cli("--shp", sprite, "-p", palette, "--size", "2x1", "--tiles", "0,0",
                     "-o", output)
        self.assertEqual(struct.unpack_from("<ii", output.read_bytes(), 18),
                         (first.width * 2, first.height))

    def test_shp_compressed_mouse_frames_match_reference(self):
        palette = PalFile((FIXTURES / "temperat.pal").read_bytes()).getPalette()
        shp = ShpFile((FIXTURES / "mouse.shp").read_bytes(), palette)
        self.assertEqual(shp.size, 222)
        pixels_digest = hashlib.sha256()
        bmp_digest = hashlib.sha256()
        for index in range(shp.size):
            frame = shp.getSurface(index)
            for digest, data in ((pixels_digest, frame.getPixels()),
                                 (bmp_digest, frame.saveBMP())):
                digest.update(len(data).to_bytes(8, "little"))
                digest.update(data)
        self.assertEqual(pixels_digest.hexdigest(),
                         "99cec1ac588903ca945ac10d3d52316a22f8d1f4ad3164aac578544a48fa6287")
        self.assertEqual(bmp_digest.hexdigest(),
                         "72c7abf3cda43e16e2d393ce04b9eef7717f5b8d7199eeb96665b50217e32f9a")

    def test_shp_reinitialization(self):
        file_data = (FIXTURES / "mouse.shp").read_bytes()
        original = bytearray(file_data)
        palette = PalFile((FIXTURES / "temperat.pal").read_bytes()).getPalette()
        shp = ShpFile(original, palette)
        original.clear()
        old_surface = shp.getSurface(31)
        old_bmp = old_surface.saveBMP()

        replacement = bytearray(file_data)
        black = PalFile(bytes(768)).getPalette()
        shp.__init__(replacement, black)
        replacement.clear()
        new_bmp = shp.getSurface(31).saveBMP()
        self.assertNotEqual(new_bmp, old_bmp)
        self.assertEqual(shp.getSurface(31).getPixels(), old_surface.getPixels())

        rejected = bytearray(file_data)
        with self.assertRaisesRegex(TypeError, "must be a Palette"):
            shp.__init__(rejected, None)
        rejected.clear()
        self.assertEqual(shp.getSurface(31).saveBMP(), new_bmp)
        self.assertEqual(old_surface.saveBMP(), old_bmp)

    def test_shp_deferred_bytes_stream(self):
        fixture = FIXTURES / "mouse.shp"
        palette = PalFile((FIXTURES / "temperat.pal").read_bytes()).getPalette()
        original = fixture.read_bytes()
        expected_file = ShpFile(bytearray(original), palette)
        order = (31, 0, 31, 1)
        expected = [expected_file.getSurface(i).saveBMP() for i in order]
        shp = ShpFile(original, palette)
        del original

        with self.assertRaisesRegex(Exception, "Incomplete SHP index"):
            shp.__init__(b"", palette)
        self.assertEqual([shp.getSurface(i).saveBMP() for i in order], expected)

        mutable = bytearray(fixture.read_bytes())
        view = memoryview(mutable).toreadonly()
        shp.__init__(view, palette)
        view.release()
        mutable.clear()
        self.assertEqual([shp.getSurface(i).saveBMP() for i in order], expected)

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

    def test_pak_shrink_and_delete(self):
        folder = self.directory / "Prøver 日本語"
        folder.mkdir()
        path = folder / "Æøå 地図.pak"
        pak = PakFile(str(path), create=True)
        pak.open("FIRST.BIN", "w")
        pak.write(b"old data")
        pak.open("SECOND.BIN", "w")
        pak.write(b"keep this")
        pak.close()
        del pak
        original_size = path.stat().st_size

        pak = PakFile(str(path))
        pak.open("FIRST.BIN", "w")
        pak.write(b"x")
        del pak  # This must commit the pending write before it truncates.
        self.assertEqual(path.stat().st_size, original_size - 7)
        output = folder / "uttrekk.bin"
        self.run_cli("--pak", path, "--extract", "FIRST.BIN", "-o", output)
        self.assertEqual(output.read_bytes(), b"x")

        pak = PakFile(str(path))
        pak.open("FIRST.BIN")
        self.assertEqual(pak.read(), b"x")
        pak.open("SECOND.BIN")
        self.assertEqual(pak.read(), b"keep this")
        pak.delete("FIRST.BIN")
        pak.delete("SECOND.BIN")
        pak.delete("MISSING.BIN")
        del pak
        self.assertEqual(path.stat().st_size, 0)

    def test_pak_block_resize_preserves_neighboring_members(self):
        def archive_bytes(members):
            offset = 4 + sum(len(name) + 5 for name, _ in members)
            header = bytearray()
            for name, data in members:
                header.extend(struct.pack("<I", offset))
                header.extend(name.encode("ascii") + bytes(1))
                offset += len(data)
            return bytes(header) + bytes(4) + b"".join(data for _, data in members)

        path = self.directory / "blocks.pak"
        first = ("FIRST.BIN", b"before")
        middle = ("MID.BIN", b"old")
        last = ("LAST.BIN", bytes(range(256)) * 603 + PAYLOAD)
        path.write_bytes(archive_bytes([first, middle, last]))

        larger = PAYLOAD * 9500 + b"tail"
        pak = PakFile(str(path))
        self.assertTrue(pak.open(middle[0], "w"))
        pak.write(larger)
        pak.close()
        del pak
        self.assertEqual(path.read_bytes(), archive_bytes([first, (middle[0], larger), last]))

        pak = PakFile(str(path))
        pak.delete(middle[0])
        del pak
        self.assertEqual(path.read_bytes(), archive_bytes([first, last]))
        extracted = self.directory / "preserved.bin"
        self.run_cli("--pak", path, "--extract", last[0], "-o", extracted)
        self.assertEqual(extracted.read_bytes(), last[1])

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

    def test_pak_read_only_archive(self):
        path = self.directory / "read-only.pak"
        target = self.directory / "out.bin"
        source = self.directory / "DATA.BIN"
        source.write_bytes(PAYLOAD)
        self.run_cli("--pak", path, "--add", source)
        original = path.read_bytes()
        path.chmod(stat.S_IREAD)
        self.addCleanup(path.chmod, stat.S_IREAD | stat.S_IWRITE)

        with self.assertRaises(ValueError):
            PakFile(str(path), create=True, read_only=True)
        pak = PakFile(str(path), read_only=True)
        self.assertEqual(pak.listfiles(), ("DATA.BIN",))
        pak.open("DATA.BIN")
        with self.assertRaises(PermissionError):
            pak.open("DATA.BIN", "w")
        with self.assertRaises(PermissionError):
            pak.delete("DATA.BIN")
        self.assertEqual(pak.read(), PAYLOAD)
        del pak

        self.assertEqual(self.run_cli("--pak", path, "--list").stdout.strip(),
                         "DATA.BIN")
        self.run_cli("--pak", path, "--extract", "DATA.BIN", "-o", target)
        self.assertEqual(target.read_bytes(), PAYLOAD)
        self.assertEqual(path.read_bytes(), original)

    def test_pak_member_seek(self):
        path = self.directory / "seek.pak"
        pak = PakFile(str(path), create=True)
        pak.open("DATA.BIN", "w")
        pak.write(b"abcdef")
        pak.close()

        pak.open("DATA.BIN", "r+")
        pak.seekg(2)
        self.assertEqual(pak.read(1), b"c")
        pak.seekg(1, os.SEEK_CUR)
        self.assertEqual(pak.tellg(), 4)
        with self.assertRaises(ValueError):
            pak.seekg(0, 99)
        with self.assertRaises(OSError):
            pak.seekg(-20, os.SEEK_END)
        self.assertEqual(pak.read(1), b"e")
        pak.seekg(-2, os.SEEK_END)
        self.assertEqual(pak.read(), b"ef")
        pak.seekp(-3, os.SEEK_END)
        self.assertEqual(pak.tellp(), 3)
        pak.write(b"XY")
        pak.seekp(-1, os.SEEK_CUR)
        pak.write(b"Z")
        pak.close()

        pak.open("DATA.BIN", "r")
        with self.assertRaises(OSError):
            pak.seekp(0)
        self.assertEqual(pak.read(), b"abcXZf")

    def test_pak_large_member_extract(self):
        archive = self.directory / "large.pak"
        payload = (bytes(range(256)) + b"eastwood") * 12289
        pak = PakFile(str(archive), create=True)
        pak.open("large.bin", "w")
        pak.write(payload)
        pak.close()

        output = self.directory / "large.bin"
        self.run_cli("--pak", archive, "--extract", "large.bin", "-o", output)
        self.assertEqual(output.read_bytes(), payload)

    def test_pak_io_preserves_source_files(self):
        source = self.directory / "DATA.BIN"
        source.write_bytes(PAYLOAD)
        archive = self.directory / "data.pak"
        missing = self.directory / "MISSING.BIN"
        result = self.run_cli("--pak", archive, "--add", missing, check=False)
        self.assertEqual(result.returncode, 2)
        self.assertFalse(archive.exists())

        self.run_cli("--pak", archive, "--add", source)
        original = archive.read_bytes()
        alias = self.directory / "alias.pak"
        os.link(archive, alias)
        for target in (archive, alias):
            result = self.run_cli("--pak", archive, "--extract", source.name,
                                  "--output", target, check=False)
            self.assertEqual(result.returncode, 2)
            self.assertIn("cannot overwrite the source PAK archive", result.stderr)
            result = self.run_cli("--pak", archive, "--add", target, check=False)
            self.assertEqual(result.returncode, 2)
            self.assertIn("cannot add a PAK archive to itself", result.stderr)
            self.assertEqual(archive.read_bytes(), original)

    @unittest.skipIf(os.name == "nt", "colon is not permitted in native Windows filenames")
    def test_cli_file_and_archive_paths_with_colons(self):
        data = struct.pack("<3H", 1, 9, 15)
        raw = self.directory / "tiles:local.map"
        raw.write_bytes(data)
        self.assertEqual(self.run_cli("--map", raw, "-i", 0).stdout.strip(), "(9, 15)")
        member = self.directory / "ICON.MAP"
        member.write_bytes(data)
        archive = self.directory / "game:data.pak"
        self.run_cli("--pak", archive, "--add", member)
        result = self.run_cli("--map", f"{archive}:ICON.MAP", "-i", 0)
        self.assertEqual(result.stdout.strip(), "(9, 15)")

    def test_map_rows_and_cli(self):
        # Three 16-bit word offsets. The second row is intentionally empty.
        data = struct.pack("<7H", 3, 5, 5, 0x0001, 0x1234, 0x00ff, 0xabcd)
        tilemap = MapFile(data)
        self.assertEqual((tilemap[0], tilemap[1], tilemap[-1]),
                         ((1, 0x1234), (), (0xff, 0xabcd)))
        self.assertEqual(len(tilemap), 3)
        source = self.directory / "icon.map"
        source.write_bytes(data)
        self.assertEqual(self.run_cli("--map", source, "-n", "-i", 2).stdout.splitlines(),
                         ["3", "(255, 43981)"])
        bad_index = self.run_cli("--map", source, "-i", 3, check=False)
        self.assertEqual(bad_index.returncode, 2)
        self.assertIn("tile map index out of range", bad_index.stderr)
        with self.assertRaisesRegex(ValueError, "16-bit words"):
            MapFile(b"\x01")

    def check_readonly_archive_cli(self, mode, path, names, member, payload):
        self.assertEqual(self.run_cli(mode, path, "--list").stdout.splitlines(), names)
        result = self.run_cli(mode, path, "--read", member, text=False)
        self.assertEqual(result.stdout, payload)
        self.assertEqual(result.stderr, b"")
        missing = self.run_cli(mode, path, "--read", "MISSING", check=False, text=False)
        self.assertEqual(missing.returncode, 2)
        self.assertEqual(missing.stdout, b"")
        self.assertIn(b"archive member not found", missing.stderr)
        for args in ((), ("--list", "--read", member)):
            invalid = self.run_cli(mode, path, *args, check=False)
            self.assertEqual(invalid.returncode, 2)
            self.assertIn("specify exactly one", invalid.stderr)

    def test_installshield_reads_stored_and_compressed_members(self):
        base = 255
        packed = bytes.fromhex("00 04 82 24 25 8f 80 7f")  # Mark Adler's blast example.
        stored = b"before\x00after"
        plain = b"AIAIAIAIAIAIA"

        def directory(name):
            return struct.pack("<HHH", 1, 6 + len(name), len(name)) + name

        def member(name, size, encoded, offset, attributes):
            data = bytearray(30)
            struct.pack_into("<III", data, 3, size, len(encoded), offset)
            struct.pack_into("<H", data, 23, 30 + len(name))
            data[25] = attributes
            data[29] = len(name)
            return data + name

        # Deliberately use a different physical data order from the directory.
        toc = (directory(b"") + directory(b"SUB\\NESTED") +
               member(b"PLAIN.TXT", len(stored), stored, base + len(packed), 16) +
               member(b"PACKED.BIN", len(plain), packed, base, 0))
        image = bytearray(base)
        image[:8] = bytes.fromhex("13 5d 65 8c 3a 01 02 00")
        image.extend(packed + stored)
        struct.pack_into("<H", image, 12, 2)
        struct.pack_into("<I", image, 18, len(image) + len(toc))
        struct.pack_into("<I", image, 41, len(image))
        struct.pack_into("<H", image, 49, 2)
        image.extend(toc)
        path = self.directory / "InstallShield ø.Z"
        path.write_bytes(image)
        archive = InstallShieldFile(path)
        self.assertEqual(archive.names(), ["PLAIN.TXT", "SUB/NESTED/PACKED.BIN"])
        self.assertEqual(archive.read("PLAIN.TXT"), stored)
        self.assertEqual(archive.read("SUB/NESTED/PACKED.BIN"), plain)
        self.assertEqual(archive.read("SUB/NESTED/PACKED.BIN"), plain)
        with self.assertRaises(KeyError):
            archive.read("MISSING.TXT")
        self.check_readonly_archive_cli("--isz", path, archive.names(),
                                        "SUB/NESTED/PACKED.BIN", plain)

    @staticmethod
    def make_iso():
        sector = 2048
        image = bytearray(25 * sector)

        def both(value, width):
            return value.to_bytes(width, "little") + value.to_bytes(width, "big")

        def record(block, size, flags, name):
            length = 33 + len(name) + (len(name) % 2 == 0)
            entry = bytearray(length)
            entry[0] = length
            entry[2:10] = both(block, 4)
            entry[10:18] = both(size, 4)
            entry[18:25] = bytes((96, 10, 31, 12, 0, 0, 0))
            entry[25] = flags
            entry[28:32] = both(1, 2)
            entry[32] = len(name)
            entry[33:33 + len(name)] = name
            return entry

        def write(block, data):
            image[block * sector:block * sector + len(data)] = data

        primary = bytearray(sector)
        primary[:7] = b"\x01CD001\x01"
        primary[8:40] = b"LIBEASTWOOD".ljust(32)
        primary[40:72] = b"EASTWOOD_TEST".ljust(32)
        primary[80:88] = both(25, 4)
        primary[120:124] = both(1, 2)
        primary[124:128] = both(1, 2)
        primary[128:132] = both(sector, 2)
        primary[132:140] = both(22, 4)
        primary[140:144] = struct.pack("<I", 22)
        primary[148:152] = struct.pack(">I", 23)
        primary[156:190] = record(19, sector, 2, b"\x00")
        primary[881] = 1
        write(16, b"\x00CD001\x01")  # A boot descriptor precedes the primary one.
        write(17, primary)
        write(18, b"\xffCD001\x01")
        payload = b"Westwood\x00\xff\n"
        write(19, b"".join((
            record(19, sector, 2, b"\x00"), record(19, sector, 2, b"\x01"),
            record(20, sector, 2, b"DATA"), record(24, 0, 0, b"EMPTY.;1"),
        )))
        write(20, b"".join((
            record(20, sector, 2, b"\x00"), record(19, sector, 2, b"\x01"),
            record(21, len(payload), 0, b"TEST.BIN;1"),
        )))
        write(21, payload)
        for block, order in ((22, "<"), (23, ">")):
            write(block, struct.pack(order + "BBIH", 1, 0, 19, 1) + b"\0\0" +
                  struct.pack(order + "BBIH", 4, 0, 20, 1) + b"DATA")
        return image, payload

    def test_iso_lists_and_reads_primary_tree(self):
        image, payload = self.make_iso()
        path = self.directory / "Westwood ø.iso"
        path.write_bytes(image)
        iso = IsoFile(path)
        self.assertEqual(iso.names(), ["DATA/TEST.BIN", "EMPTY"])
        self.assertEqual(iso.read("EMPTY"), b"")
        self.assertEqual(iso.read("DATA/TEST.BIN"), payload)
        self.assertEqual(iso.read("DATA/TEST.BIN"), payload)
        with self.assertRaises(KeyError):
            iso.read("missing")
        with self.assertRaises(ValueError):
            iso.__init__(self.directory / "not-present.iso")
        self.assertEqual(iso.read("DATA/TEST.BIN"), payload)
        self.check_readonly_archive_cli("--iso", path, iso.names(), "DATA/TEST.BIN", payload)

    def test_vqp_triangular_and_full_tables(self):
        packed = struct.pack("<I", 2) + bytes(
            (13 * high + 7 * low + table) % 256
            for table in range(2) for high in range(256) for low in range(high + 1)
        )
        vqp = VqpFile(packed)
        self.assertEqual(len(vqp), 2)
        for table in range(2):
            self.assertEqual(
                bytes(vqp.getAverage(a, b, table) for a in range(256) for b in range(256)),
                bytes((max(a, b) * 13 + min(a, b) * 7 + table) % 256
                      for a in range(256) for b in range(256)),
            )

        raw = bytearray((3 * a + 5 * b) % 256 for a in range(256) for b in range(256))
        full = VqpFile(memoryview(raw))
        raw[3 * 256 + 5] = 99
        self.assertEqual(len(full), 1)
        self.assertEqual((full.getAverage(3, 5), full.getAverage(5, 3)), (34, 30))
        with self.assertRaises(ValueError):
            full.__init__(packed[:-1])
        self.assertEqual(full.getAverage(3, 5), 34)
        full.__init__(raw)
        self.assertEqual(full.getAverage(3, 5), 99)
        for table in (-1, 1):
            with self.assertRaises(IndexError):
                full.getAverage(0, 0, table)
        for first, second in ((-1, 0), (0, 256)):
            with self.assertRaises(ValueError):
                full.getAverage(first, second)

    def test_vqp_generates_from_palette(self):
        levels = [min(value, 63) for value in range(256)]
        grayscale = PalFile(bytes(value for value in levels for _ in range(3))).getPalette()
        generated = VqpFile.fromPalette(grayscale)
        self.assertEqual(len(generated), 1)
        self.assertEqual(
            bytes(generated.getAverage(a, b) for a in range(256) for b in range(256)),
            bytes((a + b) // 2 for a in levels for b in levels),
        )
        tied = PalFile(bytes(768)).getPalette()
        self.assertEqual(VqpFile.fromPalette(tied).getAverage(200, 51), 0)
        with self.assertRaises(TypeError):
            VqpFile.fromPalette(bytes(768))

    def test_vqp_optional_redmean_metric(self):
        colors = [(0, 0, 0), (63, 63, 63), (41, 31, 31), (31, 40, 31)]
        palette = PalFile(bytes(channel for color in colors for channel in color) + bytes(252 * 3)).getPalette()
        unweighted = VqpFile.fromPalette(palette)
        weighted = VqpFile.fromPalette(palette=palette, metric="redmean")
        self.assertEqual(unweighted.getAverage(0, 1), 3)
        self.assertEqual(VqpFile.fromPalette(palette, "rgb").getAverage(0, 1), 3)
        self.assertEqual(weighted.getAverage(0, 1), 2)
        self.assertEqual(weighted.getAverage(1, 0), 2)
        self.assertEqual(weighted.getAverage(2, 2), 2)
        with self.assertRaisesRegex(ValueError, "metric"):
            VqpFile.fromPalette(palette, metric="other")

    @staticmethod
    def make_tmp(red_alert):
        pixels = bytes([7]) * 576 + bytes([0xc1]) * 576
        indices = bytes([1, 0xff, 0, 1])
        if red_alert:
            start = 40 + len(pixels)
            header = struct.pack("<HHIHH7I", 24, 24, 4, 2, 2,
                                 start + 12, 40, 0, 0, start + 4, start + 8, start)
            return header + pixels + indices + bytes(8)
        start = 32 + len(pixels)
        header = struct.pack("<HH7I", 24, 24, 4, start + 8, 32, 0, 0, start + 4, start)
        return header + pixels + indices + bytes(4)

    def test_tmp_tiles_and_atlas(self):
        palette = PalFile(bytes(768)).getPalette()
        tiles = tuple(bytes([value]) * 576 for value in (0xc1, 0, 7, 0xc1))
        for red_alert in (False, True):
            with self.subTest(red_alert=red_alert):
                tmp = TmpFile(self.make_tmp(red_alert))
                columns, rows = (2, 2) if red_alert else (4, 1)
                self.assertEqual((len(tmp), tmp.widthInTiles, tmp.heightInTiles), (4, columns, rows))
                for index, pixels in enumerate(tiles):
                    tile = tmp.getTile(index, palette)
                    self.assertEqual((tile.width, tile.height), (24, 24))
                    self.assertEqual(tile.getPixels(), pixels)
                self.assertEqual(tmp.getTile(-1, palette).getPixels(), tiles[-1])
                with self.assertRaises(IndexError):
                    tmp.getTile(4, palette)
                with self.assertRaises(TypeError):
                    tmp.getSurface(None)
                atlas = tmp.getSurface(palette)
                self.assertEqual((atlas.width, atlas.height), (24 * columns, 24 * rows))
                expected = b"".join(
                    b"".join(tile[y * 24:(y + 1) * 24] for tile in tiles[row:row + columns])
                    for row in range(0, len(tiles), columns) for y in range(24)
                )
                self.assertEqual(atlas.getPixels(), expected)

    def test_tmp_owns_buffer_and_preserves_state(self):
        palette = PalFile(bytes(768)).getPalette()
        source = bytearray(self.make_tmp(False))
        tmp = TmpFile(memoryview(source))
        source[32 + 576] = 0x2a
        with self.assertRaisesRegex(ValueError, "TMP"):
            tmp.__init__(b"")
        tile = tmp.getTile(0, palette)
        self.assertEqual(tile.getPixels(), bytes([0xc1]) * 576)
        tmp.__init__(source)
        self.assertEqual(tmp.getTile(0, palette).getPixels()[0], 0x2a)
        del tmp
        self.assertEqual(tile.getPixels(), bytes([0xc1]) * 576)

    @staticmethod
    def make_aud(codec, flags, rate, chunks):
        payload = b"".join(
            struct.pack("<HHI", len(data), length, 0xdeaf) + data
            for length, data in chunks
        )
        return struct.pack("<HIIBB", rate, len(payload),
                           sum(length for length, _ in chunks), flags, codec) + payload

    @staticmethod
    def xmi_chunk(tag, payload):
        return tag + struct.pack(">I", len(payload)) + payload + bytes(len(payload) % 2)

    @classmethod
    def xmi_form(cls, events):
        return cls.xmi_chunk(b"FORM", b"XMID" + cls.xmi_chunk(b"EVNT", events))

    @staticmethod
    def midi_track(events, division=60):
        return b"MThd" + struct.pack(">IHHH", 6, 0, 1, division) + b"MTrk" + struct.pack(">I", len(events)) + events

    def test_xmi_render_opl_sound_effect(self):
        # Synthetic C-major sound effect: note 60 with a four-tick duration.
        events = bytes.fromhex("c0 00 90 3c 64 04 04 ff 2f 00")
        source = XmiFile(self.xmi_form(events))
        pcm = source.renderOpl(sampleRate=16000)
        self.assertIs(type(pcm), bytes)
        self.assertGreater(len(pcm), 2000)
        self.assertEqual(len(pcm) % 2, 0)
        self.assertNotEqual(pcm, bytes(len(pcm)))
        with self.assertRaises(IndexError):
            source.renderOpl(track=1)
        with self.assertRaises(ValueError):
            source.renderOpl(sampleRate=0)

    def test_xmi_opl_patch_selection(self):
        patch = bytes.fromhex("01 02 3f 00 f2 f2 77 77 00 00 01")
        melodic = XmiFile(self.xmi_form(bytes.fromhex("c0 05 90 3c 64 04 04 ff 2f 00")))
        drum = XmiFile(self.xmi_form(bytes.fromhex("99 3c 64 04 04 ff 2f 00")))
        default = melodic.renderOpl()
        changed = melodic.renderOpl(programs={5: patch})
        self.assertEqual(len(changed), len(default))
        self.assertNotEqual(changed, default)
        self.assertEqual(drum.renderOpl(percussion={60: patch}), changed)
        self.assertEqual(melodic.renderOpl(programs={6: patch}), default)
        self.assertEqual(melodic.renderOpl(), default)
        for invalid in ({128: patch}, {-1: patch}, {5: patch[:-1]}, {0: patch + b"x"}):
            with self.assertRaises(ValueError):
                melodic.renderOpl(programs=invalid)
        for invalid in ([], {"5": patch}, {5: "invalid"}):
            with self.assertRaises(TypeError):
                melodic.renderOpl(percussion=invalid)
        for rate in (-1, 96001, 2**32 + 44100):
            with self.assertRaises((ValueError, OverflowError)):
                melodic.renderOpl(sampleRate=rate)
        with self.assertRaises((ValueError, OverflowError)):
            melodic.renderOpl(maxDurationSeconds=2**32 + 1)

    @staticmethod
    def opl_files():
        # The same patch in three layouts. The ADL record starts 12 bytes
        # after the pointer tables and uses a different register order.
        patch = bytes.fromhex("01 02 3f 00 f2 f2 77 77 00 00 01")
        ibk = bytearray(b"IBK\x1a" + bytes(3200))
        for slot in (5, 60):
            offset = 4 + slot * 16
            ibk[offset:offset + 11] = patch
        sbi = b"SBI\x1a" + b"single".ljust(32, b"\0") + patch + bytes(5)
        adl = bytearray(b"\xff" * 1132)
        struct.pack_into("<H", adl, 620 + 2 * 7, 1012)
        adl.extend(bytes.fromhex("01 02 01 00 00 3f 00 f2 f2 77 77"))
        return patch, bytes(ibk), sbi, bytes(adl)

    def test_opl_instrument_import(self):
        patch, ibk, sbi, adl = self.opl_files()
        buf = bytearray(ibk)
        bank = XmiFile.readOplIbk(memoryview(buf))
        buf.clear()
        self.assertEqual(set(bank), set(range(128)))
        self.assertEqual(bank[5], patch)
        self.assertEqual(bank[60], patch)
        self.assertEqual(bank[127], bytes(11))
        self.assertEqual(XmiFile.readOplSbi(sbi), patch)
        self.assertEqual(XmiFile.readOplAdl(adl, 7), patch)
        self.assertEqual(XmiFile.readOplAdl(adl, instrument=7, tableEntries=250), patch)
        melodic = XmiFile(self.xmi_form(bytes.fromhex("c0 05 90 3c 64 04 04 ff 2f 00")))
        drum = XmiFile(self.xmi_form(bytes.fromhex("99 3c 64 04 04 ff 2f 00")))
        expected = melodic.renderOpl(programs={5: patch})
        self.assertEqual(melodic.renderOpl(programs=bank), expected)
        self.assertEqual(drum.renderOpl(percussion=bank), expected)
        for reader, data in ((XmiFile.readOplIbk, ibk), (XmiFile.readOplSbi, sbi)):
            for bad in (b"", data[:40], b"X" + data[1:], data + b"\0"):
                with self.assertRaises(ValueError):
                    reader(bad)
            with self.assertRaises(TypeError):
                reader("not bytes")
        for args in ((adl[:-1], 7), (adl, -1), (adl, 0), (adl, 250), (adl, 7, 300),
                     (adl, 7, 500), (adl, 2**100), (adl, 7, -250)):
            with self.assertRaises((ValueError, OverflowError)):
                XmiFile.readOplAdl(*args)

    def test_opl_metadata_and_rhythm(self):
        patch, ibk, sbi, _ = self.opl_files()
        bank = bytearray(ibk)
        bank[4 + 16 * 5 + 12] = 0xf4
        bank[4 + 16 * 60 + 11:4 + 16 * 60 + 14] = bytes((6, 0, 48))
        plain = XmiFile.readOplIbk(bank)
        tuned = XmiFile.readOplIbk(bank, metadata=True)
        self.assertEqual(plain[5], patch)
        self.assertEqual(tuned[5], patch + b"\x00\xf4\x00")
        self.assertEqual(tuned[60], patch + b"\x06\x00\x30")
        melodic = XmiFile(self.xmi_form(bytes.fromhex("c0 05 90 3c 64 04 04 ff 2f 00")))
        down = XmiFile(self.xmi_form(bytes.fromhex("c0 05 90 30 64 04 04 ff 2f 00")))
        drum = XmiFile(self.xmi_form(bytes.fromhex("99 3c 64 04 04 ff 2f 00")))
        expected = down.renderOpl(programs=plain)
        self.assertNotEqual(melodic.renderOpl(programs=plain), expected)
        self.assertEqual(melodic.renderOpl(programs=tuned), expected)
        self.assertEqual(drum.renderOpl(percussion=tuned), expected)

        sbi = sbi[:47] + bytes((6, 0, 48))
        self.assertEqual(XmiFile.readOplSbi(sbi), patch)
        self.assertEqual(XmiFile.readOplSbi(sbi[:47], metadata=True), patch + bytes(3))
        self.assertEqual(XmiFile.readOplSbi(sbi, metadata=True), tuned[60])
        hardware = drum.renderOpl(percussion=tuned, rhythmMode=True)
        self.assertNotEqual(hardware, expected)
        self.assertTrue(any(hardware))
        self.assertEqual(len(hardware), len(expected))
        for bad in (sbi[:-1], sbi[:47] + bytes((7, 0, 128)), sbi[:47] + bytes((11, 0, 1))):
            self.assertEqual(XmiFile.readOplSbi(bad), patch)
            with self.assertRaises(ValueError):
                XmiFile.readOplSbi(bad, metadata=True)
            with self.assertRaises(ValueError):
                drum.renderOpl(percussion={60: bad[36:]}, rhythmMode=True)
        bank[4 + 16 * 127 + 11] = 1
        with self.assertRaises(ValueError):
            XmiFile.readOplIbk(bank, metadata=True)
        self.assertEqual(drum.renderOpl(percussion=tuned, rhythmMode=True), hardware)

    def test_xmi_cli_rhythm(self):
        patch, ibk, sbi, _ = self.opl_files()
        source = self.directory / "kit.xmi"
        bank = self.directory / "kit.ibk"
        single = self.directory / "kick.sbi"
        output = self.directory / "kit.wav"
        source.write_bytes(self.xmi_form(bytes.fromhex("99 3c 64 04 04 ff 2f 00")))
        metadata = bytes((6, 0, 48))
        single.write_bytes(sbi[:47] + metadata)
        data = bytearray(ibk)
        data[4 + 16 * 60 + 11:4 + 16 * 60 + 14] = metadata
        bank.write_bytes(data)
        track = XmiFile(source.read_bytes())
        for options, value, rhythm in (
                (("--drum-ibk", bank), patch, False),
                (("--drum-ibk", bank, "--opl-metadata"), patch + metadata, False),
                (("--drum-ibk", bank, "--opl-rhythm"), patch + metadata, True),
                (("--drum-sbi", 60, single, "--opl-rhythm"), patch + metadata, True)):
            self.run_cli("--xmi", source, "--opl", *options, "-o", output)
            with wave.open(str(output), "rb") as wav:
                self.assertEqual(wav.readframes(wav.getnframes()),
                                 track.renderOpl(percussion={60: value}, rhythmMode=rhythm))
        single.write_bytes(sbi[:47] + b"\x06")
        for args in (("--opl-rhythm",), ("--opl-metadata",), ("--drum-sbi", 60, single),
                     ("--opl", "--opl-rhythm", "--drum-sbi", 60, single)):
            before = output.read_bytes()
            result = self.run_cli("--xmi", source, *args, "-o", output, check=False)
            self.assertEqual(result.returncode, 2, result.stderr)
            self.assertNotIn("Traceback", result.stderr)
            self.assertEqual(output.read_bytes(), before)

    def test_xmi_cli_instrument_import(self):
        patch, ibk, sbi, adl = self.opl_files()
        source = self.directory / "sound.xmi"
        output = self.directory / "sound.wav"
        bank = self.directory / "bank.ibk"
        archive = self.directory / "bank.pak"
        single = self.directory / "patch.sbi"
        music = self.directory / "music.adl"
        melodic = self.xmi_form(bytes.fromhex("c0 05 90 3c 64 04 04 ff 2f 00"))
        drum = self.xmi_form(bytes.fromhex("99 3c 64 04 04 ff 2f 00"))
        expected = XmiFile(melodic).renderOpl(programs={5: patch})
        bank.write_bytes(ibk)
        oversized = self.directory / "oversized.ibk"
        oversized.write_bytes(ibk + b"x")
        single.write_bytes(sbi)
        music.write_bytes(adl)
        self.run_cli("--pak", archive, "--add", bank)
        member = f"{archive}:{bank.name}"
        for data, options in ((melodic, ("--ibk", member)), (drum, ("--drum-ibk", bank)),
                              (melodic, ("--sbi", 5, single)), (melodic, ("--adl", 5, 7, music))):
            source.write_bytes(data)
            self.run_cli("--xmi", source, "--opl", *options, "-o", output)
            with wave.open(str(output), "rb") as wav:
                self.assertEqual(wav.readframes(wav.getnframes()), expected)
        for target, options in ((output, ("--ibk", bank)), (output, ("--opl", "--ibk", single)),
                                (output, ("--opl", "--ibk", oversized)),
                                (output, ("--opl", "--ibk", self.directory / "missing.ibk")),
                                (output, ("--opl", "--sbi", "invalid", single)),
                                (output, ("--opl", "--adl", 5, 6, music)),
                                (output, ("--opl", "--adl-entries", 500)),
                                (output, ("--opl", "--sbi", 128, single)),
                                (bank, ("--opl", "--ibk", bank)),
                                (archive, ("--opl", "--ibk", member)),
                                (single, ("--opl", "--sbi", 5, single)),
                                (music, ("--opl", "--adl", 5, 7, music))):
            before = target.read_bytes()
            result = self.run_cli("--xmi", source, *options, "-o", target, check=False)
            self.assertEqual(result.returncode, 2, result.stderr)
            self.assertNotIn("Traceback", result.stderr)
            self.assertEqual(target.read_bytes(), before)

    def test_xmi_converts_tracks_with_independent_tempos(self):
        first = bytes.fromhex("ff 51 03 07 a1 20 c0 05 ff 51 03 06 1a 80 04 ff 2f 00")
        second = bytes.fromhex("ff 51 03 06 1a 80 c1 08 07 ff 2f 00")
        header = self.xmi_chunk(b"FORM", b"XDIR" + self.xmi_chunk(b"INFO", b"\x02\x00"))
        source = bytearray(header + self.xmi_chunk(
            b"CAT ", b"XMID" + self.xmi_form(first) + self.xmi_form(second)))
        xmi = XmiFile(memoryview(source))
        source.clear()
        first_midi = self.midi_track(bytes.fromhex("00 ff 51 03 07 a1 20 00 c0 05 0c ff 2f 00"), 180)
        second_midi = self.midi_track(bytes.fromhex("00 ff 51 03 06 1a 80 00 c1 08 15 ff 2f 00"), 144)
        self.assertEqual(len(xmi), 2)
        self.assertEqual(xmi.saveMIDI(1), second_midi)
        self.assertEqual(xmi.saveMIDI(), first_midi)
        self.assertEqual(xmi.saveMIDI(1), second_midi)
        with self.assertRaises(IndexError):
            xmi.saveMIDI(2)
        with self.assertRaises(ValueError):
            xmi.__init__(b"")
        self.assertEqual(xmi.saveMIDI(1), second_midi)

    def test_xmi_cli_count_and_export(self):
        one = self.xmi_form(bytes.fromhex("c0 05 ff 2f 00"))
        two = self.xmi_form(bytes.fromhex("c1 08 07 ff 2f 00"))
        header = self.xmi_chunk(b"FORM", b"XDIR" + self.xmi_chunk(b"INFO", b"\x02\x00"))
        data = header + self.xmi_chunk(b"CAT ", b"XMID" + one + two)
        source = self.directory / "music.xmi"
        output = self.directory / "track.mid"
        source.write_bytes(data)
        self.assertEqual(self.run_cli("--xmi", source, "--count").stdout.strip(), "2")
        self.run_cli("--xmi", source, "-o", output)
        self.assertEqual(output.read_bytes(), self.midi_track(bytes.fromhex("00 c0 05 00 ff 2f 00")))
        self.run_cli("--xmi", source, "--index", 1, "-o", output)
        second = self.midi_track(bytes.fromhex("00 c1 08 15 ff 2f 00"))
        self.assertEqual(output.read_bytes(), second)

        invalid = self.run_cli("--xmi", source, "-i", 2, "-o", output, check=False)
        self.assertEqual(invalid.returncode, 2)
        self.assertIn("track index out of range", invalid.stderr)
        self.assertEqual(output.read_bytes(), second)
        self.assertEqual(self.run_cli("--xmi", source, "-o", source, check=False).returncode, 2)
        self.assertEqual(source.read_bytes(), data)

        archive = self.directory / "music.pak"
        self.run_cli("--pak", archive, "--add", source)
        member = f"{archive}:{source.name}"
        self.run_cli("--xmi", member, "-i", 1, "-o", output)
        self.assertEqual(output.read_bytes(), second)

    def test_xmi_cli_opl_export(self):
        source = self.directory / "fx.xmi"
        output = self.directory / "fx.wav"
        data = self.xmi_form(bytes.fromhex("c0 00 90 3c 64 04 04 ff 2f 00"))
        source.write_bytes(data)
        self.run_cli("--xmi", source, "--opl", "--sample-rate", 16000,
                     "--max-duration", 1, "-o", output)
        with wave.open(str(output), "rb") as wav:
            self.assertEqual((wav.getnchannels(), wav.getsampwidth(), wav.getframerate()),
                             (1, 2, 16000))
            self.assertEqual(wav.readframes(wav.getnframes()), XmiFile(data).renderOpl(0, 16000, 1))
        before = output.read_bytes()
        for args in (("--opl", "--sample-rate", 0), ("--opl", "--index", 1),
                     ("--opl", "--max-duration", 301), ("--sample-rate", 16000)):
            failure = self.run_cli("--xmi", source, *args, "-o", output, check=False)
            self.assertEqual(failure.returncode, 2)
            self.assertNotIn("Traceback", failure.stderr)
            self.assertEqual(output.read_bytes(), before)
        self.assertEqual(self.run_cli("--xmi", source, "--opl", "-o", source, check=False).returncode, 2)
        self.assertEqual(source.read_bytes(), data)

    def test_xmi_midi_variable_lengths_and_running_status(self):
        for ticks, delta, end in ((42, b"\x7e", 6), (43, b"\x81\x01", 3)):
            events = bytes((0x90, 0x3c, 0x64, ticks, 0x2c, 0xff, 0x2f, 0))
            expected = b"\0\x90\x3c\x64" + delta + bytes((0x3c, 0, end, 0xff, 0x2f, 0))
            self.assertEqual(XmiFile(self.xmi_form(events)).saveMIDI(), self.midi_track(expected))

        payload = b"\x01" * 127 + b"\xf7"
        events = bytes.fromhex("c0 05 c0 06 f0 81 00") + payload + bytes.fromhex("c0 07 ff 2f 00")
        midi = bytes.fromhex("00 c0 05 00 06 00 f0 81 00") + payload + bytes.fromhex("00 c0 07 00 ff 2f 00")
        self.assertEqual(XmiFile(self.xmi_form(events)).saveMIDI(), self.midi_track(midi))

    def test_aud_snd1_commands_and_raw_chunk(self):
        chunks = [(14, bytes.fromhex("00 e4 40 f0 81 c8 fa a9 b0 c3")),
                  (3, b"\xc2"), (2, b"\x00\xff")]
        source = self.make_aud(1, 0, 22050, chunks)
        sound = AudFile(source).getSound()
        expected = bytes([126, 125, 125, 126, 117, 125, 200, 250, 255,
                          239, 239, 239, 239, 239, 128, 128, 128, 0, 255])
        self.assertEqual((sound.channels, sound.frequency, sound.format), (1, 22050, FMT_U8))
        self.assertEqual(sound.getBuffer(), expected)
        with wave.open(io.BytesIO(sound.saveWAV()), "rb") as wav:
            self.assertEqual(wav.getsampwidth(), 1)
            self.assertEqual(wav.readframes(100), expected)

    def test_aud_ima_mono_and_stereo(self):
        for channels, chunks, samples in [
            (1, [(4, b"\x11"), (4, b"\xf6")], (2, 4, 15, -9)),
            (2, [(8, b"\x11\x99"), (8, b"\xf6\x00")], (2, -2, 4, -4, 15, -4, -9, -4)),
        ]:
            with self.subTest(channels=channels):
                source = self.make_aud(99, channels + 1, 11025, chunks)
                sound = AudFile(source).getSound()
                self.assertEqual((sound.channels, sound.frequency, sound.format),
                                 (channels, 11025, FMT_S16LE))
                self.assertEqual(sound.getBuffer(), struct.pack(f"<{len(samples)}h", *samples))

    def test_aud_cli_to_wav(self):
        source = self.directory / "sound.aud"
        output = self.directory / "sound.wav"
        cases = (
            (self.make_aud(1, 0, 22050, [(3, b"\x00\x80\xff")]),
             (1, 22050, 1), b"\x00\x80\xff"),
            (self.make_aud(99, 3, 11025, [(8, b"\x11\x99")]),
             (2, 11025, 2), struct.pack("<4h", 2, -2, 4, -4)),
        )
        for data, metadata, pcm in cases:
            with self.subTest(metadata=metadata):
                source.write_bytes(data)
                self.run_cli("--aud", source, "-o", output)
                with wave.open(str(output), "rb") as wav:
                    self.assertEqual((wav.getnchannels(), wav.getframerate(), wav.getsampwidth()),
                                     metadata)
                    self.assertEqual(wav.readframes(100), pcm)
        self.assertEqual(self.run_cli("--aud", source, check=False).returncode, 2)
        overwrite = self.run_cli("--aud", source, "-o", source, check=False)
        self.assertEqual(overwrite.returncode, 2)
        self.assertIn("cannot overwrite", overwrite.stderr)
        self.assertEqual(source.read_bytes(), cases[-1][0])

        archive = self.directory / "audio.pak"
        self.run_cli("--pak", archive, "--add", source)
        archived = f"{archive}:{source.name}"
        packed = archive.read_bytes()
        self.run_cli("--aud", archived, "-o", output)
        self.assertEqual(output.read_bytes(), AudFile(cases[-1][0]).getSound().saveWAV())
        self.assertEqual(self.run_cli("--aud", archived, "-o", archive, check=False).returncode, 2)
        self.assertEqual(archive.read_bytes(), packed)

    def test_aud_buffer_ownership_and_reinitialization(self):
        data = bytearray(self.make_aud(1, 0, 22050, [(2, b"\x00\xff")]))
        aud = AudFile(memoryview(data))
        data[-1] = 0
        sound = aud.getSound()
        with self.assertRaisesRegex(ValueError, "Incomplete AUD"):
            aud.__init__(data[:-1])
        self.assertEqual(aud.getSound().getBuffer(), b"\x00\xff")
        aud.__init__(data)
        self.assertEqual(aud.getSound().getBuffer(), b"\x00\x00")
        del aud
        self.assertEqual(sound.getBuffer(), b"\x00\xff")

    @staticmethod
    def make_voc(pcm, version=0x0114, *, additional_blocks=()):
        header = b"Creative Voice File\x1a" + struct.pack("<HHH", 26, version, 0x1233 - version)
        def data_block(samples):
            return b"\x01" + (len(samples) + 2).to_bytes(3, "little") + b"\xa5\x00" + samples

        return header + b"".join(map(data_block, (pcm, *additional_blocks))) + b"\x00"

    def test_voc_header_versions_and_wrapper(self):
        pcm = b"\x10\x80\xf0"
        for version in (0x0100, 0x010a, 0x0114):
            voc = self.make_voc(pcm, version)
            for prefix in (b"", b"VTLK\x00\x00\x00\x00"):
                with self.subTest(version=hex(version), wrapped=bool(prefix)):
                    self.assertEqual(VocFile(prefix + voc).getSound().getBuffer(), pcm)

    def test_voc_to_wav(self):
        pcm = b"\x00\x40\x80\xc0\xff"
        voc = self.make_voc(pcm)
        sound = VocFile(voc).getSound()
        self.assertEqual(sound.getBuffer(), pcm)
        wav = sound.saveWAV()
        self.assertEqual(wav[:4], b"RIFF")
        self.assertEqual(struct.unpack_from("<I", wav, 4)[0], len(wav) - 8)
        self.assertEqual(struct.unpack_from("<I", wav, 28)[0], 11025)
        self.assertEqual(struct.unpack_from("<I", wav, 40)[0], len(pcm))
        self.assertEqual(wav[44:], pcm + b"\x00")
        with wave.open(io.BytesIO(wav), "rb") as parsed:
            self.assertEqual((parsed.getframerate(), parsed.getnchannels(), parsed.getsampwidth()),
                             (11025, 1, 1))
            self.assertEqual(parsed.readframes(100), pcm)
        source = self.directory / "sample.voc"
        source.write_bytes(voc)
        output = self.directory / "sample.wav"
        self.run_cli("--voc", source, "-o", output)
        self.assertEqual(output.read_bytes(), wav)
        stereo = sound.getResampled(2, 11025, FMT_S16LE, I_LINEAR)
        expected = b"".join(struct.pack("<hh", (value - 128) * 256, (value - 128) * 256)
                            for value in pcm)
        self.assertEqual(stereo.getBuffer(), expected)
        with self.assertRaisesRegex(ValueError, "invalid channel count"):
            sound.getResampled(0, 11025, FMT_S16LE, I_LINEAR)
        self.run_cli("--voc", source, "-o", output,
                     "--resample", "linear", "-c", "2", "-F", "s16le")
        with wave.open(str(output), "rb") as parsed:
            self.assertEqual((parsed.getframerate(), parsed.getnchannels(), parsed.getsampwidth()),
                             (11025, 2, 2))
            self.assertEqual(parsed.readframes(100), expected)

    def test_sound_memoryview_lifetime_and_layout(self):
        pcm = b"\x00\x40\x80\xc0\xff"
        stereo = b"".join(struct.pack("<hh", (x - 128) * 256, (x - 128) * 256) for x in pcm)
        for source, expected, convert in ((pcm, pcm, False), (pcm, stereo, True), (b"", b"", False)):
            sound = VocFile(self.make_voc(source)).getSound()
            if convert:
                sound = sound.getResampled(2, 11025, FMT_S16LE, I_LINEAR)
            view = memoryview(sound)
            self.assertIs(view.obj, sound)
            self.assertTrue(view.readonly)
            self.assertEqual(view.format, "B")
            self.assertEqual(view.shape, (len(expected),))
            self.assertEqual(sound.getBuffer(), expected)
            if expected:
                with self.assertRaises(TypeError):
                    view[0] = 0
            del sound
            self.assertEqual(view.tobytes(), expected)
            view.release()

    def test_wav_large_payload_with_odd_padding(self):
        pcm = bytes(range(256)) * 4096 + b"\xa5"
        sound = VocFile(self.make_voc(pcm)).getSound()
        wav = sound.saveWAV()
        self.assertIs(type(wav), bytes)
        self.assertEqual(len(wav), len(pcm) + 45)
        self.assertEqual(struct.unpack_from("<I", wav, 4)[0], len(wav) - 8)
        self.assertEqual(wav[44:], pcm + b"\0")
        with wave.open(io.BytesIO(wav), "rb") as reader:
            self.assertEqual(reader.readframes(len(pcm)), pcm)

    def test_wav_rebiased_pcm_across_output_blocks(self):
        pcm = bytes(range(256)) * 32 + b"\x00\x80\xff"
        sound = VocFile(self.make_voc(pcm)).getSound()
        s8 = sound.getResampled(1, 11025, FMT_S8, I_LINEAR).saveWAV()
        self.assertEqual(s8[44:], pcm + b"\0")
        for fmt, endian, magic in ((FMT_U16LE, "<", b"RIFF"), (FMT_U16BE, ">", b"RIFX")):
            output = sound.getResampled(1, 11025, fmt, I_LINEAR).saveWAV()
            expected = b"".join(struct.pack(endian + "h", (x - 128) * 256) for x in pcm)
            self.assertEqual(output[:4], magic)
            self.assertEqual(output[44:], expected)

    def test_voc_multiple_pcm_blocks(self):
        blocks = (b"\x00\x40", b"\x80", b"\xc0\xff")
        pcm = b"".join(blocks)
        voc = self.make_voc(blocks[0], additional_blocks=blocks[1:])
        self.assertEqual(VocFile(voc).getSound().getBuffer(), pcm)

        source = self.directory / "multi.voc"
        source.write_bytes(voc)
        output = self.directory / "multi.wav"
        self.run_cli("--voc", source, "-o", output)
        with wave.open(str(output), "rb") as parsed:
            self.assertEqual((parsed.getframerate(), parsed.getnchannels(), parsed.getsampwidth()),
                             (11025, 1, 1))
            self.assertEqual(parsed.readframes(100), pcm)

    def test_voc_silence_duration_in_wav(self):
        # The audio is 11025 Hz, the pause is eight cycles at 22050 Hz.
        first = self.make_voc(b"\x10")
        pause = b"\x03\x03\x00\x00" + struct.pack("<HB", 7, 0xd2)
        tail = self.make_voc(b"\xf0")[26:]
        voc = first[:-1] + pause + tail
        expected = b"\x10" + b"\x80" * 4 + b"\xf0"
        self.assertEqual(VocFile(voc).getSound().getBuffer(), expected)

        source = self.directory / "pause.voc"
        source.write_bytes(voc)
        output = self.directory / "pause.wav"
        self.run_cli("--voc", source, "-o", output)
        with wave.open(str(output), "rb") as parsed:
            self.assertEqual((parsed.getframerate(), parsed.getnchannels(), parsed.getsampwidth()),
                             (11025, 1, 1))
            self.assertEqual(parsed.readframes(100), expected)

    def test_voc_leading_silence_duration_in_wav(self):
        def pause(cycles, time_constant):
            return b"\x03\x03\x00\x00" + struct.pack("<HB", cycles - 1, time_constant)

        voc = self.make_voc(b"\x10\xf0")
        # Five cycles at double the PCM rate round to three; two at the
        # PCM rate remain two. A text block does not end the leading pause.
        metadata = b"\x05\x05\x00\x00take\x00"
        voc = voc[:26] + pause(5, 0xd2) + metadata + pause(2, 0xa5) + voc[26:]
        expected = b"\x80" * 5 + b"\x10\xf0"
        self.assertEqual(VocFile(voc).getSound().getBuffer(), expected)

        source = self.directory / "leading-pause.voc"
        source.write_bytes(voc)
        output = self.directory / "leading-pause.wav"
        self.run_cli("--voc", source, "-o", output)
        with wave.open(str(output), "rb") as parsed:
            self.assertEqual((parsed.getframerate(), parsed.getnchannels(), parsed.getsampwidth()),
                             (11025, 1, 1))
            self.assertEqual(parsed.readframes(100), expected)

    def test_voc_explicit_pcm_formats_in_wav(self):
        def block(code, payload):
            return bytes((code,)) + len(payload).to_bytes(3, "little") + payload

        header = self.make_voc(b"")[:26]
        # One quiet frame at 22050 Hz. Exercise both leading and midstream pauses.
        pause = block(3, struct.pack("<HB", 0, 0xd2))
        for bits, codec, width, quiet, first, last in (
            (8, 0, 1, b"\x80", b"\x10\xf0", b"\x40\xc0"),
            (16, 4, 2, b"\0\0", struct.pack("<hh", -32768, 32767), struct.pack("<hh", 1, -1)),
        ):
            for channels in (1, 2):
                with self.subTest(bits=bits, channels=channels):
                    pcm = struct.pack("<IBBHI", 22050, bits, channels, codec, 0)
                    frame_size = channels * width
                    first_frame, last_frame = first[:frame_size], last[:frame_size]
                    voc = (header + pause + block(9, pcm + first_frame) + pause +
                           block(2, last_frame) + b"\0")
                    expected = quiet * channels + first_frame + quiet * channels + last_frame
                    self.assertEqual(VocFile(voc).getSound().getBuffer(), expected)

                    source = self.directory / "explicit.voc"
                    source.write_bytes(voc)
                    output = self.directory / "explicit.wav"
                    self.run_cli("--voc", source, "-o", output)
                    with wave.open(str(output), "rb") as parsed:
                        self.assertEqual((parsed.getframerate(), parsed.getnchannels(), parsed.getsampwidth()),
                                         (22050, channels, width))
                        self.assertEqual(parsed.readframes(100), expected)

    def test_voc_extended_stereo_in_wav(self):
        pcm = b"\x10\xf0\x40\xc0"
        voc = self.make_voc(pcm)
        # The extension overrides the ordinary block's 11025 Hz mono header.
        extension = b"\x08\x04\x00\x00" + struct.pack("<HBB", 0xe700, 0, 1)
        voc = voc[:26] + extension + voc[26:]
        self.assertEqual(VocFile(voc).getSound().getBuffer(), pcm)

        source = self.directory / "extended.voc"
        source.write_bytes(voc)
        output = self.directory / "extended.wav"
        self.run_cli("--voc", source, "-o", output)
        with wave.open(str(output), "rb") as parsed:
            self.assertEqual((parsed.getframerate(), parsed.getnchannels(), parsed.getsampwidth()),
                             (20000, 2, 1))
            self.assertEqual(parsed.readframes(100), pcm)

    def test_voc_interrupted_copy(self):
        complete = self.make_voc(b"\x00\x40\x80\xc0\xff")
        shortened = complete[:-3]  # The copy stopped in the final PCM block.
        with self.assertRaisesRegex(ValueError, "Incomplete VOC PCM data"):
            VocFile(shortened).getSound()

        source = self.directory / "interrupted.voc"
        source.write_bytes(shortened)
        output = self.directory / "interrupted.wav"
        result = self.run_cli("--voc", source, "-o", output, check=False)
        self.assertEqual(result.returncode, 2)
        self.assertIn("Incomplete VOC PCM data", result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        self.assertFalse(output.exists())

        output.write_bytes(b"existing recording")
        result = self.run_cli("--voc", source, "-o", output, check=False)
        self.assertEqual(result.returncode, 2)
        self.assertEqual(output.read_bytes(), b"existing recording")

    def test_voc_buffer_lifetime_for_deferred_audio(self):
        pcm = bytes(range(256)) * 4
        immutable = self.make_voc(pcm)
        from_bytes = VocFile(immutable)
        mutable = bytearray(immutable)
        del immutable
        view = memoryview(mutable).toreadonly()
        from_readonly_view = VocFile(view)
        view.release()

        # The read-only view did not make its exporter immutable.
        mutable[:] = b"\x00" * len(mutable)
        mutable.extend(b"more")
        expected = from_bytes.getSound().getBuffer()
        self.assertEqual(expected, pcm)
        self.assertEqual(from_readonly_view.getSound().getBuffer(), pcm)
        self.assertEqual(from_bytes.getSound().getBuffer(), pcm)

    def test_voc_reinitialization(self):
        original_pcm = bytes((0, 64, 128, 192, 255))
        original = bytearray(self.make_voc(original_pcm))
        voc = VocFile(original)
        original.clear()  # The decoder owns the data needed for deferred reads.
        old_sound = voc.getSound()
        self.assertEqual(old_sound.getBuffer(), original_pcm)

        replacement_pcm = bytes((255, 128, 0))
        replacement = bytearray(self.make_voc(replacement_pcm))
        voc.__init__(replacement)
        replacement.clear()

        unsupported = bytearray(self.make_voc(original_pcm, version=0x0115))
        with self.assertRaisesRegex(Exception, "Unknown version"):
            voc.__init__(unsupported)
        unsupported.clear()
        self.assertEqual(voc.getSound().getBuffer(), replacement_pcm)
        self.assertEqual(old_sound.getBuffer(), original_pcm)

    def test_emc_cli_roundtrip(self):
        source = self.directory / "example.txt"
        source.write_bytes(b"[Team]\n[Normal]\npush 42\npushWord 4660\ngoto done\n"
                           b"push 7\ndone:\npopret (Return)\n")
        encoded = self.directory / "example.emc"
        listing = self.directory / "listing.txt"
        reencoded = self.directory / "roundtrip.emc"
        self.run_cli("--emc", source, "--assemble", "-o", encoded)
        self.assertTrue(encoded.read_bytes().startswith(b"FORM"))
        self.run_cli("--emc", encoded, "--disassemble", "-o", listing)
        text = listing.read_text()
        self.assertTrue(text.startswith("[Team]"))
        self.assertRegex(text, r"push\s+42\b")
        self.assertRegex(text, r"pushWord\s+4660\b")
        self.assertRegex(text, r"goto\s+l5\b")
        self.assertIn("\nl5:\n", text)
        self.assertRegex(text, r"popret\s+\(Return\)")
        self.run_cli("--emc", listing, "--assemble", "-o", reencoded)
        self.assertEqual(reencoded.read_bytes(), encoded.read_bytes())

    def test_emc_build_and_unit_cli_roundtrip(self):
        for kind, section in (("Build", "Concrete"), ("Unit", "Carryall")):
            with self.subTest(kind=kind):
                source = self.directory / f"{kind}.txt"
                source.write_bytes(f"[{kind}]\n[{section}]\npush 42\npopret (Return)\n".encode("ascii"))
                encoded = self.directory / f"{kind}.emc"
                listing = self.directory / f"{kind}.out"
                reencoded = self.directory / f"{kind}-roundtrip.emc"
                self.run_cli("--emc", source, "--assemble", "-o", encoded)
                self.run_cli("--emc", encoded, "--disassemble", "-o", listing)
                self.assertTrue(listing.read_text().startswith(f"[{kind}]\n"))
                self.assertIn(f"[{section}]\n", listing.read_text())
                self.run_cli("--emc", listing, "--assemble", "-o", reencoded)
                self.assertEqual(reencoded.read_bytes(), encoded.read_bytes())

    def test_emc_binary_is_independent_of_source_line_endings(self):
        source = self.directory / "line-endings.txt"
        output = self.directory / "line-endings.emc"
        script = b"[Unit]\n[Carryall]\npush 42\npopret (Return)\n"
        results = []
        for ending in (b"\n", b"\r\n"):
            source.write_bytes(script.replace(b"\n", ending))
            self.run_cli("--emc", source, "--assemble", "-o", output)
            results.append(output.read_bytes())
        self.assertTrue(results[0].startswith(b"FORM"))
        self.assertEqual(results[0], results[1])

    def test_emc_reinitialization(self):
        source = bytearray(b"[Team]\n[Normal]\npush 42\npopret (Return)\n")
        script = EmcFile(source, "a")
        source.clear()
        encoded = script.get()
        self.assertEqual((script.mode, script.type), ("a", "TEAM"))

        replacement = bytearray(encoded)
        script.__init__(replacement, "d")
        replacement.clear()
        listing = script.get()
        self.assertIn(b"[Team]", listing)
        self.assertEqual((script.mode, script.type), ("d", "TEAM"))
        self.assertTrue(encoded.startswith(b"FORM"))

        rejected = bytearray(listing)
        with self.assertRaisesRegex(ValueError, "expected mode"):
            script.__init__(rejected, "x")
        rejected.clear()
        self.assertEqual((script.mode, script.type, script.get()), ("d", "TEAM", listing))
        script.__init__(listing, "a")
        self.assertEqual(script.get(), encoded)

    def test_decoded_string_is_text(self):
        # One compressed string containing the game's escape for ü.
        strings = StringFile(b"\x04\x00\x06\x00\x1b\x02")
        self.assertEqual(strings.getString(0), "ü")

    def test_stringfile_packed_offsets_and_escape_sequences(self):
        first = b"A\x80\x1b\x02\x0d\x1f"
        last = b"B\x90\x1b\x62\x00"
        header_size = 8
        first_end = header_size + len(first)
        raw = struct.pack("<4H", header_size, first_end, first_end, first_end + len(last))
        strings = StringFile(raw + first + last)
        self.assertEqual(strings.size, 3)
        self.assertEqual(strings.getString(0), "A tü\n.")
        self.assertEqual(strings.getString(1), "")
        self.assertEqual(strings.getString(2), "Bthß")

    def test_stringfile_all_compressed_pairs(self):
        tokens = bytes(range(0x80, 0x100))
        packed = struct.pack("<2H", 4, 4 + len(tokens)) + tokens
        # Golden output from the previous decoder for every pair token.
        expected = (" t a s i o   w be erenesedeaelem"
                    "tht titetotrtatsanaratalaca asay"
                    "inisiticilioieirn ndntngnensnino"
                    "onoro ouofomosows stsesps.siscsa"
                    "rer rorirardrurrl lllalelilelold"
                    "hehihah hohthrhucectcocackchclcr"
                    "d dedidud,d.dodaunusurucutuluaui"
                    "plpepopiprpaptppmemamomimpm mbmm")
        self.assertEqual(StringFile(packed).getString(0), expected)

    def test_stringfile_escape_can_cross_input_block(self):
        first = b"x" * 255 + b"\x1b\x05" + b"\x90" * 259 + b"\x0d"
        second = b"next\x00"
        raw = struct.pack("<3H", 6, 6 + len(first), 6 + len(first) + len(second))
        strings = StringFile(raw + first + second)
        self.assertEqual(strings.size, 2)
        self.assertEqual(strings.getString(0), "x" * 255 + "\xe4" + "th" * 259 + "\n")
        self.assertEqual(strings.getString(1), "next")

    def test_stringfile_uncompressed_across_blocks(self):
        # Split the first string and a separator run across two read boundaries.
        first, last = b"A" * 4097, b"LAST"
        raw = b"\x02" + first + b"\0\x80" * 2049 + last
        strings = StringFile(raw)
        self.assertEqual(strings.size, 3)
        self.assertEqual(strings.getString(0), first.decode("ascii"))
        self.assertEqual(strings.getString(1), "LAST")
        self.assertEqual(strings.getString(2), "")

    def test_stringfile_input_exporters_are_not_retained(self):
        packed = struct.pack("<3H", 6, 9, 11) + b"A\x1b\x02B\x00"
        original_references = sys.getrefcount(packed)
        from_bytes = StringFile(packed)
        self.assertEqual(sys.getrefcount(packed), original_references)
        mutable = bytearray(packed)
        with memoryview(mutable).toreadonly() as view:
            from_view = StringFile(view)
        mutable.clear()
        for decoder in (from_bytes, from_view):
            self.assertEqual(decoder.size, 2)
            self.assertEqual(decoder.getString(0), "Aü")
            self.assertEqual(decoder.getString(1), "B")

    def test_string_reinitialization_and_cli(self):
        original = bytearray(b"\x04\x00\x06\x00\x1b\x02")
        strings = StringFile(original)
        original.clear()
        self.assertEqual(strings.getString(0), "ü")

        replacement = bytearray(b"\x02Ready\x00Set\x00Go\x00")
        source = self.directory / "messages.eng"
        source.write_bytes(replacement)
        strings.__init__(replacement)
        replacement.clear()
        self.assertEqual(strings.size, 4)
        self.assertEqual(strings.getMissionString(0, MISSION_DESCRIPTION), "Ready")
        self.assertEqual(strings.getString(2), "Go")

        with self.assertRaises(TypeError):
            strings.__init__("not bytes")
        self.assertEqual(strings.getString(0), "Ready")
        with self.assertRaises(IndexError):
            strings.getString(4)
        self.assertEqual(self.run_cli("--string", source, "-i", "2").stdout.strip(), "Go")

    def test_string_cli_index_errors(self):
        source = self.directory / "briefing.eng"
        source.write_bytes(b"\x02Ready\x00Set\x00Go\x00")
        self.assertEqual(self.run_cli("--string", source, "-i", 0,
                                      "-t", "description").stdout.strip(), "Ready")
        for args in (("-i", -1), ("-i", 65536), ("-i", 4),
                     ("-i", 1, "-t", "description")):
            with self.subTest(args=args):
                result = self.run_cli("--string", source, *args, check=False)
                self.assertEqual(result.returncode, 2)
                self.assertIn("StringFile index out of range", result.stderr)
                self.assertNotIn("Traceback", result.stderr)
                self.assertEqual(result.stdout, "")


if __name__ == "__main__":
    if len(sys.argv) > 1 and not sys.argv[1].startswith("-"):
        CLI = Path(sys.argv.pop(1)).resolve()
    unittest.main()
