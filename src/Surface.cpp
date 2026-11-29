#include "eastwood/StdDef.h"
#include "eastwood/Surface.h"
#include <limits>
#include "eastwood/Exception.h"

#include "eastwood/scaler/scalebit.h"

namespace eastwood {

Surface::Surface(int32_t width, int32_t height, uint8_t bpp, Palette palette) :
    _bpp(bpp), _Bpp(bpp/8), _width(width), _height(height), _pitch(width*(bpp/8)),
    _pixels(new Bytes(new uint8_t[(width*(_Bpp)) * _height])),
    _palette(palette)
{
    memset(*this, 0, size());
}

Surface::Surface(uint8_t *buffer, int32_t width, int32_t height, uint8_t bpp, Palette palette) :
    _bpp(bpp), _Bpp(bpp/8), _width(width), _height(height), _pitch(width*(_Bpp)),
    _pixels(new Bytes(buffer)), _palette(palette)
{
}

Surface::Surface(const Surface &surface) :
    _bpp(surface._bpp), _Bpp(surface._Bpp), _width(surface._width), _height(surface._height),
    _pitch(surface._pitch), _pixels(new Bytes(new uint8_t[surface.size()])), _palette(surface._palette)
{
    if(*this)
       memcpy(*this, surface, size());
}

Surface::~Surface() {
}

bool Surface::scalePrecondition(Scaler scaler)
{
    return scale_precondition(scaler, _Bpp, _width, _height);
}

Surface Surface::getScaled(Scaler scaler)
{
    Surface scaled;
    switch(scaler) {
	case Scale2X:
	case Scale2X3:
	case Scale2X4:
	case Scale3X:
	case Scale4X:
	    scaled = Surface(_width * (scaler & ((1<<8)-1)), _height * (scaler>>8), _bpp, _palette);
    	break;
	default:
	    throw(Exception(LOG_ERROR, __FUNCTION__, "getScaled(): Unsupported scaler"));
    }
    scale(scaler, static_cast<uint8_t*>(scaled), scaled._pitch, static_cast<uint8_t*>(*this), _pitch, _Bpp, _width, _height);
    return scaled;
}

bool Surface::saveBMP(std::ostream &output)
{
    if (_bpp != 8 || !_palette.size() || _palette.size() > 256)
        throw Exception(LOG_ERROR, __FUNCTION__, "Format not supported");

    if (_width <= 0 || _height <= 0 || _width != _pitch)
        throw Exception(LOG_ERROR, __FUNCTION__, "Invalid BMP dimensions");

    constexpr uint32_t fileHeaderSize = 14;
    constexpr uint32_t infoHeaderSize = 40;
    const uint32_t pixelOffset = fileHeaderSize + infoHeaderSize + 4u * _palette.size();
    const uint32_t padding = (4u - _pitch % 4u) % 4u;
    const uint64_t imageSize = static_cast<uint64_t>(_height) * (_pitch + padding);
    if (imageSize > std::numeric_limits<uint32_t>::max() - pixelOffset)
        throw Exception(LOG_ERROR, __FUNCTION__, "BMP file is too large");

    // All sizes are known from the surface. Write once, even to a stream
    // that doesn't support seeks, and don't depend on native struct padding.
    const auto putLE = [&output](uint32_t value, unsigned bytes) {
        for (unsigned i = 0; i < bytes; ++i)
            output.put(static_cast<char>((value >> (8 * i)) & 0xff));
    };
    output.write("BM", 2);
    putLE(pixelOffset + static_cast<uint32_t>(imageSize), 4);
    putLE(0, 4); // reserved
    putLE(pixelOffset, 4);
    putLE(infoHeaderSize, 4);
    putLE(static_cast<uint32_t>(_width), 4);
    putLE(static_cast<uint32_t>(_height), 4);
    putLE(1, 2); // planes
    putLE(_bpp, 2);
    putLE(0, 4); // BI_RGB
    putLE(static_cast<uint32_t>(imageSize), 4);
    putLE(0, 4); // horizontal resolution
    putLE(0, 4); // vertical resolution
    putLE(_palette.size(), 4);
    putLE(0, 4); // all colors are important

    for (uint16_t i = 0; i < _palette.size(); ++i) {
        const auto &color = _palette[i];
        output.put(static_cast<char>(color.b));
        output.put(static_cast<char>(color.g));
        output.put(static_cast<char>(color.r));
        output.put(0);
    }

    const auto *pixels = static_cast<uint8_t*>(*this);
    constexpr char zeros[3] = {};
    for (int32_t row = _height; row > 0 && output; --row) {
        const auto offset = static_cast<uint64_t>(row - 1) * _pitch;
        output.write(reinterpret_cast<const char*>(pixels + offset), _pitch);
        if (padding)
            output.write(zeros, padding);
    }

    return static_cast<bool>(output);
}

}
