#!/usr/bin/env python3

import sys
from optparse import OptionGroup, OptionParser
from pyeastwood import *
from pyeastwood import __version__
from os.path import basename, exists, join, samefile, splitdrive
from os import makedirs

def openFile(filename):
    # Existing files take precedence over the archive:member syntax. Split
    # on the last colon so the archive path may itself contain a colon.
    if exists(filename) or ":" not in splitdrive(filename)[1]:
        return open(filename, "rb")
    archive, member = filename.rsplit(":", 1)
    if not exists(archive):
        return open(filename, "rb")
    stream = PakFile(archive, read_only=True)
    stream.open(member)
    return stream


def source_path(filename, source):
    if isinstance(source, PakFile):
        return filename.rsplit(":", 1)[0]
    return filename


def same_existing_file(left, right):
    try:
        return samefile(left, right)
    except FileNotFoundError:
        return False


class SubOptionParser(OptionParser):
    def __init__(self, *args, **kwargs):
        usage = "usage: %prog [options]"
        OptionParser.__init__(self, usage, *args, **kwargs)
        self.add_option("-o", "--output", dest="output", help="save to OUTPUT")

    def process(self):
        self.options, self.args = self.parse_args(self.command_args or ["--help"])

    def postProcess(self):
        pass

class SoundOptionParser(SubOptionParser):
    def __init__(self, *args, **kwargs):
        SubOptionParser.__init__(self, *args, **kwargs)
        resample = OptionGroup(self, "Resampling options")
        resample.add_option("--resample", dest="resample", help="Resample sound " \
                "using either 'linear', 'zero_order_hold', 'sinc_fastest', 'sinc_medium_quality', or 'sinc_best_quality'")
        resample.add_option("-f", "--frequency", type="int", dest="frequency", help="Resample to FREQUENCY hz");
        resample.add_option("-c", "--channels", type="int", dest="channels", help="Resample to CHANNELS channels")
        resample.add_option("-F", "--format", dest="format", help="Resample to FORMAT format, " \
                "either u8, s16be or s16le")
        self.add_option_group(resample)
        self.sound = None

    def postProcess(self):
        SubOptionParser.postProcess(self)
        if self.sound and self.options.output:
            if self.options.resample:
                if self.options.channels:
                    channels = self.options.channels
                else:
                    channels = self.sound.channels
                if self.options.frequency:
                    frequency = self.options.frequency
                else:
                    frequency = self.sound.frequency
                format = self.sound.format
                if self.options.format:
                   if self.options.format == "u8":
                       format = FMT_U8
                   elif self.options.format == "s16be":
                       format = FMT_S16BE
                   elif self.options.format == "s16le":
                       format = FMT_S16LE
                   else:
                       self.error("Unsupported format: %s" % self.options.format)
                interpolator = None
                if self.options.resample == "linear":
                    interpolator = I_LINEAR
                elif self.options.resample == "zero_order_hold":
                    interpolator = I_ZERO_ORDER_HOLD
                elif self.options.resample == "sinc_fastest":
                    interpolator = I_SINC_FASTEST
                elif self.options.resample == "sinc_medium_quality":
                    interpolator = I_SINC_MEDIUM_QUALITY
                elif self.options.resample == "sinc_best_quality":
                    interpolator = I_SINC_BEST_QUALITY
                else:
                    self.error("Invalid resampler: %s" % self.options.resample)
                self.sound = self.sound.getResampled(channels, frequency, format, interpolator)
            out = open(self.options.output, "wb")
            out.write(self.sound.saveWAV())
            out.close()

