#ifndef EASTWOOD_SDL_SURFACE_H
#define EASTWOOD_SDL_SURFACE_H

#include <SDL_video.h>

#include <limits>
#include <stdexcept>
#include <utility>

#include "eastwood/Surface.h"
#include "eastwood/SDL/Palette.h"

namespace eastwood { namespace SDL {

class Surface : public eastwood::Surface
{
    public:
        Surface() = default;

        Surface(const eastwood::Surface &surface,
                uint32_t Rmask = 0, uint32_t Gmask = 0, uint32_t Bmask = 0, uint32_t Amask = 0) :
            eastwood::Surface(surface)
        {
            if (surface)
                bind(Rmask, Gmask, Bmask, Amask);
        }

        Surface(uint16_t width, uint16_t height, uint8_t bpp, Palette palette,
                uint32_t Rmask = 0, uint32_t Gmask = 0, uint32_t Bmask = 0, uint32_t Amask = 0) :
            eastwood::Surface(validWidth(width, height, bpp), height, bpp, palette)
        {
            bind(Rmask, Gmask, Bmask, Amask);
        }

        // Copy from a borrowed SDL surface; the caller still owns the source.
        Surface(const SDL_Surface *surface) :
            eastwood::Surface(copyPixels(surface))
        {
            const auto *format = surface->format;
            bind(format->Rmask, format->Gmask, format->Bmask, format->Amask);
        }

        Surface(const Surface &surface) :
            eastwood::Surface(static_cast<const eastwood::Surface &>(surface))
        {
            if (surface._surface) {
                const auto *format = surface._surface->format;
                bind(format->Rmask, format->Gmask, format->Bmask, format->Amask);
            }
        }

        virtual operator SDL_Surface *() const {
            return _surface.get();
        }

        Surface &operator=(const eastwood::Surface &surface) {
            Surface replacement(surface);
            swap(replacement);
            return *this;
        }

        Surface &operator=(const Surface &surface) {
            if (this != &surface) {
                Surface replacement(surface);
                swap(replacement);
            }
            return *this;
        }

        Surface &operator=(const SDL_Surface *surface) {
            Surface replacement(surface);
            swap(replacement);
            return *this;
        }

    protected:
        bool setPalette(eastwood::Palette &palette, int firstColor = 0, int flags = SDL_LOGPAL | SDL_PHYSPAL) {
            if (!_surface || !_surface->format->palette)
                return false;
            const int colors = _surface->format->palette->ncolors;
            if (firstColor < 0 || firstColor > colors || palette.size() > colors - firstColor)
                return false;
            if (!palette.size())
                return true;
            Palette sdlPalette(palette);
            if (!SDL_SetPalette(_surface.get(), flags, sdlPalette, firstColor, sdlPalette.size()))
                return false;
            _palette = Palette(_surface->format->palette);
            return true;
        }

    private:
        // SDL_PREALLOC tells SDL not to free the C++ pixel buffer.
        std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> _surface{nullptr, SDL_FreeSurface};

        static int validWidth(int width, int height, int bpp) {
            if (width <= 0 || height <= 0 ||
                (bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32))
                throw std::invalid_argument("unsupported SDL surface dimensions or pixel depth");
            const auto bytes = bpp / 8;
            if (width > (std::numeric_limits<uint16_t>::max)() / bytes ||
                width > (std::numeric_limits<int32_t>::max)() / height / bytes)
                throw std::invalid_argument("SDL surface exceeds the supported buffer size");
            return width;
        }

        static eastwood::Surface copyPixels(const SDL_Surface *surface) {
            if (!surface || !surface->format)
                throw std::invalid_argument("missing SDL surface or pixel format");
            const auto bpp = surface->format->BitsPerPixel;
            const auto width = validWidth(surface->w, surface->h, bpp);
            auto *source = const_cast<SDL_Surface *>(surface);
            eastwood::Palette palette(0);
            if (source->format->palette)
                palette = Palette(source->format->palette);
            eastwood::Surface result(width, source->h, bpp, palette);

            const bool mustLock = SDL_MUSTLOCK(source);
            if (mustLock && SDL_LockSurface(source) < 0)
                throw std::runtime_error(SDL_GetError());
            if (!source->pixels || source->pitch < result.pitch()) {
                if (mustLock)
                    SDL_UnlockSurface(source);
                throw std::invalid_argument("invalid SDL pixel buffer or pitch");
            }
            const auto *input = static_cast<const uint8_t *>(source->pixels);
            auto *output = static_cast<uint8_t *>(result);
            for (int y = 0; y < result.height(); ++y)
                std::memcpy(output + static_cast<std::size_t>(y) * result.pitch(),
                    input + static_cast<std::size_t>(y) * source->pitch, result.pitch());
            if (mustLock)
                SDL_UnlockSurface(source);
            return result;
        }

        void bind(uint32_t red, uint32_t green, uint32_t blue, uint32_t alpha) {
            _surface.reset(SDL_CreateRGBSurfaceFrom(static_cast<void *>(*this), _width, _height,
                _bpp, _pitch, red, green, blue, alpha));
            if (!_surface)
                throw std::runtime_error(SDL_GetError());
            if (_palette.size() && _surface->format->palette && !setPalette(_palette))
                throw std::runtime_error("could not copy the SDL palette");
        }

        void swap(Surface &other) {
            using std::swap;
            swap(_bpp, other._bpp);
            swap(_Bpp, other._Bpp);
            swap(_width, other._width);
            swap(_height, other._height);
            swap(_pitch, other._pitch);
            swap(_pixels, other._pixels);
            swap(_palette, other._palette);
            swap(_surface, other._surface);
        }
};

}}

#endif // EASTWOOD_SDL_SURFACE_H
