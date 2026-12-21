#include <algorithm>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "eastwood/Surface.h"
#include "eastwood/Exception.h"

namespace {

template<class T>
concept ViewTemporary = requires(T&& value) { std::move(value).pixels(); };

static_assert(!ViewTemporary<eastwood::Surface>);
static_assert(!ViewTemporary<const eastwood::Surface>);
static_assert(std::is_same_v<decltype(std::declval<const eastwood::Surface&>().row(0)),
                             std::span<const uint8_t>>);

class NonSeekableBuffer : public std::stringbuf {
    pos_type seekoff(off_type, std::ios::seekdir, std::ios::openmode) override
    {
        return pos_type(off_type(-1));
    }

    pos_type seekpos(pos_type, std::ios::openmode) override
    {
        return pos_type(off_type(-1));
    }
};

void require(bool success, const char *message)
{
    if (!success)
        throw std::runtime_error(message);
}

void testRgbWidths()
{
    // Every width around successive 16-pixel vector boundaries, including
    // different row pitches and BMP padding. Then exercise wide rows.
    std::vector<int> widths;
    for (int width = 1; width <= 129; ++width)
        widths.push_back(width);
    widths.insert(widths.end(), {170, 171, 639, 640, 641, 5461, 6001});
    for (const int width : widths) {
        constexpr int height = 33;
        eastwood::Surface rgb(width, height, 24, eastwood::Palette(0));
        for (int y = 0; y < height; ++y) {
            auto row = rgb.row(y);
            for (std::size_t i = 0; i < row.size(); ++i)
                row[i] = static_cast<uint8_t>(53 * i + 79 * y);
        }
        NonSeekableBuffer sink;
        std::ostream output(&sink);
        require(rgb.saveBMP(output), "RGB BMP conversion failed");
        const auto bmp = sink.str();
        const auto stride = (3 * width + 3) & ~3;
        require(bmp.size() == static_cast<std::size_t>(54 + height * stride), "RGB BMP size changed");
        for (int y = 0; y < height; ++y) {
            const auto row = rgb.row(rgb.height() - 1 - y);
            const auto offset = 54 + y * stride;
            for (int i = 0; i < 3 * width; ++i)
                require(static_cast<uint8_t>(bmp[offset + i]) == row[i - i % 3 + 2 - i % 3],
                        "RGB BMP order or vector tail changed");
            for (int i = 3 * width; i < stride; ++i)
                require(bmp[offset + i] == 0, "RGB BMP row padding changed");
        }
    }
}

void testIndexedWidths()
{
    for (const int width : {3, 128, 129, 258, 321, 2049, 4095}) {
        constexpr int height = 87;
        constexpr int pixelOffset = 54 + 4 * 256;
        eastwood::Surface indexed(width, height, 8, eastwood::Palette(256));
        for (int y = 0; y < height; ++y) {
            auto row = indexed.row(y);
            for (int x = 0; x < width; ++x)
                row[x] = static_cast<uint8_t>(17 * x + 59 * y);
        }
        NonSeekableBuffer sink;
        std::ostream output(&sink);
        require(indexed.saveBMP(output), "Indexed BMP export failed");
        const auto bmp = sink.str();
        const auto stride = (width + 3) & ~3;
        require(bmp.size() == static_cast<std::size_t>(pixelOffset + height * stride) &&
                bmp.size() == indexed.bmpSize(), "Indexed BMP size changed");
        for (int y = 0; y < height; ++y) {
            const auto offset = pixelOffset + y * stride;
            const auto source = indexed.row(height - 1 - y);
            for (int x = 0; x < width; ++x)
                require(static_cast<uint8_t>(bmp[offset + x]) == source[x],
                        "Indexed BMP pixels or scanline order changed");
            for (int x = width; x < stride; ++x)
                require(bmp[offset + x] == 0, "Indexed BMP padding changed");
        }
    }
}

} // namespace