class SurfaceOptionParser(SubOptionParser):
    scalers = {"2x": Scale2X, "2x3": Scale2X3, "2x4": Scale2X4,
               "3x": Scale3X, "4x": Scale4X, "mmpx": Mmpx2X,
               "super-xbr": SuperXbr2X, "hq4x": Hq4X}

    def selected_scaler(self):
        name = self.options.scale
        if not name:
            return None
        if name not in self.scalers:
            self.error("Invalid scaler: %s" % name)
        return self.scalers[name]

    def __init__(self, *args, **kwargs):
        SubOptionParser.__init__(self, *args, **kwargs)
        self.add_option("-p", "--pal", help="PAL", dest="palfile")
        self.add_option("--scale", dest="scale",
                        help="Scale graphics using: " + ", ".join(self.scalers))
        self.palette = None
        self.surface = None

    def process(self):
        SubOptionParser.process(self)
        self.load_palette()

    def load_palette(self):
        if self.options.palfile:
            f = openFile(self.options.palfile)
            self.palette = PalFile(f.read()).getPalette()
            f.close()
        elif self.palette == None:
            self.error("A palette is required")

    def postProcess(self):
        SubOptionParser.postProcess(self)
        if self.surface and self.options.output:
            scaler = self.selected_scaler()
            if scaler is not None:
                self.surface = self.surface.getScaled(scaler)
            out = open(self.options.output, "wb")
            out.write(self.surface.saveBMP())
            out.close()

class PakOptionParser(SubOptionParser):
    def __init__(self, *args, **kwargs):
        SubOptionParser.__init__(self, *args, **kwargs)
        self.add_option("--pak", help="PAK", dest="pakfile")
        self.add_option("-l", "--list", action="store_true", dest="listfiles",
                help="list files", default=False)
        self.add_option("-x", "--extract", dest="extract",
                help="extract file")
        self.add_option("-X", "--extract-all", dest="extractAll", help="extract all files to EXTRACTALL")
        self.add_option("-a", "--add", dest="addfile",
                help="add file")

    def process(self):
        SubOptionParser.process(self)
        
        archive = self.options.pakfile
        if not archive:
            self.error("a PAK file is required")
        if self.options.addfile:
            source = self.options.addfile
            if same_existing_file(archive, source):
                self.error("cannot add a PAK archive to itself")
            # Confirm the input is readable before creating or modifying the archive.
            with open(source, "rb") as infile:
                contents = infile.read()
            pak = PakFile(archive, create=not exists(archive))
            pak.open(basename(source), "w")
            try:
                pak.write(contents)
            finally:
                pak.close()
            return

        if self.options.extract:
            output = self.options.output
            if not output:
                self.error("--extract requires --output")
            if same_existing_file(archive, output):
                self.error("cannot overwrite the source PAK archive")
            pak = PakFile(archive, read_only=True)
            pak.open(self.options.extract)
            try:
                contents = pak.read()
            finally:
                pak.close()
            with open(output, "wb") as outfile:
                outfile.write(contents)
        elif self.options.extractAll:
            pak = PakFile(archive, read_only=True)
            makedirs(self.options.extractAll, exist_ok=True)
            for f in pak.listfiles():
                if f in ("", ".", "..") or "/" in f or "\\" in f:
                    self.error("invalid archive entry name: %r" % f)
                pak.open(f)
                try:
                    contents = pak.read()
                finally:
                    pak.close()
                with open(join(self.options.extractAll, f), "xb") as outfile:
                    outfile.write(contents)
        elif self.options.listfiles:
            for f in PakFile(archive, read_only=True).listfiles():
                print(f)

class MapOptionParser(SubOptionParser):
    def __init__(self, *args, **kwargs):
        SubOptionParser.__init__(self, *args, **kwargs)
        self.remove_option("-o")
        self.add_option("--map", help="MAP", dest="mapfile")
        self.add_option("-i", "--index", type="int", dest="index", default=None,
                help="get tile map row")
        self.add_option("-n", action="store_true", default=False,
                dest="size", help="get number of tile maps")


    def process(self):
        SubOptionParser.process(self)
        
        if not self.options.mapfile:
            self.error("a MAP file is required")
        f = openFile(self.options.mapfile)
        try:
            tilemap = MapFile(f.read())
        finally:
            f.close()

        if self.options.size:
            print(len(tilemap))
        if self.options.index is not None:
            try:
                print(tilemap[self.options.index])
            except IndexError:
                self.error("tile map index out of range")

