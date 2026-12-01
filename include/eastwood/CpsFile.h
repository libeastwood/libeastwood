#ifndef EASTWOOD_CPSFILE_H
#define EASTWOOD_CPSFILE_H

#include "eastwood/Decode.h"
#include "eastwood/Palette.h"

namespace eastwood {

enum compressionFormat {
    UNCOMPRESSED = 0x000,
    FORMAT_LBM = 0x003,
    FORMAT_80 = 0x004
};

class CpsFile : public Decode
{
    public:
	CpsFile(std::istream &stream, Palette palette = Palette(0));
	~CpsFile();

	Surface getSurface();
    Palette getPalette() { return _palette; }

    // Export a 320×200 indexed surface, using Format80 only when smaller.
    // A 256-color embedded palette is quantized to VGA's six bits per channel.
    // When embedPalette is false, readers must supply the palette separately.
    // Invalid surfaces throw; failure to write returns false unless the stream throws.
    static bool saveCPS(std::ostream& output, const Surface& picture, bool embedPalette = true);

    private:
	void readHeader();
	compressionFormat _format;

};

}
#endif // EASTWOOD_CPSFILE_H
