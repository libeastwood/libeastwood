#ifndef EASTWOOD_PYTHON_PYSURFACE_H
#define EASTWOOD_PYTHON_PYSURFACE_H

#include "eastwood/Surface.h"

struct Py_Surface {
    PyObject_HEAD
    eastwood::Surface *surface;
    uint16_t width,
	     height;
    uint8_t bpp;
};

extern PyTypeObject Surface_Type;
PyObject *Surface_wrap(eastwood::Surface *surface);

#endif // EASTWOOD_PYTHON_PYSURFACE_H
