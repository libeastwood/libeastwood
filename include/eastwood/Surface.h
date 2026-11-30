#ifndef EASTWOOD_SURFACE_H
#define EASTWOOD_SURFACE_H

#include <ostream>
#include <memory>
#include <span>

#include "eastwood/Buffer.h"
#include "eastwood/Palette.h"

namespace eastwood {

enum Scaler {
    Scale2X = 2 + (2<<8),
    Scale2X3 = 2 + (3<<8),
    Scale2X4 = 2 + (4<<8),
    Scale3X = 3 + (3<<8),
    Scale4X = 4 + (4<<8),
    Mmpx2X = 0x10000 + Scale2X,
    SuperXbr2X = 0x20000 + Scale2X,
    Hq4X = 0x30000 + Scale4X
};

class Surface {
    public:
	Surface() : _bpp(0), _Bpp(0), _width(0), _height(0), _pitch(0), _pixels(), _palette(0) {};
	Surface(int32_t width, int32_t height, uint8_t bpp, Palette palette);
	Surface(uint8_t *buffer, int32_t width, int32_t height, uint8_t bpp, Palette palette);
	virtual ~Surface();

        Surface(const Surface &surface);
        Surface(Surface &&surface);
        Surface &operator=(const Surface &surface);
        Surface &operator=(Surface &&surface);


	virtual operator uint8_t*() const {
	    return _pixels ? static_cast<uint8_t*>(*_pixels) : nullptr;
	}
	virtual operator void*() const {
            return _pixels ? static_cast<uint8_t*>(*_pixels) : nullptr;
        }

	virtual operator bool() const {
	    return _bpp != 0;
	}

	auto width() const noexcept { return _width; }
	auto height() const noexcept { return _height; }
	auto pitch() const noexcept { return _pitch; }
	auto bpp() const noexcept { return _bpp; }
	auto Bpp() const noexcept { return _Bpp; }
	Palette palette() const noexcept { return _palette; }
	auto size() const noexcept { return _pitch * _height; }

        // Borrow the packed bytes, or one top-down row of pitch() bytes.
        // Views expire when this surface is moved, assigned or destroyed.
        // row() throws std::out_of_range for an invalid row number.
        [[nodiscard]] std::span<uint8_t> pixels() & noexcept;
        [[nodiscard]] std::span<const uint8_t> pixels() const & noexcept;
        std::span<uint8_t> pixels() && = delete;
        std::span<const uint8_t> pixels() const && = delete;
        [[nodiscard]] std::span<uint8_t> row(std::size_t y) &;
        [[nodiscard]] std::span<const uint8_t> row(std::size_t y) const &;
        std::span<uint8_t> row(std::size_t) && = delete;
        std::span<const uint8_t> row(std::size_t) const && = delete;

	// SuperXbr2X and Hq4X accept indexed 8-bit or packed RGB24 and return RGB24 (R, G, B).
	bool scalePrecondition(Scaler scale);
	Surface getScaled(Scaler scale);
	// Writes indexed 8-bit or packed RGB24 surfaces as BMP.
        // Exact encoded length, including palette and scanline padding.
        [[nodiscard]] uint32_t bmpSize() const;
	bool saveBMP(std::ostream &output);

    private:
        friend class ShpFile;
        struct AdoptPixels {};
        Surface(AdoptPixels, std::unique_ptr<uint8_t[]> buffer, int32_t width,
                int32_t height, uint8_t bpp, const Palette &palette);
        void swap(Surface &surface);

    protected:
	uint8_t _bpp,
		_Bpp;
	int32_t _width,
		 _height;
	uint16_t _pitch;
	BytesPtr _pixels;
	Palette _palette;
};
}
#endif // EASTWOOD_SURFACE_H
