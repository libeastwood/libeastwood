#ifndef EASTWOOD_PYTHON_PYPAKFILE_H
#define EASTWOOD_PYTHON_PYPAKFILE_H

#include <fstream>

#include "eastwood/PakFile.h"
#include "pyeastwood.h"

extern PyTypeObject PakFile_Type;

struct Py_PakFile {
    PyObject_HEAD
    std::fstream *stream;
    eastwood::PakFile *pakFile;
    std::filesystem::path *archivePath;
    std::ios_base::openmode mode;
    bool readOnly;
};

#endif // EASTWOOD_PYTHON_PYPAKFILE_H
