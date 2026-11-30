#ifndef EASTWOOD_VOCFILE_H
#define EASTWOOD_VOCFILE_H

#include "eastwood/IStream.h"
#include "eastwood/Sound.h"

namespace eastwood {

class VocFile 
{
    public:
	VocFile(std::istream &stream);
	~VocFile();

        /**
         * Decode the VOC into an owning Sound. The input stream must remain
         * alive and seekable; decoding restarts at its beginning.
         */
	Sound getSound();

    private:
	inline void readHeader();

	/**
	 * Take a sample rate parameter as it occurs in a VOC sound header, and
	 * return the corresponding sample frequency.
	 *
	 * This method has special cases for the standard rates of 11025 and 22050 kHz,
	 * which due to limitations of the format, cannot be encoded exactly in a VOC
	 * file. As a consequence, many game files have sound data sampled with those
	 * rates, but the VOC marks them incorrectly as 11111 or 22222 kHz. This code
	 * works around that and "unrounds" the sampling rates.
	 */
	uint32_t getSampleRateFromVOCRate(uint32_t vocSR);

	std::istream &_stream;
};

}

#endif // EASTWOOD_VOCFILE_H
