#include "../src/PcmMixKernels.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <random>
#include <vector>

using namespace eastwood::pcm;

static float decodeFloat(const uint8_t* bytes, bool is16, bool bigEndian, bool isSigned)
{
    return float(centeredValue(bytes, is16, bigEndian, isSigned)) / (is16 ? 32768 : 128);
}

static uint16_t encodeFloat(float value, bool is16, bool isSigned)
{
    const float clamped = std::max(-1.0f, std::min(1.0f, value));
    const int result = std::clamp(static_cast<int>(std::lround(
        clamped * (is16 ? 32768 : 128))), is16 ? -32768 : -128, is16 ? 32767 : 127);
    return static_cast<uint16_t>(result + (isSigned ? 0 : (is16 ? 32768 : 128)));
}

static void check(bool in16, bool bigEndian, bool inputSigned,
                  bool out16, bool outputBigEndian, bool outputSigned)
{
    const int frames = in16 ? 10000 : 65536;
    std::mt19937 rng(20261221);
    std::vector<uint8_t> input(frames * (in16 ? 4 : 2));
    std::vector<uint8_t> expected(frames * (out16 ? 2 : 1));
    std::vector<uint8_t> actual(expected.size());

    for (int i = 0; i < frames; ++i) {
        // All 8-bit stereo pairs; random 16-bit pairs including extremes.
        const int left = in16 ? int(rng() & 65535) : i / 256;
        const int right = in16 ? int(rng() & 65535) : i % 256;
        if (in16) {
            input[4 * i + (bigEndian ? 0 : 1)] = static_cast<uint8_t>(left >> 8);
            input[4 * i + (bigEndian ? 1 : 0)] = static_cast<uint8_t>(left);
            input[4 * i + (bigEndian ? 2 : 3)] = static_cast<uint8_t>(right >> 8);
            input[4 * i + (bigEndian ? 3 : 2)] = static_cast<uint8_t>(right);
        } else {
            input[2 * i] = static_cast<uint8_t>(left);
            input[2 * i + 1] = static_cast<uint8_t>(right);
        }
        float sum = 0;
        const auto* sample = input.data() + i * (in16 ? 4 : 2);
        sum += decodeFloat(sample, in16, bigEndian, inputSigned);
        sum += decodeFloat(sample + (in16 ? 2 : 1), in16, bigEndian, inputSigned);
        const uint16_t encoded = encodeFloat(sum / 2, out16, outputSigned);
        if (out16) {
            expected[2 * i + (outputBigEndian ? 0 : 1)] = static_cast<uint8_t>(encoded >> 8);
            expected[2 * i + (outputBigEndian ? 1 : 0)] = static_cast<uint8_t>(encoded);
        } else {
            expected[i] = static_cast<uint8_t>(encoded);
        }
    }

    mixStereoScalar(input.data(), actual.data(), frames, in16, bigEndian,
                    inputSigned, out16, outputBigEndian, outputSigned);
    if (actual != expected) std::abort();
#ifdef EASTWOOD_PCM_X86_TARGETS
    if (selectedBackend() == Backend::avx512) {
        mixStereoAvx512(input.data(), actual.data(), frames, in16, bigEndian,
                        inputSigned, out16, outputBigEndian, outputSigned);
        if (actual != expected) std::abort();
    }
#endif
    mixStereo(input.data(), actual.data(), frames, in16, bigEndian,
              inputSigned, out16, outputBigEndian, outputSigned);
    if (actual != expected) std::abort();
}

int main()
{
    for (bool in16 : {false, true})
        for (bool inputBig : {false, true})
            for (bool inputSigned : {false, true})
                for (bool out16 : {false, true})
                    for (bool outputBig : {false, true})
                        for (bool outputSigned : {false, true})
                            check(in16, inputBig, inputSigned, out16, outputBig, outputSigned);
    std::cout << "PCM stereo->mono exact parity passed\n";
}
