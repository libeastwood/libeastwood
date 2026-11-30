#include <memory>
#include <sstream>
#include <stdexcept>
#include <version>
#if defined(__cpp_lib_spanstream)
#include <spanstream>
#endif
#include "pyeastwood.h"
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
        // Keep the stream alive for the native Decode base. Only exact
        // bytes are safe to pin without changing the input snapshot semantics.
        PyObject* streamBytes = nullptr;
        std::unique_ptr<std::istream> stream;
        const auto* bytes = static_cast<const char*>(data.view.buf);
        const auto length = static_cast<std::size_t>(data.view.len);
#if defined(__cpp_lib_spanstream)
        if (PyBytes_CheckExact(data.view.obj)) {
            stream = std::make_unique<std::ispanstream>(
                std::span(bytes, length));
            streamBytes = data.view.obj;
        }
#endif
        if (!stream)
            stream = std::make_unique<std::istringstream>(
                std::string(bytes, length), std::ios::binary);
        auto decoder = std::make_unique<WsaFile>(*stream, *palette,
            firstFrame ? *firstFrame : Surface{});
        const auto size = decoder->size();
        const auto fpms = decoder->getFramesPer1024ms();
        Py_XINCREF(streamBytes);
        delete self->wsaFile;
        delete self->stream;
        Py_XDECREF(self->streamBytes);
        self->stream = stream.release();
        self->streamBytes = streamBytes;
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
    self->streamBytes = nullptr;
    self->size = 0;
    self->fpms = 0;

    return (PyObject *)self;
}

static void
WsaFile_dealloc(Py_WsaFile *self)
{
    delete self->wsaFile;
    delete self->stream;
    Py_XDECREF(self->streamBytes);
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

static PyMethodDef WsaFile_methods[] = {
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
