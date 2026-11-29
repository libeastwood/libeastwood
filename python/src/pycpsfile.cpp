// TODO: This is *very* crude for now, need to figure out some neat way for
// 	 python to deal with C++ streams ...
#include <istream>
#include <sstream>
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
    Py_buffer pdata;
    PyObject *palObject = nullptr;
    Palette palette(0);
    if (!PyArg_ParseTuple(args, "y*|O", &pdata, &palObject))
	return -1;

    self->stream = new std::istream(new std::stringbuf(std::string(reinterpret_cast<char*>(pdata.buf), pdata.len)));
    if(!self->stream->good()) {
	PyErr_SetFromErrno(PyExc_IOError);
	goto error;
    }
    if(palObject) {
    	if(!PyObject_TypeCheck(palObject, &Palette_Type)) {
	    PyErr_SetString(PyExc_TypeError, "If given, second argument must be a Palette object");
	    goto error;
 	}
	palette = *((Py_Palette*)palObject)->palette;
    }

    try {
    	self->cpsFile = new CpsFile(*self->stream, palette);
    } catch(Exception e) {
	PyErr_Format(PyExc_Exception, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
	goto error;
    }

    PyBuffer_Release(&pdata);
    return 0;

error:
    PyBuffer_Release(&pdata);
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
    if(self->cpsFile)
    	delete self->cpsFile;
    if(self->stream) {
	delete self->stream->rdbuf();
    	delete self->stream;
    }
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
    Surface *surface;
    try {
       surface = new Surface(self->cpsFile->getSurface());
    } catch(Exception e) {
	PyErr_Format(PyExc_Exception, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
	return nullptr;
    }
    PyObject *pysurface = Surface_wrap(surface);
    return pysurface;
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
