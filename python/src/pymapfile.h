#ifndef EASTWOOD_PYTHON_PYMAPFILE_H
#define EASTWOOD_PYTHON_PYMAPFILE_H

#include <memory>

#include "eastwood/MapFile.h"

extern PyTypeObject MapFile_Type;

struct MapState {
    explicit MapState(std::istream &stream) : map(stream) {}
    ~MapState() { Py_XDECREF(tuple); }

    MapState(const MapState&) = delete;
    MapState& operator=(const MapState&) = delete;

    const eastwood::MapFile map;
    PyObject *tuple = nullptr;
};

struct Py_MapFile {
    PyObject_HEAD
    std::shared_ptr<MapState> *state;
};

#endif // EASTWOOD_PYTHON_PYMAPFILE_H
