// TODO: This is *very* crude for now, need to figure out some neat way for
// 	 python to deal with C++ streams ...
#include <istream>
#include <sstream>
#include "pyeastwood.h"

#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"

#include "pysound.h"
#include "pyvocfile.h"

using namespace eastwood;

PyDoc_STRVAR(VocFile_init__doc__,
"VocFile(data) -> VocFile object\n\
\n\
Creates a VocFile from data.\n\
");

static int
VocFile_init(Py_VocFile *self, PyObject *args)
{
    Py_buffer pdata;
    if (!PyArg_ParseTuple(args, "y*", &pdata))
	return -1;

    self->stream = new std::istream(new std::stringbuf(std::string(reinterpret_cast<char*>(pdata.buf), pdata.len)));
    if(!self->stream->good()) {
	PyErr_SetFromErrno(PyExc_IOError);
	goto error;
    }

    try {
	self->vocFile = new VocFile(*self->stream);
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
VocFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_VocFile *self = (Py_VocFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->stream = nullptr;
    self->vocFile = nullptr;

    return (PyObject *)self;
}

static void
VocFile_dealloc(Py_VocFile *self)
{
    if(self->vocFile)
    	delete self->vocFile;
    if(self->stream) {
	delete self->stream->rdbuf();
    	delete self->stream;
    }
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyDoc_STRVAR(VocFile_getSound__doc__,
"getSound() -> Sound object\n\
\n\
Returns a Sound object.\n\
");

static PyObject *
VocFile_getSound(Py_VocFile *self)
{
    Sound *sound = new Sound(self->vocFile->getSound());
    PyObject *pysound = Sound_wrap(sound);
    return pysound;
}

static PyMethodDef VocFile_methods[] = {
    {"getSound", (PyCFunction)VocFile_getSound, METH_NOARGS, VocFile_getSound__doc__},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};


PyTypeObject VocFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.VocFile";
    type.tp_basicsize = sizeof(Py_VocFile);
    type.tp_dealloc = (destructor)VocFile_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE;
    type.tp_doc = VocFile_init__doc__;
    type.tp_methods = VocFile_methods;
    type.tp_init = (initproc)VocFile_init;
    type.tp_alloc = VocFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
