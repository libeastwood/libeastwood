#include "eastwood/Palette.h"
#include "eastwood/PalFile.h"

#include <iostream>
#include <sstream>
#include <string>

int main()
{
    eastwood::Palette palette(513); // Two full chunks and one remaining color.
    std::string full, sixBit;
    for (uint16_t i = 0; i < palette.size(); ++i) {
        const auto r = static_cast<uint8_t>(i * 17);
        const auto g = static_cast<uint8_t>(i * 31);
        const auto b = static_cast<uint8_t>(i * 79);
        palette[i] = {r, g, b, 255};
        for (auto value : {r, g, b}) {
            full.push_back(static_cast<char>(value));
            sixBit.push_back(static_cast<char>(value / 4));
        }
    }
    std::ostringstream exact, reduced;
    if (!palette.savePAL(exact, true) || !palette.savePAL(reduced) ||
        exact.str() != full || reduced.str() != sixBit) {
        std::cerr << "PAL export did not preserve RGB order, depth or chunk boundaries\n";
        return 1;
    }

    constexpr std::size_t paletteBytes = 256 * 3;
    for (const bool fullDepth : {false, true}) {
        const auto bytes = full.substr(0, paletteBytes);
        std::istringstream input("!" + bytes + "#");
        input.get(); // Also exercise an embedded, not standalone, palette.
        eastwood::PalFile file(input, fullDepth);
        auto loaded = file.getPalette();
        if (loaded.size() != 256 || input.tellg() != std::streamoff(1 + paletteBytes) ||
            input.get() != '#') {
            std::cerr << "PAL input did not consume exactly one palette at the current position\n";
            return 1;
        }
        const unsigned scale = fullDepth ? 1 : 4;
        for (uint16_t i = 0; i < loaded.size(); ++i) {
            const auto color = loaded[i];
            const auto expected = [&](unsigned c) {
                return static_cast<uint8_t>(static_cast<unsigned char>(bytes[i * 3u + c]) * scale);
            };
            if (color.r != expected(0) || color.g != expected(1) || color.b != expected(2) ||
                color.unused != 0) {
                std::cerr << "PAL input changed RGB order or channel conversion\n";
                return 1;
            }
        }
    }

    std::ostream failed(nullptr);
    if (palette.savePAL(failed)) {
        std::cerr << "PAL export reported success on a failed output stream\n";
        return 1;
    }

    eastwood::Palette empty(0);
    std::ostringstream output;
    if (!empty.savePAL(output) || !output.str().empty()) {
        std::cerr << "Empty palette emitted unexpected bytes\n";
        return 1;
    }
}
