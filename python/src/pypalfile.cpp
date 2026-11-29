// TODO: This is *very* crude for now, need to figure out some neat way for
// 	 python to deal with C++ streams ...
#include <istream>
#include <fstream>
#include <sstream>
#include "pyeastwood.h"

#include "eastwood/PalFile.h"
#include "eastwood/StdDef.h"

#include "pypalfile.h"
#include "pypalette.h"

using namespace eastwood;

PyDoc_STRVAR(PalFile_init__doc__,
"PalFile(data) -> PalFile object\n\
\n\
Creates a PalpFile from data.\n\
");

static int
PalFile_init(Py_PalFile *self, PyObject *args)
{
    Py_buffer pdata;
    if (!PyArg_ParseTuple(args, "y*", &pdata))
	return -1;

    self->stream = new std::istream(new std::stringbuf(std::string(reinterpret_cast<char*>(pdata.buf), pdata.len)));
    if(!self->stream->good()) {
	PyErr_SetFromErrno(PyExc_IOError);
	PyBuffer_Release(&pdata);	
    	return -1;
    }

    self->palFile = new PalFile(*self->stream);

    PyBuffer_Release(&pdata);	
    return 0;
}

static PyObject *
PalFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_PalFile *self = (Py_PalFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->palFile = nullptr;
    self->stream = nullptr;

    return (PyObject *)self;
}

static void
PalFile_dealloc(Py_PalFile *self)
{
    if(self->palFile)
    	delete self->palFile;
    if(self->stream) {
	delete self->stream->rdbuf();
    	delete self->stream;
    }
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
    Palette *palette = new Palette(self->palFile->getPalette());
    PyObject *pypalette = Palette_wrap(palette);
    return pypalette;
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
    type.tp_init = (initproc)PalFile_init;
    type.tp_alloc = PalFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
