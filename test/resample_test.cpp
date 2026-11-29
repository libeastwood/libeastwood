#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iostream>
#include <stdexcept>

#include "eastwood/Exception.h"
#include "eastwood/Sound.h"

namespace {

using namespace eastwood;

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
    const auto stereo = mono.getResampled(2, 11025, FMT_S16BE, I_LINEAR);
    const uint8_t expected[] = {0x80, 0x00, 0x80, 0x00, 0, 0, 0, 0, 0x7f, 0, 0x7f, 0};
    require(stereo.size() == sizeof(expected) &&
        std::equal(std::begin(expected), std::end(expected), static_cast<uint8_t *>(stereo)),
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
        testDeviceRateConversion();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    } catch (const eastwood::Exception &error) {
        std::cerr << error.getMessage() << '\n';
        return 1;
    }
}
