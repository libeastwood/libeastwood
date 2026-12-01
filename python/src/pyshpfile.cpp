#include <sstream>
#include <memory>
#include <stdexcept>
#include "pyeastwood.h"
#include "pyinputstream.h"
#include <structmember.h>

#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"
#include "eastwood/ShpFile.h"
#include "eastwood/Palette.h"

#include "pyshpfile.h"
#include "pypalette.h"
#include "pysurface.h"

using namespace eastwood;

PyDoc_STRVAR(ShpFile_init__doc__,
"ShpFile(data, palette) -> ShpFile object\n\
\n\
Creates a ShpFile from data using palette specified.\n\
");

static int
ShpFile_init(Py_ShpFile *self, PyObject *args)
{
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    PyObject *palObject = nullptr;
    if (!PyArg_ParseTuple(args, "y*O", &data.view, &palObject))
        return -1;
    if (!PyObject_TypeCheck(palObject, &Palette_Type)) {
        PyErr_SetString(PyExc_TypeError, "Second argument must be a Palette object");
        return -1;
    }
    const auto* palette = reinterpret_cast<Py_Palette*>(palObject)->palette;
    if (!palette) {
        PyErr_SetString(PyExc_ValueError, "Palette is not initialized");
        return -1;
    }

    try {
        // SHP retains the stream for later frame reads.
        auto stream = pyEastwood::openInputStream(data.view);
        auto decoder = std::make_unique<ShpFile>(*stream, *palette);
        const auto size = decoder->size();
        delete self->shpFile;
        delete self->stream;
        self->stream = stream.release();
        self->shpFile = decoder.release();
        self->size = size;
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
ShpFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_ShpFile *self = (Py_ShpFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->shpFile = nullptr;
    self->stream = nullptr;

    return (PyObject *)self;
}

static void
ShpFile_dealloc(Py_ShpFile *self)
{
    delete self->shpFile;
    delete self->stream;
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyDoc_STRVAR(ShpFile_getSurface__doc__,
"getSurface(index) -> Surface object\n\
\n\
Returns a Surface object from index.\n\
");

static PyObject *
ShpFile_getSurface(Py_ShpFile *self, PyObject *args)
{
    uint16_t index;
    Surface *surface;
    if (!PyArg_ParseTuple(args, "H", &index))
	return nullptr;

    if (!self->shpFile) {
        PyErr_SetString(PyExc_RuntimeError, "ShpFile is not initialized");
        return nullptr;
    }

    try {
    	surface = new Surface(self->shpFile->getSurface(index));
    } catch(Exception e) {
	PyErr_Format(PyExc_Exception, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
	return nullptr;
    } catch(std::out_of_range e) {
	PyErr_SetString(PyExc_IndexError, "ShpFile index out of range");
	return nullptr;
    }

    PyObject *pysurface = Surface_wrap(surface);
    return pysurface;
}

PyDoc_STRVAR(ShpFile_getSurfaceArray__doc__,
"getSurface(w,h, tiles) -> Surface object\n\
\n\
Returns a Surface of w*h surfaces from the indexes in the tiles tuple.\n\
");

static PyObject *
ShpFile_getSurfaceArray(Py_ShpFile *self, PyObject *args)
{
    PyObject *array = nullptr;
    uint8_t x = 0,
	    y = 0;
    Surface *surface;
    if (!PyArg_ParseTuple(args, "BBO", &x, &y, &array))
	return nullptr;
    if(!PyTuple_Check(array)) {
	PyErr_SetString(PyExc_TypeError, "Third argument must be a tuple!");
	return nullptr;
    }
    const Py_ssize_t count = PyTuple_GET_SIZE(array);
    if (!x || !y || count != x * y) {
        PyErr_SetString(PyExc_ValueError, "expected exactly width * height tiles");
        return nullptr;
    }
    std::vector<uint32_t> tiles(count);
    for (Py_ssize_t i = 0; i < count; ++i) {
        const auto value = PyLong_AsUnsignedLong(PyTuple_GET_ITEM(array, i));
        if (PyErr_Occurred())
            return nullptr;
        if (value > UINT32_MAX) {
            PyErr_SetString(PyExc_OverflowError, "tile index does not fit in 32 bits");
            return nullptr;
        }
        tiles[i] = static_cast<uint32_t>(value);
    }

    if (!self->shpFile) {
        PyErr_SetString(PyExc_RuntimeError, "ShpFile is not initialized");
        return nullptr;
    }

    try {
        surface = new Surface(self->shpFile->getSurfaceArray(x,y, tiles.data()));
    } catch(Exception e) {
	PyErr_Format(PyExc_Exception, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
	return nullptr;
    } catch(std::out_of_range e) {
	PyErr_SetString(PyExc_IndexError, "ShpFile index out of range");
	return nullptr;
    }

    PyObject *pysurface = Surface_wrap(surface);
    return pysurface;
}

PyDoc_STRVAR(ShpFile_saveDuneSHP__doc__,
"saveDuneSHP(frames) -> bytes\n"
"\n"
"Write a sequence of indexed Surface objects as a Dune II SHP.\n"
"The palette is not embedded; keep it separately for decoding.\n");

static PyObject*
ShpFile_saveDuneSHP(PyObject*, PyObject* frames)
{
    const auto release = [](PyObject* value) { Py_DECREF(value); };
    std::unique_ptr<PyObject, decltype(release)> sequence(
        PySequence_Fast(frames, "frames must be a sequence of Surface objects"), release);
    if (!sequence)
        return nullptr;
    const auto count = PySequence_Fast_GET_SIZE(sequence.get());
    constexpr Py_ssize_t maxFrames = 16382; // First wide SHP offset fits a 16-bit word.
    if (count == 0 || count > maxFrames) {
        PyErr_SetString(PyExc_ValueError, "Unsupported Dune II SHP frame count");
        return nullptr;
    }

    try {
        std::vector<Surface> surfaces;
        surfaces.reserve(static_cast<std::size_t>(count));
        for (Py_ssize_t i = 0; i < count; ++i) {
            PyObject* object = PySequence_Fast_GET_ITEM(sequence.get(), i);
            if (!PyObject_TypeCheck(object, &Surface_Type)) {
                PyErr_Format(PyExc_TypeError, "frames[%zd] must be a Surface object", i);
                return nullptr;
            }
            const auto* surface = reinterpret_cast<const Py_Surface*>(object)->surface;
            if (!surface || surface->bpp() != 8 || surface->height() > 255) {
                PyErr_Format(PyExc_ValueError, "frames[%zd] must be an indexed SHP surface", i);
                return nullptr;
            }
            surfaces.emplace_back(*surface);
        }

        std::ostringstream output(std::ios::binary);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        if (!ShpFile::saveDuneSHP(output, surfaces)) {
            PyErr_SetString(PyExc_OSError, "Could not encode complete SHP output");
            return nullptr;
        }
        const auto bytes = output.view();
        if (bytes.size() > static_cast<std::size_t>(PY_SSIZE_T_MAX)) {
            PyErr_SetString(PyExc_OverflowError, "SHP output is too large for Python bytes");
            return nullptr;
        }
        return PyBytes_FromStringAndSize(bytes.data(), static_cast<Py_ssize_t>(bytes.size()));
    } catch (const Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(), error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::ios_base::failure& error) {
        PyErr_SetString(PyExc_OSError, error.what());
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return nullptr;
}

static PyMethodDef ShpFile_methods[] = {
    {"saveDuneSHP", ShpFile_saveDuneSHP, METH_O | METH_STATIC, ShpFile_saveDuneSHP__doc__},
    {"getSurface", (PyCFunction)ShpFile_getSurface, METH_VARARGS, ShpFile_getSurface__doc__},
    {"getSurfaceArray", (PyCFunction)ShpFile_getSurfaceArray, METH_VARARGS, ShpFile_getSurfaceArray__doc__},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};

static PyMemberDef ShpFile_members[] = {
    {const_cast<char*>("size"), T_USHORT, offsetof(Py_ShpFile, size), READONLY, nullptr},
    {nullptr, 0, 0, 0, nullptr}
};

PyTypeObject ShpFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.ShpFile";
    type.tp_basicsize = sizeof(Py_ShpFile);
    type.tp_dealloc = (destructor)ShpFile_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE;
    type.tp_doc = ShpFile_init__doc__;
    type.tp_methods = ShpFile_methods;
    type.tp_members = ShpFile_members;
    type.tp_init = (initproc)ShpFile_init;
    type.tp_alloc = ShpFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
