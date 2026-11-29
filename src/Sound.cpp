#include <cmath>
#include <limits>
#include <memory>
#include <vector>
#include <samplerate.h>

#include "eastwood/StdDef.h"
#include "eastwood/Sound.h"

#include "eastwood/Exception.h"

namespace eastwood {

struct waveHeader {
    char riffMagic[4];
    uint32_t riffSize;
    char waveMagic[4];
    char fmtMagic[4];
    uint32_t fmtSize;
    uint16_t formatTag;
    uint16_t channels;
    uint32_t frequency;
    uint32_t avgBytesPerSec;
    uint16_t blockAlign;
    uint16_t bits;
    char dataMagic[4];
    uint32_t dataSize;
};

Sound::Sound(uint32_t size, uint8_t *buffer, uint8_t channels, uint32_t frequency, AudioFormat format) :
    _size(size), _buffer(std::make_shared<Bytes>(buffer)), _channels(channels), _frequency(frequency), _format(format)
{
    if (_size && !buffer)
        throw Exception(LOG_ERROR, "Sound", "missing PCM buffer");
}

Sound::Sound(const Sound &sound) :
    _size(sound._size), _buffer(),
    _channels(sound._channels), _frequency(sound._frequency), _format(sound._format)
{
    auto copy = std::make_unique<uint8_t[]>(_size);
    if (_size)
        std::memcpy(copy.get(), static_cast<uint8_t *>(sound), _size);
    _buffer = std::make_shared<Bytes>(copy.get());
    copy.release();
}

Sound::~Sound() = default;

namespace {

unsigned sampleBytes(AudioFormat format)
{
    switch (format) {
    case FMT_U8: case FMT_S8:
        return 1;
    case FMT_U16LE: case FMT_S16LE: case FMT_U16BE: case FMT_S16BE:
        return 2;
    default:
        throw Exception(LOG_ERROR, "Sound", "unsupported PCM sample format");
    }
}

bool isBigEndian(AudioFormat format)
{
    return format == FMT_U16BE || format == FMT_S16BE;
}

bool isSignedPcm(AudioFormat format)
{
    return format == FMT_S8 || format == FMT_S16LE || format == FMT_S16BE;
}

float readSample(const uint8_t *sample, AudioFormat format, unsigned bytes)
{
    const int midpoint = bytes == 1 ? 128 : 32768;
    int value = sample[0];
    if (bytes == 2)
        value = isBigEndian(format) ? (value << 8) | sample[1] : value | (sample[1] << 8);
    if (isSignedPcm(format)) {
        if (value >= midpoint)
            value -= 2 * midpoint;
    } else {
        value -= midpoint;
    }
    return static_cast<float>(value) / midpoint;
}

void writeSample(uint8_t *sample, float value, AudioFormat format, unsigned bytes)
{
    const int midpoint = bytes == 1 ? 128 : 32768;
    const float clamped = std::max(-1.0f, std::min(1.0f, value));
    int integer = std::min(midpoint - 1, static_cast<int>(std::lround(clamped * midpoint)));
    if (!isSignedPcm(format))
        integer += midpoint;
    const auto word = static_cast<uint16_t>(integer);
    if (bytes == 1) {
        sample[0] = static_cast<uint8_t>(word);
    } else {
        const unsigned high = isBigEndian(format) ? 0 : 1;
        sample[high] = static_cast<uint8_t>(word >> 8);
        sample[1 - high] = static_cast<uint8_t>(word);
    }
}

}

Sound Sound::getResampled(uint8_t channels, uint32_t frequency, AudioFormat format, Interpolator interpolator)
{
    const auto inputBytes = sampleBytes(_format);
    const auto outputBytes = sampleBytes(format);
    if (!_channels || !channels || !_frequency || !frequency || _size % (_channels * inputBytes))
        throw Exception(LOG_ERROR, __FUNCTION__, "invalid PCM metadata or incomplete audio frame");
    if (_channels != channels && _channels != 1 && channels != 1)
        throw Exception(LOG_ERROR, __FUNCTION__, "channel conversion requires a mono source or destination");
    const double ratio = static_cast<double>(frequency) / _frequency;
    if (!src_is_valid_ratio(ratio) || !src_get_name(interpolator))
        throw Exception(LOG_ERROR, __FUNCTION__, "invalid resampling ratio or interpolator");
    if (!_size)
        return Sound(0, nullptr, channels, frequency, format);
    if (_channels == channels && _frequency == frequency && _format == format)
        return Sound(*this);

    const auto *input = _buffer ? static_cast<uint8_t *>(*_buffer) : nullptr;
    if (!input)
        throw Exception(LOG_ERROR, __FUNCTION__, "missing PCM buffer");
    const std::size_t inputFrames = _size / (_channels * inputBytes);
    const std::size_t frameBytes = channels * outputBytes;
    const std::size_t maxFrames = std::min({
        static_cast<std::size_t>((std::numeric_limits<uint32_t>::max)()) / frameBytes,
        static_cast<std::size_t>((std::numeric_limits<long>::max)()),
        std::vector<float>().max_size() / channels
    });
    const double estimatedFrames = std::ceil(inputFrames * ratio);
    if (estimatedFrames > maxFrames ||
        inputFrames > static_cast<std::size_t>((std::numeric_limits<long>::max)()) ||
        inputFrames > std::vector<float>().max_size() / channels)
        throw Exception(LOG_ERROR, __FUNCTION__, "audio is too large to resample");

    std::vector<float> inputFloats(inputFrames * channels);
    for (std::size_t frame = 0; frame < inputFrames; ++frame) {
        const auto *source = input + frame * _channels * inputBytes;
        auto *dest = inputFloats.data() + frame * channels;
        if (channels == _channels) {
            for (unsigned c = 0; c < channels; ++c)
                dest[c] = readSample(source + c * inputBytes, _format, inputBytes);
        } else if (_channels == 1) {
            std::fill_n(dest, channels, readSample(source, _format, inputBytes));
        } else {
            float sum = 0;
            for (unsigned c = 0; c < _channels; ++c)
                sum += readSample(source + c * inputBytes, _format, inputBytes);
            dest[0] = sum / _channels;
        }
    }

    auto outputFrames = inputFrames;
    std::vector<float> converted;
    const auto *result = inputFloats.data();
    if (ratio != 1.0) {
        const auto capacity = static_cast<std::size_t>(estimatedFrames);
        converted.resize(capacity * channels);
        SRC_DATA io{};
        io.data_in = inputFloats.data();
        io.data_out = converted.data();
        io.input_frames = static_cast<long>(inputFrames);
        io.output_frames = static_cast<long>(capacity);
        io.src_ratio = ratio;
        io.end_of_input = 1;
        const int error = src_simple(&io, interpolator, channels);
        if (error)
            throw Exception(LOG_ERROR, __FUNCTION__, std::string(src_strerror(error)));
        outputFrames = static_cast<std::size_t>(io.output_frames_gen);
        result = converted.data();
    }

    const auto size = outputFrames * frameBytes;
    auto buffer = std::make_unique<uint8_t[]>(size);
    for (std::size_t i = 0; i < outputFrames * channels; ++i)
        writeSample(buffer.get() + i * outputBytes, result[i], format, outputBytes);
    Sound sound(static_cast<uint32_t>(size), buffer.get(), channels, frequency, format);
    buffer.release();
    return sound;
}

namespace {

void writeInteger(std::ostream &output, uint32_t value, unsigned bytes, bool bigEndian)
{
    unsigned char encoded[4];
    for (unsigned i = 0; i < bytes; ++i) {
        const unsigned shift = 8 * (bigEndian ? bytes - 1 - i : i);
        encoded[i] = static_cast<unsigned char>(value >> shift);
    }
    output.write(reinterpret_cast<const char *>(encoded), bytes);
}

}

void Sound::saveWAV(std::ostream &output)
{
    switch (_format) {
    case FMT_U8:
    case FMT_S8:
    case FMT_U16LE:
    case FMT_S16LE:
    case FMT_U16BE:
    case FMT_S16BE:
        break;
    default:
        throw Exception(LOG_ERROR, __FUNCTION__, "unsupported WAV sample format");
    }

    const bool bigEndian = (_format & (1 << 12)) != 0;
    const bool isSigned = (_format & (1 << 15)) != 0;
    const auto bits = static_cast<uint16_t>(_format & 0xff);
    const auto blockAlign = static_cast<uint16_t>(_channels * (bits / 8));
    const uint32_t padding = _size & 1;
    const uint64_t riffSize = 36ULL + _size + padding;
    const uint64_t byteRate = static_cast<uint64_t>(_frequency) * blockAlign;
    const uint8_t *buffer = _buffer ? static_cast<uint8_t *>(*_buffer) : nullptr;
    if (!blockAlign || !_frequency || _size % blockAlign || (_size && !buffer) ||
        riffSize > (std::numeric_limits<uint32_t>::max)() ||
        byteRate > (std::numeric_limits<uint32_t>::max)())
        throw Exception(LOG_ERROR, __FUNCTION__, "invalid WAV sample buffer or metadata");

    const waveHeader header = {
        {'R', 'I', 'F', bigEndian ? 'X' : 'F'},
        static_cast<uint32_t>(riffSize),
        {'W', 'A', 'V', 'E'},
        {'f', 'm', 't', ' '},
        16, 0x0001U, _channels, _frequency,
        static_cast<uint32_t>(byteRate), blockAlign, bits,
        {'d', 'a', 't', 'a'}, _size
    };

    output.write(header.riffMagic, sizeof(header.riffMagic));
    writeInteger(output, header.riffSize, 4, bigEndian);
    output.write(header.waveMagic, sizeof(header.waveMagic));
    output.write(header.fmtMagic, sizeof(header.fmtMagic));
    writeInteger(output, header.fmtSize, 4, bigEndian);
    writeInteger(output, header.formatTag, 2, bigEndian);
    writeInteger(output, header.channels, 2, bigEndian);
    writeInteger(output, header.frequency, 4, bigEndian);
    writeInteger(output, header.avgBytesPerSec, 4, bigEndian);
    writeInteger(output, header.blockAlign, 2, bigEndian);
    writeInteger(output, header.bits, 2, bigEndian);
    output.write(header.dataMagic, sizeof(header.dataMagic));
    writeInteger(output, header.dataSize, 4, bigEndian);
    // PCM stores 8-bit samples unsigned and 16-bit samples signed.
    if (bits == 8 && isSigned) {
        for (uint32_t i = 0; i < _size; ++i)
            output.put(static_cast<char>(buffer[i] ^ 0x80));
    } else if (bits == 16 && !isSigned) {
        const uint32_t highByte = bigEndian ? 0 : 1;
        for (uint32_t i = 0; i < _size; ++i) {
            const auto value = i % 2 == highByte ? buffer[i] ^ 0x80 : buffer[i];
            output.put(static_cast<char>(value));
        }
    } else if (_size) {
        output.write(reinterpret_cast<const char *>(buffer), _size);
    }
    // RIFF chunks are word-aligned, but dataSize excludes this pad byte.
    if (padding)
        output.put(0);
}

}