int main()
{
    try {
        testRgbWidths();
        testIndexedWidths();
        eastwood::Palette colors(2);
        colors[0] = {0x12, 0x34, 0x56, 0xff};
        colors[1] = {0xab, 0xcd, 0xef, 0xff};
        eastwood::Surface surface(3, 2, 8, colors);
        const uint8_t pixels[] = {0, 1, 0, 1, 0, 1};
        std::copy_n(pixels, 6, surface.pixels().begin());
        auto second = surface.row(1);
        require(second.size() == 3 && second.data() == surface.pixels().data() + 3,
                "Surface rows are not borrowed views");
        second[1] = 1;
        require(std::as_const(surface).row(1)[1] == 1, "Changes through row view were lost");
        second[1] = 0;
        bool invalidRow = false;
        try {
            (void)surface.row(std::numeric_limits<std::size_t>::max());
        } catch (const std::out_of_range &) {
            invalidRow = true;
        }
        require(invalidRow, "Surface accepted an out-of-range row");

        eastwood::Surface copy;
        copy = surface;
        static_cast<uint8_t*>(copy)[0] = 1;
        require(static_cast<uint8_t*>(surface)[0] == 0, "Surface assignment shares mutable pixels");
        const auto* copiedPixels = copy.pixels().data();
        eastwood::Surface moved(std::move(copy));
        require(!copy && copy.pixels().empty() && copy.palette().size() == 0 &&
                moved.pixels().data() == copiedPixels && moved.pixels()[0] == 1,
                "Surface move leaves the wrong owner");
        auto movedColors = moved.palette();
        require(movedColors.size() == 2 && movedColors[0].r == 0x12 &&
                movedColors[1].b == 0xef, "Surface move lost its palette");

        eastwood::Surface destination(1, 1, 24, eastwood::Palette(0));
        destination = std::move(moved);
        require(!moved && moved.pixels().empty() && moved.palette().size() == 0 &&
                destination.pixels().data() == copiedPixels && destination.width() == 3 &&
                destination.height() == 2 && destination.bpp() == 8,
                "Surface move assignment did not replace the destination");
        movedColors = destination.palette();
        require(movedColors.size() == 2 && movedColors[0].g == 0x34 &&
                movedColors[1].r == 0xab, "Surface move assignment lost its palette");

        auto &alias = destination;
        destination = std::move(alias);
        require(destination.pixels().data() == copiedPixels && destination.palette().size() == 2,
                "Surface self-move changed its storage");

        auto adoptedPixels = std::make_unique<uint8_t[]>(1);
        adoptedPixels[0] = 1;
        const auto* adoptedAddress = adoptedPixels.get();
        eastwood::Surface adopted(adoptedPixels.release(), 1, 1, 8, colors);
        require(adopted.pixels().data() == adoptedAddress && adopted.pixels()[0] == 1 &&
                adopted.palette().size() == 2 && colors.size() == 2,
                "Adopted surface did not preserve its pixel and palette ownership");

        const auto rejects = [&](int width, int height, uint8_t bpp) {
            try {
                eastwood::Surface invalid(width, height, bpp, colors);
            } catch (const eastwood::Exception &) {
                return true;
            }
            return false;
        };
        require(rejects(-1, 2, 8) && rejects(65536, 1, 8) &&
                rejects(2, std::numeric_limits<int>::max(), 8) && rejects(2, 2, 1),
                "Surface accepted invalid dimensions or pixel depth");

        const char expected[] =
            "BM\x46\0\0\0\0\0\0\0\x3e\0\0\0"
            "\x28\0\0\0\x03\0\0\0\x02\0\0\0\x01\0\x08\0"
            "\0\0\0\0\x08\0\0\0\0\0\0\0\0\0\0\0\x02\0\0\0\0\0\0\0"
            "\x56\x34\x12\0\xef\xcd\xab\0"
            "\x01\0\x01\0\0\x01\0\0";

        NonSeekableBuffer sink;
        std::ostream stream(&sink);
        stream << "prefix";
        require(surface.saveBMP(stream), "Writing BMP to non-seekable output failed");
        require(surface.bmpSize() == sizeof(expected) - 1, "Indexed BMP size omits header, palette or padding");
        require(sink.str() == "prefix" + std::string(expected, sizeof(expected) - 1),
            "BMP header, palette, or bottom-up padded pixel rows are incorrect");

        std::ostream failed(nullptr);
        require(!surface.saveBMP(failed), "Writing BMP to a failed stream reported success");
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
