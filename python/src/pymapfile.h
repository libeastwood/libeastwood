#ifndef EASTWOOD_PYTHON_PYMAPFILE_H
#define EASTWOOD_PYTHON_PYMAPFILE_H

#include "eastwood/MapFile.h"

extern PyTypeObject MapFile_Type;

struct Py_MapFile {
    PyObject_HEAD
    eastwood::MapFile *mapFile;
    PyObject *tuple;
};

#endif // EASTWOOD_PYTHON_PYMAPFILE_H
