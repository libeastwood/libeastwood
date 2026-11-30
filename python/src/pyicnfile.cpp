#include <memory>
#include <sstream>
#include <stdexcept>
#include "pyeastwood.h"
#include <structmember.h>

#include "eastwood/StdDef.h"
#include "eastwood/IcnFile.h"
#include "eastwood/Exception.h"
#include "eastwood/Palette.h"

#include "pyicnfile.h"
#include "pymapfile.h"
#include "pypalette.h"
#include "pysurface.h"

using namespace eastwood;

PyDoc_STRVAR(IcnFile_init__doc__,
"IcnFile(data [, palette [, map]]) -> IcnFile object\n\
\n\
Creates an IcnFile from data with an optional palette and tile map.\n\
");

static int
IcnFile_init(Py_IcnFile *self, PyObject *args)
{
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    PyObject *palObject = nullptr;
    PyObject *mapObject = nullptr;
    if (!PyArg_ParseTuple(args, "y*|OO", &data.view, &palObject, &mapObject))
        return -1;

    if (palObject && !PyObject_TypeCheck(palObject, &Palette_Type)) {
        PyErr_SetString(PyExc_TypeError, "Second argument must be a Palette object");
        return -1;
    }
    if (mapObject && !PyObject_TypeCheck(mapObject, &MapFile_Type)) {
        PyErr_SetString(PyExc_TypeError, "Third argument must be a MapFile object");
        return -1;
    }

    const auto *map = mapObject ? reinterpret_cast<Py_MapFile*>(mapObject)->state : nullptr;
    if (mapObject && !map) {
        PyErr_SetString(PyExc_ValueError, "MapFile is not initialized");
        return -1;
    }

    try {
        // IcnFile consumes the stream and copies the palette and map.
        std::istringstream stream(std::string(static_cast<const char*>(data.view.buf),
                                              static_cast<std::size_t>(data.view.len)));
        std::unique_ptr<IcnFile> replacement;
        if (mapObject)
            replacement = std::make_unique<IcnFile>(stream,
                *reinterpret_cast<Py_Palette*>(palObject)->palette,
                (*map)->map);
        else if (palObject)
            replacement = std::make_unique<IcnFile>(stream,
                *reinterpret_cast<Py_Palette*>(palObject)->palette);
        else
            replacement = std::make_unique<IcnFile>(stream);

        delete self->icnFile;
        self->icnFile = replacement.release();
        self->size = self->icnFile->size();
        return 0;
    } catch (Exception& error) {
        PyErr_Format(PyExc_Exception, "%s: %s", error.getLocation().c_str(), error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return -1;
}

static PyObject *
IcnFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_IcnFile *self = (Py_IcnFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->icnFile = nullptr;

    return (PyObject *)self;
}

static void
IcnFile_dealloc(Py_IcnFile *self)
{
    delete self->icnFile;
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyDoc_STRVAR(IcnFile_getSurface__doc__,
"getSurface(index) -> Surface object\n\
\n\
Returns a Surface object from index.\n\
");

static PyObject *
IcnFile_getSurface(Py_IcnFile *self, PyObject *args)
{
    uint16_t index;
    Surface *surface;
    if (!PyArg_ParseTuple(args, "H", &index))
	return nullptr;

    try {
	surface = new Surface(self->icnFile->getSurface(index));
    } catch(Exception e) {
	PyErr_Format(PyExc_Exception, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
	return nullptr;
    } catch(std::out_of_range e) {
	PyErr_SetString(PyExc_IndexError, "IcnFile index out of range");
	return nullptr;
    }


    PyObject *pysurface = Surface_wrap(surface);
    return pysurface;
}

PyDoc_STRVAR(IcnFile_getTiles__doc__,
"getTiles(mapindex [, frameByFrame=False]) -> Surface object\n\
\n\
Returns a tiled Surface object from map index n.\n\
If frameByFrame is True, all different frames made out of the tiles will be made.\n\
");

static PyObject *
IcnFile_getTiles(Py_IcnFile *self, PyObject *args)
{
    bool frameByFrame = false;
    uint16_t index = 0;
    PyObject *pysurface = nullptr;
    Surface *tiles = nullptr;
    if (!PyArg_ParseTuple(args, "H|B", &index, &frameByFrame))
	return nullptr;

    try {
	tiles = new Surface(self->icnFile->getTiles(index, frameByFrame));
    } catch(Exception e) {
	PyErr_Format(PyExc_Exception, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
	return nullptr;
    } catch(std::out_of_range e) {
	PyErr_SetString(PyExc_IndexError, "IcnFile index out of range");
	return nullptr;
    }

    pysurface = Surface_wrap(tiles);
    return pysurface;
}

static PyMethodDef IcnFile_methods[] = {
    {"getSurface", (PyCFunction)IcnFile_getSurface, METH_VARARGS, IcnFile_getSurface__doc__},
    {"getTiles", (PyCFunction)IcnFile_getTiles, METH_VARARGS, IcnFile_getTiles__doc__},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};

static PyMemberDef IcnFile_members[] = {
    {const_cast<char*>("size"), T_USHORT, offsetof(Py_IcnFile, size), READONLY, nullptr},
    {nullptr, 0, 0, 0, nullptr}
};

PyTypeObject IcnFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.IcnFile";
    type.tp_basicsize = sizeof(Py_IcnFile);
    type.tp_dealloc = (destructor)IcnFile_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE;
    type.tp_doc = IcnFile_init__doc__;
    type.tp_methods = IcnFile_methods;
    type.tp_members = IcnFile_members;
    type.tp_init = (initproc)IcnFile_init;
    type.tp_alloc = IcnFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