class CpsOptionParser(SurfaceOptionParser):
    def __init__(self, *args, **kwargs):
        SurfaceOptionParser.__init__(self, *args, **kwargs)
        self.add_option("--cps", help="CPS", dest="cpsfile")
        self.palette = False

    def process(self):
        SurfaceOptionParser.process(self)

        if not self.options.cpsfile:
            self.error("a CPS file is required")
        source = openFile(self.options.cpsfile)
        try:
            data = source.read()
        finally:
            source.close()

        cps = CpsFile(data, self.palette) if self.palette else CpsFile(data)
        self.surface = cps.getSurface()

class PcxOptionParser(SurfaceOptionParser):
    def __init__(self):
        super().__init__()
        self.remove_option("--pal")
        self.add_option("--pcx", dest="pcxfile", metavar="FILE", help="open an indexed 8-bit PCX")

    def process(self):
        # PCX supplies its own palette; do not invoke the external PAL loader.
        SubOptionParser.process(self)
        if not self.options.pcxfile or self.args:
            self.error("specify one PCX source file")
        if not self.options.output:
            self.error("PCX conversion requires --output")

        source = openFile(self.options.pcxfile)
        try:
            if same_existing_file(source_path(self.options.pcxfile, source), self.options.output):
                self.error("cannot overwrite the source PCX file or archive")
            self.surface = PcxFile(source.read()).getSurface()
        finally:
            source.close()


class IcnOptionParser(SurfaceOptionParser):
    def __init__(self, *args, **kwargs):
        SurfaceOptionParser.__init__(self, *args, **kwargs)
        self.add_option("--icn", help="ICN", dest="icnfile")
        self.add_option("-m", "--map", help="Tile map", dest="mapfile")
        self.add_option("-i", "--index", type="int", dest="index", default=None,
                help="get surface at INDEX")
        self.add_option("-t", "--tiles", type="int", dest="tiles", default=None,
                help="Get tiled surface from map index TILES")
        self.add_option("-f", "--framebyframe", action="store_true", default=False,
                help="Create all frames to use for animation", dest="framebyframe")
        self.add_option("-n", action="store_true", default=False,
                dest="size", help="get number of pictures")

    def process(self):
        SubOptionParser.process(self)

        if not self.options.icnfile:
            self.error("an ICN file is required")

        if self.options.size:
            f = openFile(self.options.icnfile)
            try:
                print(IcnFile(f.read()).size)
            finally:
                f.close()
            return

        if self.options.index is None and self.options.tiles is None:
            self.error("An index, tile set or -n argument is required")
        if self.options.tiles is not None and not self.options.mapfile:
            self.error("Tile map (--map) is required")

        self.load_palette()
        if self.options.mapfile:
            f = openFile(self.options.mapfile)
            try:
                tilemap = MapFile(f.read())
            finally:
                f.close()
        else:
            tilemap = None

        f = openFile(self.options.icnfile)
        try:
            data = f.read()
        finally:
            f.close()

        icn = IcnFile(data, self.palette, tilemap) if tilemap is not None else IcnFile(data, self.palette)
        if self.options.index is not None:
            self.surface = icn.getSurface(self.options.index)
        else:
            self.surface = icn.getTiles(self.options.tiles, self.options.framebyframe)

class ShpOptionParser(SurfaceOptionParser):
    def __init__(self, *args, **kwargs):
        SurfaceOptionParser.__init__(self, *args, **kwargs)
        self.add_option("--shp", help="SHP", dest="shpfile")
        self.add_option("-i", "--index", type="int", dest="index", default=None,
                help="get surface at INDEX")
        self.add_option("--size", help="Size in format pictures WxH", dest="shpsize")
        self.add_option("--tiles", dest="tiles", default=None,
                help="What tiles to use, a list of indexes in the form n,n,...,n")
        self.add_option("-n", action="store_true", default=False,
                dest="size", help="get number of pictures")

    def process(self):
        SurfaceOptionParser.process(self)

        if not (self.options.index != None or (self.options.shpsize and self.options.tiles != None) or self.options.size):
            self.error("An index, size & tiles list or -n argument is required")

        f = openFile(self.options.shpfile)
        shp = ShpFile(f.read(), self.palette)
        f.close()

        if self.options.size:
            print(shp.size)
        elif self.options.index != None:
            self.surface = shp.getSurface(self.options.index)
        elif self.options.shpsize and self.options.tiles != None:
            w, h = (int(value) for value in self.options.shpsize.split("x"))
            tiles = tuple(int(value) for value in self.options.tiles.split(","))
            self.surface = shp.getSurfaceArray(w, h, tiles)

