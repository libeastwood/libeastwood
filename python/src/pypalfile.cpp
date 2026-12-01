#include <exception>
#include <memory>
#include "pyeastwood.h"

#include "eastwood/Exception.h"
#include "eastwood/PalFile.h"

#include "pyinputstream.h"
#include "pypalfile.h"
#include "pypalette.h"

using namespace eastwood;

PyDoc_STRVAR(PalFile_init__doc__,
"PalFile(data, full_rgb=False): read 256 RGB colors.\n"
"Set full_rgb=True for 8-bit channels instead of the default 6-bit VGA channels.");

static int PalFile_init(PyObject* object, PyObject* args, PyObject* keywords)
{
    auto* self = reinterpret_cast<Py_PalFile*>(object);
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    int fullRgb = 0;
    static char dataName[] = "data", depthName[] = "full_rgb";
    static char* names[] = {dataName, depthName, nullptr};
    if (!PyArg_ParseTupleAndKeywords(args, keywords, "y*|p:PalFile", names, &data.view, &fullRgb))
        return -1;

    try {
        // PalFile consumes the stream during construction; it does not retain it.
        auto stream = pyEastwood::openInputStream(data.view);
        auto replacement = std::make_unique<PalFile>(*stream, fullRgb != 0);
        delete self->palFile;
        self->palFile = replacement.release();
        return 0;
    } catch (const Exception& error) {
        PyErr_SetString(PyExc_ValueError, error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return -1;
}

static PyObject *
PalFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_PalFile *self = (Py_PalFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->palFile = nullptr;

    return (PyObject *)self;
}

static void
PalFile_dealloc(Py_PalFile *self)
{
    delete self->palFile;
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyDoc_STRVAR(PalFile_getPalette__doc__,
"getPalette() -> Palette object\n\
\n\
Returns a Palette object.\n\
");

static PyObject *
PalFile_getPalette(Py_PalFile *self)
{
    if (!self->palFile) {
        PyErr_SetString(PyExc_RuntimeError, "PalFile is not initialized");
        return nullptr;
    }
    try {
        return Palette_wrap(new Palette(self->palFile->getPalette()));
    } catch (const std::bad_alloc &) {
        return PyErr_NoMemory();
    }
}

static PyMethodDef PalFile_methods[] = {
    {"getPalette", (PyCFunction)PalFile_getPalette, METH_NOARGS, PalFile_getPalette__doc__},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};
PyTypeObject PalFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.PalFile";
    type.tp_basicsize = sizeof(Py_PalFile);
    type.tp_dealloc = (destructor)PalFile_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE;
    type.tp_doc = PalFile_init__doc__;
    type.tp_methods = PalFile_methods;
    type.tp_init = PalFile_init;
    type.tp_alloc = PalFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
