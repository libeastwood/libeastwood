#ifndef EASTWOOD_PYTHON_PYEMCFILE_H
#define EASTWOOD_PYTHON_PYEMCFILE_H

extern PyTypeObject EmcFile_Type;

struct Py_EmcFile {
    PyObject_HEAD
    PyObject *result;
    char mode;
    PyObject *type;
};

#endif // EASTWOOD_PYTHON_PYEMCFILE_H