class WsaOptionParser(SurfaceOptionParser):
    def __init__(self, *args, **kwargs):
        SurfaceOptionParser.__init__(self, *args, **kwargs)
        self.add_option("-W", "--wsa", help="WSA", dest="wsafile")
        self.add_option("-i", "--index", type="int", dest="index", default=None,
                help="get surface at INDEX")
        self.add_option("--all", dest="all",
                help="Save all frames to several files in format ALL-n.bmp")
        self.add_option("-c", "--continue", dest="cont", action="append",
                help="Continue animation starting from last frame of previous animation")
        self.add_option("-n", action="store_true", default=False,
                dest="size", help="get number of frames")

    def process(self):
        SurfaceOptionParser.process(self)

        if not (self.options.index != None or self.options.all or self.options.size):
            self.error("An index, --all or -n argument is required")

        files = [self.options.wsafile, *(self.options.cont or [])]

        def read_animation(filename, first_frame=None):
            stream = openFile(filename)
            try:
                data = stream.read()
            finally:
                stream.close()
            if first_frame is None:
                return WsaFile(data, self.palette)
            return WsaFile(data, self.palette, first_frame)

        if self.options.size:
            print(sum(read_animation(filename).size for filename in files))
            return

        index = self.options.index
        if index is not None and index < 0:
            index += sum(read_animation(filename).size for filename in files)
            if index < 0:
                self.error("WSA frame index out of range")

        scaler = self.selected_scaler() if index is None else None

        first_frame = None
        frame_number = 0
        for position, filename in enumerate(files):
            animation = read_animation(filename, first_frame)
            if index is not None:
                if index < animation.size:
                    self.surface = animation.getSurface(index)
                    return
                index -= animation.size
            else:
                for frame in range(animation.size):
                    surface = animation.getSurface(frame)
                    if scaler is not None:
                        surface = surface.getScaled(scaler)
                    with open("%s-%.2d.bmp" % (self.options.all, frame_number), "wb") as output:
                        output.write(surface.saveBMP())
                    frame_number += 1

            if position + 1 < len(files):
                first_frame = animation.getSurface(animation.size - 1)

        if index is not None:
            self.error("WSA frame index out of range")


class EmcOptionParser(SubOptionParser):
    def __init__(self, *args, **kwargs):
        SubOptionParser.__init__(self, *args, **kwargs)
        self.add_option("--emc", help="EMC", dest="emcfile")
        self.add_option("--assemble", action="store_true", default=False, dest="assemble")
        self.add_option("--disassemble", action="store_true", default=False, dest="disassemble")


    def process(self):
        SubOptionParser.process(self)

        if self.options.assemble == self.options.disassemble:
            self.error("specify exactly one of --assemble and --disassemble")
        if not self.options.output:
            self.error("EMC conversion requires --output")
        f = openFile(self.options.emcfile)
        emc = None
        if self.options.assemble:
            emc = EmcFile(f.read(), 'a')
        elif self.options.disassemble:
            emc = EmcFile(f.read(), 'd')
        else:
            self.error("need to specify either --assemble or --disassemble")
        f.close()
        out = open(self.options.output, "wb")
        out.write(emc.get())
        out.close()

