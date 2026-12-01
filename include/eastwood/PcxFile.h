#ifndef EASTWOOD_PCXFILE_H
#define	EASTWOOD_PCXFILE_H

#include "Palette.h"
#include "Decode.h"
#include "IStream.h"

namespace eastwood {

enum formatVersion {
    PBRUSH_DOS= 0x00,
    V28_PAL = 0x02,
    V28_NOPAL = 0x03,
    PBRUSH_WIN = 0x04,
    V30_STD = 0x05
};

class PcxFile : public Decode
{
    public:
	PcxFile(std::istream &stream);
	~PcxFile();
        
        Surface getSurface();

        // Write an 8-bit indexed PCX with a full 256-color palette.
        // Returns false when writing fails, unless the stream throws.
        static bool savePCX(std::ostream& output, const Surface& picture);

    private:
        void readHeader();
	formatVersion _format;
};

}
#endif	/* EASTWOOD_PCXFILE_H */

