#ifndef EASTWOOD_PYTHON_PYVOCFILE_H
#define EASTWOOD_PYTHON_PYVOCFILE_H

struct VocInput;

extern PyTypeObject VocFile_Type;

struct Py_VocFile {
    PyObject_HEAD
    VocInput *input;
};

#endif // EASTWOOD_PYTHON_PYVOCFILE_H