class StringOptionParser(SubOptionParser):
    def __init__(self, *args, **kwargs):
        SubOptionParser.__init__(self, *args, **kwargs)
        self.add_option("--string", help="String", dest="stringfile")
        self.add_option("-i", "--index", type="int", dest="index", default=None,
                help="get string at INDEX")
        self.add_option("-t", "--type", dest="type",
                help="get mission string of specific type, either 'advice', 'description', 'lose' or 'win'")
        self.add_option("-n", action="store_true", default=False,
                dest="size", help="get number of strings")

    def process(self):
        SubOptionParser.process(self)

        if not self.options.stringfile:
            self.error("a string file is required")
        source = openFile(self.options.stringfile)
        try:
            data = source.read()
        finally:
            source.close()
        strings = StringFile(data)

        if self.options.size:
            print(strings.size)
            return

        index = self.options.index
        if index is None:
            return
        if not 0 <= index <= 0xffff:
            self.error("StringFile index out of range")

        try:
            if self.options.type:
                mission_types = {
                    "advice": MISSION_ADVICE, "description": MISSION_DESCRIPTION,
                    "lose": MISSION_LOSE, "win": MISSION_WIN,
                }
                mission_type = mission_types.get(self.options.type)
                if mission_type is None:
                    self.error("Invalid mission type: %s" % self.options.type)
                text = strings.getMissionString(index, mission_type)
            else:
                text = strings.getString(index)
        except IndexError as error:
            self.error(str(error))
        print(text)

class ArchiveReadOptionParser(SubOptionParser):
    def __init__(self, mode, archive_type):
        super().__init__()
        self.remove_option("--output")
        self.archive_type = archive_type
        self.add_option(mode, dest="archive", metavar="FILE", help="open a read-only archive")
        self.add_option("-l", "--list", action="store_true", help="list member names")
        self.add_option("--read", dest="member", metavar="MEMBER",
                        help="write one member to stdout as bytes")

    def process(self):
        super().process()
        if not self.options.archive or self.args:
            self.error("specify one archive file")
        if bool(self.options.list) == (self.options.member is not None):
            self.error("specify exactly one of --list and --read MEMBER")
        archive = self.archive_type(self.options.archive)
        if self.options.list:
            for name in archive.names():
                print(name)
            return
        try:
            data = archive.read(self.options.member)
        except KeyError:
            self.error("archive member not found: %r" % self.options.member)
        sys.stdout.buffer.write(data)


class SoundFileOptionParser(SoundOptionParser):
    def __init__(self, mode, decoder, *args, require_output=False, **kwargs):
        super().__init__(*args, **kwargs)
        self.add_option(mode, dest="soundfile", metavar="FILE", help="audio source file")
        self.decoder = decoder
        self.require_output = require_output

    def process(self):
        super().process()
        if not self.options.soundfile or self.args:
            self.error("specify one audio source file")
        if self.require_output and not self.options.output:
            self.error("AUD conversion requires --output")

        source = openFile(self.options.soundfile)
        try:
            if self.options.output and same_existing_file(
                    source_path(self.options.soundfile, source), self.options.output):
                self.error("cannot overwrite the source audio file or archive")
            self.sound = self.decoder(source.read()).getSound()
        finally:
            source.close()


class VocOptionParser(SoundFileOptionParser):
    def __init__(self, *args, **kwargs):
        super().__init__("--voc", VocFile, *args, **kwargs)


class AudOptionParser(SoundFileOptionParser):
    def __init__(self, *args, **kwargs):
        super().__init__("--aud", AudFile, *args, require_output=True, **kwargs)


