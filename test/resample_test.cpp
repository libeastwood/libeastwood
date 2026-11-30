#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <utility>

#include "eastwood/Exception.h"
#include "eastwood/Sound.h"

namespace {

using namespace eastwood;

template<class T>
concept ViewTemporary = requires(T&& value) { std::move(value).samples(); };
static_assert(!ViewTemporary<Sound>);

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

Sound fromBytes(std::initializer_list<uint8_t> samples, uint8_t channels, AudioFormat type)
{
    auto bytes = std::make_unique<uint8_t[]>(samples.size());
    std::copy(samples.begin(), samples.end(), bytes.get());
    Sound result(static_cast<uint32_t>(samples.size()), bytes.get(), channels, 11025, type);
    bytes.release();
    return result;
}

void testChannelsAndFormats()
{
    auto mono = fromBytes({0x00, 0x80, 0xff}, 1, FMT_U8);
    require(Sound{}.size() == 0, "default Sound is not empty");
    const Sound empty;
    require(empty.samples().empty(), "empty Sound has sample bytes");
    const auto stereo = mono.getResampled(2, 11025, FMT_S16BE, I_LINEAR);
    const uint8_t expected[] = {0x80, 0x00, 0x80, 0x00, 0, 0, 0, 0, 0x7f, 0, 0x7f, 0};
    const auto samples = stereo.samples();
    require(samples.size() == sizeof(expected) && samples.data() == static_cast<uint8_t*>(stereo) &&
        std::equal(std::begin(expected), std::end(expected), samples.begin()),
        "mono duplication or signed big-endian PCM is incorrect");

    auto source = fromBytes({0x10, 0xf0, 0x60, 0x80, 0x40, 0x40}, 2, FMT_S8);
    const auto copy = source.getResampled(2, 11025, FMT_S8, I_LINEAR);
    require(copy.size() == 6 && static_cast<uint8_t *>(copy) != static_cast<uint8_t *>(source) &&
        std::equal(static_cast<uint8_t *>(source), static_cast<uint8_t *>(source) + 6,
                   static_cast<uint8_t *>(copy)), "same-rate PCM copy changed or shared samples");
    const auto downmix = source.getResampled(1, 11025, FMT_U8, I_LINEAR);
    const uint8_t mixed[] = {0x80, 0x70, 0xc0};
    require(downmix.size() == sizeof(mixed) &&
        std::equal(std::begin(mixed), std::end(mixed), static_cast<uint8_t *>(downmix)),
        "stereo channels were not mixed together");
}

void testSameRateFormatConversion()
{
    struct Encoding {
        AudioFormat format;
        unsigned bytes;
        bool signedPcm;
        bool bigEndian;
    };
    constexpr std::array formats{
        Encoding{FMT_U8, 1, false, false}, Encoding{FMT_S8, 1, true, false},
        Encoding{FMT_U16LE, 2, false, false}, Encoding{FMT_S16LE, 2, true, false},
        Encoding{FMT_U16BE, 2, false, true}, Encoding{FMT_S16BE, 2, true, true}
    };
    const auto encode = [](uint8_t* output, unsigned value, const Encoding& format) {
        if (format.bytes == 1) {
            output[0] = static_cast<uint8_t>(value);
        } else {
            const auto high = format.bigEndian ? 0 : 1;
            output[high] = static_cast<uint8_t>(value >> 8);
            output[1 - high] = static_cast<uint8_t>(value);
        }
    };
    for (const auto& sourceFormat : formats) {
        const auto midpoint = sourceFormat.bytes == 1 ? 128 : 32768;
        const auto patterns = static_cast<unsigned>(2 * midpoint);
        const auto count = patterns + 6; // Three stereo frames also exercise vector tails.
        const auto size = count * sourceFormat.bytes;
        auto input = std::make_unique<uint8_t[]>(size);
        for (unsigned value = 0; value < count; ++value)
            encode(input.get() + value * sourceFormat.bytes, value % patterns, sourceFormat);
        Sound sound(size, input.get(), 2, 11025, sourceFormat.format);
        input.release();
        for (const auto& destFormat : formats) {
            auto output = sound.getResampled(2, 11025, destFormat.format, I_LINEAR);
            require(output.channels() == 2 && output.frequency() == 11025 &&
                    output.size() == count * destFormat.bytes,
                    "same-rate format conversion changed PCM metadata or sample count");
            const auto* actual = static_cast<uint8_t*>(output);
            const int dstMidpoint = destFormat.bytes == 1 ? 128 : 32768;
            for (unsigned value = 0; value < count; ++value) {
                int centered = static_cast<int>(value % patterns);
                if (!sourceFormat.signedPcm)
                    centered -= midpoint;
                else if (centered >= midpoint)
                    centered -= 2 * midpoint;
                // Reference: the original float conversion for every input word.
                int rounded = static_cast<int>(std::lround(
                    (static_cast<float>(centered) / midpoint) * dstMidpoint));
                rounded = std::min(rounded, dstMidpoint - 1);
                if (!destFormat.signedPcm)
                    rounded += dstMidpoint;
                uint8_t expected[2]{};
                encode(expected, static_cast<unsigned>(rounded), destFormat);
                require(std::equal(expected, expected + destFormat.bytes,
                                   actual + value * destFormat.bytes),
                        "same-rate format conversion differs from reference PCM");
            }
        }
    }
}

void testDeviceRateConversion()
{
    constexpr uint32_t frames = 1024;
    auto samples = std::make_unique<uint8_t[]>(frames * 2);
    for (uint32_t i = 0; i < frames; ++i) {
        samples[i * 2] = 128; // Left stays silent.
        samples[i * 2 + 1] = static_cast<uint8_t>(128 + 64 * std::sin(i * 0.23));
    }
    Sound stereo(frames * 2, samples.get(), 2, 11025, FMT_U8);
    samples.release();
    const auto output = stereo.getResampled(2, 22050, FMT_U8, I_SINC_FASTEST);
    require(output.channels() == 2 && output.frequency() == 22050 &&
        output.size() == frames * 4, "an exact doubling did not preserve the sample duration");
    bool signal = false;
    auto *data = static_cast<uint8_t *>(output);
    for (uint32_t i = 0; i < output.size(); i += 2) {
        require(data[i] == 128, "signal leaked into the silent channel");
        signal = signal || data[i + 1] > 150;
    }
    require(signal, "non-silent channel lost its signal");
}

}

int main()
{
    try {
        testChannelsAndFormats();
        testSameRateFormatConversion();
        testDeviceRateConversion();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    } catch (const eastwood::Exception &error) {
        std::cerr << error.getMessage() << '\n';
        return 1;
    }
}
