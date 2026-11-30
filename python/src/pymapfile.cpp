#include <memory>
#include <sstream>
#include "pyeastwood.h"

#include "eastwood/Exception.h"

#include "pymapfile.h"

using namespace eastwood;

PyDoc_STRVAR(MapFile_init__doc__,
"MapFile(data) -> MapFile object\n\
\n\
Creates a MapFile from data.\n\
");

static int
MapFile_init(Py_MapFile *self, PyObject *args)
{
    Py_buffer pdata;
    if (!PyArg_ParseTuple(args, "y*", &pdata))
        return -1;

    std::string bytes;
    try {
        if (pdata.len)
            bytes.assign(static_cast<const char *>(pdata.buf), pdata.len);
    } catch (const std::bad_alloc &) {
        PyBuffer_Release(&pdata);
        PyErr_NoMemory();
        return -1;
    }
    PyBuffer_Release(&pdata);

    std::unique_ptr<std::shared_ptr<MapState>> state;
    try {
        std::istringstream stream(std::move(bytes));
        state = std::make_unique<std::shared_ptr<MapState>>(std::make_shared<MapState>(stream));
    } catch (const Exception &e) {
        PyErr_Format(PyExc_ValueError, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
        return -1;
    } catch (const std::bad_alloc &) {
        PyErr_NoMemory();
        return -1;
    }

    delete self->state;
    self->state = state.release();
    return 0;
}

static PyObject *
makeMapTuple(const MapFile &map)
{
    PyObject *table = PyTuple_New(map.size());
    if (!table)
        return nullptr;
    for (std::size_t i = 0; i < map.size(); ++i) {
        const auto &tiles = map[i];
        PyObject *row = PyTuple_New(tiles.size());
        if (!row) {
            Py_DECREF(table);
            return nullptr;
        }
        PyTuple_SET_ITEM(table, i, row);
        for (std::size_t j = 0; j < tiles.size(); ++j) {
            PyObject *tile = PyLong_FromUnsignedLong(tiles[j]);
            if (!tile) {
                Py_DECREF(table);
                return nullptr;
            }
            PyTuple_SET_ITEM(row, j, tile);
        }
    }

    return table;
}

static PyObject *
MapFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_MapFile *self = (Py_MapFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->state = nullptr;

    return (PyObject *)self;
}

static void
MapFile_dealloc(Py_MapFile *self)
{
    delete self->state;
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject*
MapFile_subscript(Py_MapFile *self, PyObject *item)
{
    if (!self->state) {
        PyErr_SetString(PyExc_ValueError, "MAP is not initialized");
        return nullptr;
    }

    // Keep this snapshot alive across Python allocation and __index__ calls,
    // either of which can reinitialize the same Python object.
    const auto state = *self->state;
    if (!state->tuple) {
        PyObject *table = makeMapTuple(state->map);
        if (!table)
            return nullptr;
        if (!state->tuple)
            state->tuple = table;
        else
            Py_DECREF(table);
    }

    return PyObject_GetItem(state->tuple, item);
}

static Py_ssize_t
MapFile_length(Py_MapFile *self)
{
    return self->state ? (*self->state)->map.size() : 0;
}

static PyMappingMethods MapFile_as_mapping = {
    (lenfunc)MapFile_length,
    (binaryfunc)MapFile_subscript,
    0
};

PyTypeObject MapFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.MapFile";
    type.tp_basicsize = sizeof(Py_MapFile);
    type.tp_dealloc = (destructor)MapFile_dealloc;
    type.tp_as_mapping = &MapFile_as_mapping;
    type.tp_flags = Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE;
    type.tp_doc = MapFile_init__doc__;
    type.tp_init = (initproc)MapFile_init;
    type.tp_alloc = MapFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