class XmiOptionParser(SubOptionParser):
    def __init__(self):
        super().__init__()
        self.add_option("--xmi", dest="xmifile", metavar="FILE", help="open an XMI file")
        self.add_option("-n", "--count", action="store_true", help="print the number of tracks")
        self.add_option("-i", "--index", type="int", help="select a zero-based track (default: 0)")

        self.add_option("--opl", action="store_true", help="render through OPL2 to mono PCM16 WAV")
        self.add_option("--sample-rate", type="int", metavar="HZ", help="OPL2 rate in Hz (default 44100)")
        self.add_option("--max-duration", type="int", metavar="SECONDS", help="OPL2 duration limit (1 to 300 seconds)")
        self.add_option("--ibk", metavar="FILE", help="load an IBK program bank")
        self.add_option("--drum-ibk", metavar="FILE", help="load an IBK bank by percussion note")
        self.add_option("--opl-metadata", action="store_true",
                        help="apply IBK/SBI transposition and fixed drum pitches")
        self.add_option("--opl-rhythm", action="store_true",
                        help="enable OPL2 rhythm mode for tagged drums (implies --opl-metadata)")
        self.add_option("--drum-sbi", action="append", nargs=2, metavar="NOTE FILE",
                        help="override a percussion note with an SBI instrument (repeatable)")
        self.add_option("--sbi", action="append", nargs=2, metavar="PROGRAM FILE",
                        help="override a program with an SBI instrument (repeatable)")
        self.add_option("--adl", action="append", nargs=3, metavar="PROGRAM INSTRUMENT FILE",
                        help="override a program with a Westwood ADL instrument (repeatable)")
        self.add_option("--adl-entries", type="int", metavar="N",
                        help="ADL pointer table size (150, 250 or 500, default 250)")

    def read_instruments(self, filename, size):
        source = openFile(filename)
        try:
            if same_existing_file(source_path(filename, source), self.options.output):
                self.error("cannot overwrite an instrument file or archive")
            return source.read(size)
        finally:
            source.close()

    def opl_patches(self):
        metadata = bool(self.options.opl_metadata or self.options.opl_rhythm)

        def bank(filename):
            # One extra byte detects oversized files without reading them all.
            if filename is None:
                return {}
            return XmiFile.readOplIbk(self.read_instruments(filename, 3205), metadata=metadata)

        programs = bank(self.options.ibk)
        percussion = bank(self.options.drum_ibk)
        entries = self.options.adl_entries if self.options.adl_entries is not None else 250
        for program, filename in self.options.sbi or ():
            programs[int(program)] = XmiFile.readOplSbi(self.read_instruments(filename, 53), metadata=metadata)
        for note, filename in self.options.drum_sbi or ():
            percussion[int(note)] = XmiFile.readOplSbi(self.read_instruments(filename, 53), metadata=metadata)
        for program, instrument, filename in self.options.adl or ():
            # Maximum primary index size + 16-bit relative offset + register bytes.
            data = self.read_instruments(filename, 500 + 65535 + 11)
            programs[int(program)] = XmiFile.readOplAdl(data, int(instrument), entries)
        return programs, percussion

    def process(self):
        super().process()
        if not self.options.xmifile or self.args:
            self.error("specify one XMI source file")
        if self.options.count and (self.options.output or self.options.index is not None or self.options.opl):
            self.error("--count cannot be combined with --index, --output or --opl")
        if not self.options.opl and any(value is not None for value in (
                self.options.sample_rate, self.options.max_duration, self.options.ibk,
                self.options.drum_ibk, self.options.sbi, self.options.adl, self.options.adl_entries,
                self.options.opl_metadata, self.options.opl_rhythm, self.options.drum_sbi)):
            self.error("sample rate, duration and instrument options require --opl")
        if self.options.adl_entries is not None and not self.options.adl:
            self.error("--adl-entries requires --adl")
        if not self.options.count and not self.options.output:
            self.error("XMI conversion requires --output")

        source = openFile(self.options.xmifile)
        try:
            if self.options.output and same_existing_file(
                    source_path(self.options.xmifile, source), self.options.output):
                self.error("cannot overwrite the source XMI file or archive")
            xmi = XmiFile(source.read())
        finally:
            source.close()

        if self.options.count:
            print(len(xmi))
            return
        index = 0 if self.options.index is None else self.options.index
        try:
            if self.options.opl:
                rate = 44100 if self.options.sample_rate is None else self.options.sample_rate
                limit = 300 if self.options.max_duration is None else self.options.max_duration
                programs, percussion = self.opl_patches()
                data = xmi.renderOpl(index, rate, limit, programs=programs, percussion=percussion,
                                     rhythmMode=bool(self.options.opl_rhythm))
            else:
                data = xmi.saveMIDI(index)
        except (IndexError, OverflowError) as error:
            self.error(str(error))

        # Finish validation and rendering before opening an existing output.
        if self.options.opl:
            import wave
            if sys.byteorder == "big":
                # wave accepts native-endian samples. renderOpl returns PCM16LE.
                from array import array
                data = array("h", data)
                data.byteswap()
            with wave.open(self.options.output, "wb") as output:
                output.setnchannels(1)
                output.setsampwidth(2)
                output.setframerate(rate)
                output.writeframes(data)
        else:
            with open(self.options.output, "wb") as output:
                output.write(data)


