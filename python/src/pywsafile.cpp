// TODO: This is *very* crude for now, need to figure out some neat way for
// 	 python to deal with C++ streams ...
#include <istream>
#include <sstream>
#include <iostream>
#include <stdexcept>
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
If lastframe argument is given, it will act as the first frame\n\
");

static int
WsaFile_init(Py_WsaFile *self, PyObject *args)
{
    Py_buffer pdata;
    PyObject *palObject = nullptr, *frameObject = nullptr;
    Surface firstFrame;
    if (!PyArg_ParseTuple(args, "y*O|O", &pdata, &palObject, &frameObject))
	return -1;

    self->stream = new std::istream(new std::stringbuf(std::string(reinterpret_cast<char*>(pdata.buf), pdata.len)));
    if(!self->stream->good()) {
	PyErr_SetFromErrno(PyExc_IOError);
	goto error;
    }
    if(!PyObject_TypeCheck(palObject, &Palette_Type)) {
	PyErr_SetString(PyExc_TypeError, "Second argument must be a Palette object");
	goto error;
    }
    if(frameObject) {
	if(!PyObject_TypeCheck(frameObject, &Surface_Type)) {
    	    PyErr_SetString(PyExc_TypeError, "If given, third argument must be a Surface object");
    	    goto error;
	}
	firstFrame = *((Py_Surface*)frameObject)->surface;
    }	

    try {
    	self->wsaFile = new WsaFile(*self->stream, *((Py_Palette*)palObject)->palette, firstFrame);
    } catch(Exception e) {
	PyErr_Format(PyExc_Exception, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
	goto error;
    }

    self->size = self->wsaFile->size();
    self->fpms = self->wsaFile->getFramesPer1024ms();

    PyBuffer_Release(&pdata);
    return 0;

error:
    PyBuffer_Release(&pdata);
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
    if(self->wsaFile)
    	delete self->wsaFile;
    if(self->stream) {
	delete self->stream->rdbuf();
    	delete self->stream;
    }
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
