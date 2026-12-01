#include <memory>
#include <stdexcept>
#include "pyeastwood.h"
#include "pyinputstream.h"
#include "pyframewriter.h"
#include <structmember.h>

#include "eastwood/StdDef.h"
#include "eastwood/WsaFile.h"
#include "eastwood/Exception.h"
#include "eastwood/Palette.h"

#include "pywsafile.h"
#include "pypalette.h"
#include "pysurface.h"

using namespace eastwood;

PyDoc_STRVAR(WsaFile_init__doc__,
"WsaFile(data, palette [, firstframe]) -> WsaFile object\n\
\n\
Creates a WsaFile from data using palette specified.\n\
If firstframe argument is given, it will act as the first frame\n\
");

static int
WsaFile_init(Py_WsaFile *self, PyObject *args)
{
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    PyObject *palObject = nullptr, *frameObject = nullptr;
    if (!PyArg_ParseTuple(args, "y*O|O", &data.view, &palObject, &frameObject))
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
    const Surface* firstFrame = nullptr;
    if (frameObject) {
        if (!PyObject_TypeCheck(frameObject, &Surface_Type)) {
            PyErr_SetString(PyExc_TypeError, "If given, third argument must be a Surface object");
            return -1;
        }
        firstFrame = reinterpret_cast<Py_Surface*>(frameObject)->surface;
        if (!firstFrame) {
            PyErr_SetString(PyExc_ValueError, "Surface is not initialized");
            return -1;
        }
    }

    try {
        // The decoder borrows this stream, including for deferred reads.
        auto stream = pyEastwood::openInputStream(data.view);
        auto decoder = std::make_unique<WsaFile>(*stream, *palette,
            firstFrame ? *firstFrame : Surface{});
        const auto size = decoder->size();
        const auto fpms = decoder->getFramesPer1024ms();
        delete self->wsaFile;
        delete self->stream;
        self->stream = stream.release();
        self->wsaFile = decoder.release();
        self->size = size;
        self->fpms = fpms;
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
WsaFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_WsaFile *self = (Py_WsaFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->wsaFile = nullptr;
    self->stream = nullptr;
    self->size = 0;
    self->fpms = 0;

    return (PyObject *)self;
}

static void
WsaFile_dealloc(Py_WsaFile *self)
{
    delete self->wsaFile;
    delete self->stream;
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyDoc_STRVAR(WsaFile_getSurface__doc__,
"getSurface(index) -> Surface object\n\
\n\
Returns a Surface object at index.\n\
");

static PyObject *
WsaFile_getSurface(Py_WsaFile *self, PyObject *args)
{
    uint16_t index;
    Surface *surface = nullptr;
    if (!PyArg_ParseTuple(args, "H", &index))
	return nullptr;

    if (!self->wsaFile) {
        PyErr_SetString(PyExc_RuntimeError, "WsaFile is not initialized");
        return nullptr;
    }

    try {
    	surface = new Surface(self->wsaFile->getSurface(index));
    } catch (const std::out_of_range &) {
	PyErr_SetString(PyExc_IndexError, "WsaFile index out of range");
	return nullptr;
    } catch (const Exception &error) {
        PyErr_SetString(PyExc_ValueError, error.getMessage().c_str());
        return nullptr;
    } catch (const std::bad_alloc &) {
        return PyErr_NoMemory();
    }
    PyObject *pysurface = Surface_wrap(surface);
    return pysurface;
}

PyDoc_STRVAR(WsaFile_saveDuneWSA__doc__,
"saveDuneWSA(frames) -> bytes\n"
"\n"
"Write equally sized indexed Surface frames as an original Dune II WSA.\n"
"The palette is external; no loop-back delta is written.\n");

static PyObject*
WsaFile_saveDuneWSA(PyObject*, PyObject* frames)
{
    return pyEastwood::writeIndexedFrames(frames, "WSA", 16379, 65535, WsaFile::saveDuneWSA);
}

static PyMethodDef WsaFile_methods[] = {
    {"saveDuneWSA", WsaFile_saveDuneWSA, METH_O | METH_STATIC, WsaFile_saveDuneWSA__doc__},
    {"getSurface", (PyCFunction)WsaFile_getSurface, METH_VARARGS, WsaFile_getSurface__doc__},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};

static PyMemberDef WsaFile_members[] = {
    {const_cast<char*>("size"), T_USHORT, offsetof(Py_WsaFile, size), READONLY, nullptr},
    {const_cast<char*>("fpms"), T_UINT, offsetof(Py_WsaFile, fpms), READONLY, nullptr},
    {nullptr, 0, 0, 0, nullptr}
};

PyTypeObject WsaFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.WsaFile";
    type.tp_basicsize = sizeof(Py_WsaFile);
    type.tp_dealloc = (destructor)WsaFile_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE;
    type.tp_doc = WsaFile_init__doc__;
    type.tp_methods = WsaFile_methods;
    type.tp_members = WsaFile_members;
    type.tp_init = (initproc)WsaFile_init;
    type.tp_alloc = WsaFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
