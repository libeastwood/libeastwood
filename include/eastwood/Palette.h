#ifndef EASTWOOD_PALETTE_H
#define EASTWOOD_PALETTE_H

#include <vector>
#include "eastwood/StdDef.h"

namespace eastwood {

struct Color {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t unused;
};

class Palette {
public:
    Palette(uint16_t colors = 256);
    virtual ~Palette();

    Color& operator[] (uint16_t i) { return _palette.at(i); }
    const Color& operator[] (uint16_t i) const { return _palette.at(i); }
    virtual operator bool() const noexcept {
	return !_palette.empty();
    }

    virtual bool operator! () const noexcept {
	return _palette.empty();
    }

    uint16_t size() const noexcept { return _palette.size(); }

    bool savePAL(std::ostream &output, bool fullpal = false);

private:
    friend class PalFile;
    friend class Surface;

    // Surface owns its Palette by value. Transfer colors without copying
    // or changing Palette's public copy semantics.
    void swapColors(Palette& other) noexcept { _palette.swap(other._palette); }

protected:
    std::vector<Color> _palette;
};
}
#endif // EASTWOOD_PALETTE_H
