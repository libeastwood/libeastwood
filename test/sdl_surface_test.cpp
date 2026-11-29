#include <SDL.h>

#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>

#include "eastwood/SDL/Surface.h"

namespace {

using Surface = eastwood::SDL::Surface;
using Native = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void indexedSurface()
{
    Native native(SDL_CreateRGBSurface(SDL_SWSURFACE, 3, 2, 8, 0, 0, 0, 0), SDL_FreeSurface);
    require(native != nullptr, SDL_GetError());
    SDL_Color red{17, 25, 42, 0};
    require(SDL_SetColors(native.get(), &red, 1, 1) != 0, SDL_GetError());
    auto *pixels = static_cast<uint8_t *>(native->pixels);
    std::fill_n(pixels, 3, 1);
    std::fill_n(pixels + native->pitch, 3, 2);

    Surface imported(native.get());
    Surface assigned;
    assigned = native.get();
    native.reset();

    const auto *sdl = static_cast<SDL_Surface *>(imported);
    require(sdl->format->palette->colors[1].r == red.r, "SDL palette not preserved");
    auto palette = assigned.palette();
    require(palette[1].g == red.g, "libeastwood palette not preserved");
    require(imported.pitch() == 3, "indexed rows should be tightly packed");
    auto *data = static_cast<uint8_t *>(imported);
    require(data[0] == 1 && data[2] == 1 && data[3] == 2 && data[5] == 2,
        "native row padding leaked into the imported pixels");
    require(static_cast<uint8_t *>(assigned)[3] == 2, "assigned pixels depend on source lifetime");

    Surface copied(imported);
    data[0] = 9;
    require(static_cast<uint8_t *>(copied)[0] == 1, "copy shares the pixel buffer");
    assigned = imported;
    data[0] = 7;
    require(static_cast<uint8_t *>(assigned)[0] == 9, "assignment shares the pixel buffer");
    assigned = static_cast<SDL_Surface *>(assigned);
    require(static_cast<uint8_t *>(assigned)[0] == 9, "assignment from own SDL view lost the data");
}

void trueColorSurface()
{
    constexpr uint32_t r = 0x00ff0000, g = 0x0000ff00, b = 0x000000ff;
    Native native(SDL_CreateRGBSurface(SDL_SWSURFACE, 3, 2, 24, r, g, b, 0), SDL_FreeSurface);
    require(native != nullptr, SDL_GetError());
    auto *pixels = static_cast<uint8_t *>(native->pixels);
    std::fill_n(pixels, 9, 0x22);
    std::fill_n(pixels + native->pitch, 9, 0x77);
    const Surface imported(native.get());
    native.reset();
    const auto *sdl = static_cast<SDL_Surface *>(imported);
    require(!sdl->format->palette && sdl->format->Rmask == r &&
        sdl->format->Gmask == g && sdl->format->Bmask == b, "true-color masks not preserved");
    const auto *data = static_cast<uint8_t *>(imported);
    require(imported.pitch() == 9 && data[8] == 0x22 && data[9] == 0x77 &&
        data[17] == 0x77, "true-color copy did not account for pitch");
}

}

int main(int, char **)
{
    if (SDL_Init(0) != 0) {
        std::cerr << SDL_GetError() << '\n';
        return 1;
    }
    int status = 0;
    try {
        indexedSurface();
        trueColorSurface();
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        status = 1;
    }
    SDL_Quit();
    return status;
}
