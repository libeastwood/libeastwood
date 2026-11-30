#include <iostream>
#include <string>
#include <vector>

#include "eastwood/StdDef.h"

#include "eastwood/CpsFile.h"
#include "eastwood/Exception.h"
#include "eastwood/Log.h"
#include "eastwood/PalFile.h"

namespace eastwood {

CpsFile::CpsFile(std::istream &stream, Palette palette) :
    Decode(stream, 320, 200, palette), _format(UNCOMPRESSED)
{
    const auto declaredSize = readU16LE();
    if(static_cast<uint16_t>(declaredSize + _stream.gcount()) != streamSize())
	throw(Exception(LOG_ERROR, __FUNCTION__, "Invalid file size"));

    _format = static_cast<compressionFormat>(readU16LE());
    switch(_format) {
	case UNCOMPRESSED:
	case FORMAT_80:
	    break;
	case FORMAT_LBM:
	    throw(Exception(LOG_ERROR, __FUNCTION__, "LBM format support not implemented"));
	default:
	    throw(Exception(LOG_ERROR, __FUNCTION__, "Format not supported: %x", _format));
    }

    const auto imageSize = readU16LE();
    if(imageSize + readU16LE() != _width*_height)
	throw(Exception(LOG_ERROR, __FUNCTION__, "Invalid image size"));

    if(readU16LE() == 768){
	LOG_DEBUG("%s", "CPS has embedded palette");
	if(palette)
	    _stream.ignore(768);
	else {
    	    PalFile pal(_stream);
    	    _palette = pal.getPalette();
	}
    }
    else if(!_palette)
	throw(Exception(LOG_ERROR, __FUNCTION__, "No palette provided as argument or embedded in CPS"));
}

CpsFile::~CpsFile()
{	
}

Surface CpsFile::getSurface()
{
    Surface picture(_width, _height, 8, _palette);
    auto pixels = picture.pixels();

    switch (_format) {
        case UNCOMPRESSED:
            if (!_stream.read(reinterpret_cast<char *>(pixels.data()),
                              static_cast<std::streamsize>(pixels.size())))
                throw Exception(LOG_ERROR, __FUNCTION__, "Incomplete CPS image data");
            break;
        case FORMAT_80:
            if (decode80Size(_stream, pixels) != pixels.size())
                throw Exception(LOG_ERROR, __FUNCTION__, "Incorrect CPS decoded image size");
            break;
        case FORMAT_LBM:
            throw Exception(LOG_ERROR, __FUNCTION__, "LBM format not yet supported");
        default:
            throw Exception(LOG_ERROR, __FUNCTION__, "Unknown format");
    }
    return picture;
}

}