def main(argv=None):
    argv = sys.argv if argv is None else argv
    usage = "usage: %prog [options] arg"
    palette = None
    surface = None

    parser = OptionParser(usage, version="%prog " + __version__)

    parser.add_option("--pak", dest="pak", action="store_true", default=False,
            help="Options for PAK files")
    parser.add_option("--iso", action="store_true", help="List or read ISO 9660 members")
    parser.add_option("--isz", action="store_true", help="List or read InstallShield 3 archive members")
    parser.add_option("--pcx", action="store_true", help="Convert an indexed PCX file to BMP")
    parser.add_option("--cps", dest="cps", action="store_true", default=False,
            help="Options for CPS files")
    parser.add_option("--map", dest="map", action="store_true", default=False,
            help="Options for MAP files")
    parser.add_option("--icn", dest="icn", action="store_true", default=False,
            help="Options for ICN files")
    parser.add_option("--shp", dest="shp", action="store_true", default=False,
            help="Options for SHP files")
    parser.add_option("--wsa", dest="wsa", action="store_true", default=False,
            help="Options for WSA files")
    parser.add_option("--emc", dest="emc", action="store_true", default=False,
            help="Options for EMC files")
    parser.add_option("--string", dest="string", action="store_true", default=False,
            help="Options for string files")
    parser.add_option("--xmi", action="store_true", help="Count XMI tracks or export one as MIDI or OPL2 WAV")
    parser.add_option("--aud", action="store_true", help="Convert a Westwood AUD file to WAV")
    parser.add_option("--voc", dest="voc", action="store_true", default=False,
            help="Options for VOC files")

    if len(argv) == 1:
        locargs = ["--help"]
    else:
        locargs = [argv[1]]
    (options, args) = parser.parse_args(locargs)

    subParser = None
    if options.pak:
        subParser = PakOptionParser()
    elif options.iso:
        subParser = ArchiveReadOptionParser("--iso", IsoFile)
    elif options.isz:
        subParser = ArchiveReadOptionParser("--isz", InstallShieldFile)
    elif options.pcx:
        subParser = PcxOptionParser()
    elif options.cps:
        subParser = CpsOptionParser()
    elif options.map:
        subParser = MapOptionParser()        
    elif options.icn:
        subParser = IcnOptionParser()
    elif options.shp:
        subParser = ShpOptionParser()
    elif options.wsa:
        subParser = WsaOptionParser()
    elif options.emc:
        subParser = EmcOptionParser()
    elif options.string:
        subParser = StringOptionParser()
    elif options.xmi:
        subParser = XmiOptionParser()
    elif options.aud:
        subParser = AudOptionParser()
    elif options.voc:
        subParser = VocOptionParser()
    else:
        parser.error("Invalid option: %s" % locargs[0])

    # Accept both "--pak FILE" and the historical "--pak --pak FILE" style.
    # Read-only archive modes follow the same convention.
    subParser.command_args = list(argv[1:])
    if len(argv) == 2 or argv[2].startswith("-"):
        subParser.command_args.pop(0)
    try:
        subParser.process()
        subParser.postProcess()
    except (OSError, ValueError) as exc:
        subParser.error(str(exc))
        

if __name__ == "__main__":
    main()

# vim:ts=4:sw=4:et
