#include <cmath>
#include <limits>
#include <samplerate.h>

#include "eastwood/StdDef.h"
#include "eastwood/Sound.h"

#include "eastwood/Exception.h"

#ifdef _MSC_VER
inline long lround(double d) {
  return (long)(d>0 ? d+0.5 : ceil(d-0.5));
}
#endif


#define NUM_SAMPLES_OF_SILENCE 250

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
    _size(size), _buffer(new Bytes(buffer)), _channels(channels), _frequency(frequency), _format(format)
{
}

Sound::Sound(const Sound &sound) :
    _size(sound._size), _buffer(new Bytes(new uint8_t[sound._size])),
    _channels(sound._channels), _frequency(sound._frequency), _format(sound._format)
{
    if(*this)
    	memcpy(*this, sound, size());
}

Sound::~Sound()
{
}

#define __HALF_MAX_SIGNED(type) (static_cast<type>(1) << (sizeof(type)*8-2))
#define __MAX_SIGNED(type) (__HALF_MAX_SIGNED(type) - 1 + __HALF_MAX_SIGNED(type))
#define __MIN_SIGNED(type) (-1 - __MAX_SIGNED(type))

#define __MIN(type) (static_cast<type>(-1) < 1?__MIN_SIGNED(type):static_cast<type>(0))
#define __MAX(type) (static_cast<type>(~__MIN(type)))

template <typename T>
static inline T float2integer(float x) {
    int32_t val = lround(x * static_cast<float>(__MAX_SIGNED(T)) + static_cast<float>(static_cast<T>(__MAX_SIGNED(T)+1)-__MIN(T)));
    if(val < __MIN(T))
	val = __MIN(T);
    else if(val > __MAX(T))
	val = __MAX(T);

    return static_cast<T>(val);
}

template <typename T>
void Sound::getSound(Sound &sound, uint32_t samples, float *dataFloat, int32_t silenceLength) {
    T* data;
    uint32_t sampleSize = sizeof(T) * sound._channels;
    sound._size = samples * sampleSize;
    sound._buffer.reset(new Bytes(reinterpret_cast<uint8_t*>(data = new T[(sound._size *sizeof(T))+1])));

    for(uint32_t i=0; i < samples*sound._channels; i+=sound._channels) {
	data[i] = float2integer<T>(dataFloat[(i/sound._channels)+silenceLength]);
	if(sound._format == FMT_U16LE || sound._format == FMT_S16LE)
	    data[i] = htole16(data[i]);
	else if(sound._format == FMT_U16BE || sound._format == FMT_S16BE)
	    data[i] = htobe16(data[i]);
	if(sizeof(T) == sizeof(uint8_t))
	    memset(reinterpret_cast<void*>(&data[i+1]), data[i], sound._channels);
	else
	    wmemset(reinterpret_cast<wchar_t*>(&data[i+1]), static_cast<wchar_t>(data[i]), sound._channels);
    }
}

Sound Sound::getResampled(uint8_t channels, uint32_t frequency, AudioFormat format, Interpolator interpolator) {
    uint32_t size;
    uint32_t targetSamples,
	     targetSamplesFloat;
    float conversionRatio,
	  distance,
	  *dataFloat,
	  *targetDataFloat;
    int32_t silenceLength;
    Sound sound = Sound(0, nullptr, channels, frequency, format);
    SRC_DATA src_data;
    uint8_t *buffer = *_buffer.get();

    size = (_size+2*NUM_SAMPLES_OF_SILENCE)-1;
    // Convert to floats
    dataFloat = new float[size*sizeof(float)];

    memset(dataFloat, 0, (NUM_SAMPLES_OF_SILENCE*sizeof(float)*sizeof(float)));
    memset(&dataFloat[size-NUM_SAMPLES_OF_SILENCE], 0, (NUM_SAMPLES_OF_SILENCE*sizeof(float)*sizeof(float)));
    for(uint32_t i=NUM_SAMPLES_OF_SILENCE; i < size-NUM_SAMPLES_OF_SILENCE; i++)
	dataFloat[i] = (static_cast<float>(buffer[i-NUM_SAMPLES_OF_SILENCE])/128.0) - 1.0;


    // Convert to audio device frequency
    conversionRatio = static_cast<float>(frequency) / static_cast<float>(_frequency);
    targetSamplesFloat = static_cast<uint32_t>(static_cast<float>(size) * conversionRatio) + 1;
    targetDataFloat = new float[targetSamplesFloat*sizeof(float)];

    src_data.data_in = dataFloat;
    src_data.input_frames = size;
    src_data.src_ratio = conversionRatio;
    src_data.data_out = targetDataFloat;
    src_data.output_frames = targetSamplesFloat;

    if(src_simple(&src_data, interpolator, channels) != 0)
	goto end;

    targetSamples = src_data.output_frames_gen;


    // Equalize if neccessary
    distance = 0.0;
    for(uint32_t i=0; i < targetSamples; i++)
	if(fabs(targetDataFloat[i]) > distance)
	    distance = fabs(targetDataFloat[i]);

    //Equalize
    if(distance > 1.0)
	for(uint32_t i=0; i < targetSamples; i++)
	    targetDataFloat[i] = targetDataFloat[i] / distance;

    // Convert floats back to integers but leave out 3/4 of silence
    silenceLength = static_cast<int32_t>((NUM_SAMPLES_OF_SILENCE * conversionRatio)*(3.0/4.0));
    targetSamples -= 2*silenceLength;

    switch(format) {
    case FMT_U8:
	getSound<uint8_t>(sound, targetSamples, targetDataFloat, silenceLength);
	break;

    case FMT_S8:
	getSound<int8_t>(sound, targetSamples, targetDataFloat, silenceLength);
	break;

    case FMT_U16LE:
	getSound<uint16_t>(sound, targetSamples, targetDataFloat, silenceLength);
	break;

    case FMT_S16LE:
	getSound<int16_t>(sound, targetSamples, targetDataFloat, silenceLength);
	break;

    case FMT_U16BE:
	getSound<uint16_t>(sound, targetSamples, targetDataFloat, silenceLength);
	break;

    case FMT_S16BE:
	getSound<int16_t>(sound, targetSamples, targetDataFloat, silenceLength);
	break;
    default:
	throw Exception(LOG_ERROR, __FUNCTION__, "Invalid format");
    }

    end:
    delete [] dataFloat;
    delete [] targetDataFloat;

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
