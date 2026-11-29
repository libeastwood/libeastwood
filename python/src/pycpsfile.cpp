#include <memory>
#include <sstream>
#include <stdexcept>
#include "pyeastwood.h"

#include "eastwood/StdDef.h"
#include "eastwood/CpsFile.h"
#include "eastwood/Exception.h"
#include "eastwood/Palette.h"

#include "pycpsfile.h"
#include "pypalette.h"
#include "pysurface.h"

using namespace eastwood;

PyDoc_STRVAR(CpsFile_init__doc__,
"CpsFile(data [, palette]) -> CpsFile object\n\
\n\
Creates a CpsFile from data using palette specified.\n\
If no palette specified, try using embedded palette if present.\n\
");

static int
CpsFile_init(Py_CpsFile *self, PyObject *args)
{
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    PyObject *palObject = nullptr;
    if (!PyArg_ParseTuple(args, "y*|O", &data.view, &palObject))
        return -1;

    const Palette *providedPalette = nullptr;
    if (palObject) {
        if (!PyObject_TypeCheck(palObject, &Palette_Type)) {
            PyErr_SetString(PyExc_TypeError, "If given, second argument must be a Palette object");
            return -1;
        }
        providedPalette = reinterpret_cast<Py_Palette*>(palObject)->palette;
        if (!providedPalette) {
            PyErr_SetString(PyExc_ValueError, "Palette is not initialized");
            return -1;
        }
    }

    try {
        // CpsFile borrows the stream to read pixels in getSurface().
        auto stream = std::make_unique<std::istringstream>(
            std::string(static_cast<const char*>(data.view.buf),
                        static_cast<std::size_t>(data.view.len)), std::ios::binary);
        auto decoder = std::make_unique<CpsFile>(*stream,
            providedPalette ? *providedPalette : Palette(0));

        delete self->cpsFile;
        delete self->stream;
        self->stream = stream.release();
        self->cpsFile = decoder.release();
        return 0;
    } catch (const Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(), error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return -1;
}

static PyObject *
CpsFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_CpsFile *self = (Py_CpsFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->cpsFile = nullptr;
    self->stream = nullptr;

    return (PyObject *)self;
}

static void
CpsFile_dealloc(Py_CpsFile *self)
{
    delete self->cpsFile;
    delete self->stream;
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyDoc_STRVAR(CpsFile_getSurface__doc__,
"getSurface() -> Surface object\n\
\n\
Returns a Surface object.\n\
");

static PyObject *
CpsFile_getSurface(Py_CpsFile *self)
{
    if (!self->cpsFile) {
        PyErr_SetString(PyExc_RuntimeError, "CpsFile is not initialized");
        return nullptr;
    }

    try {
        return Surface_wrap(new Surface(self->cpsFile->getSurface()));
    } catch (const Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(), error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return nullptr;
}

static PyMethodDef CpsFile_methods[] = {
    {"getSurface", (PyCFunction)CpsFile_getSurface, METH_NOARGS, CpsFile_getSurface__doc__},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};


PyTypeObject CpsFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.CpsFile";
    type.tp_basicsize = sizeof(Py_CpsFile);
    type.tp_dealloc = (destructor)CpsFile_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE;
    type.tp_doc = CpsFile_init__doc__;
    type.tp_methods = CpsFile_methods;
    type.tp_init = (initproc)CpsFile_init;
    type.tp_alloc = CpsFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
