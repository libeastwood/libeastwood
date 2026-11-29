// TODO: This is *very* crude for now, need to figure out some neat way for
// 	 python to deal with C++ streams ...
#include <istream>
#include <sstream>
#include "pyeastwood.h"
#include <structmember.h>

#include "eastwood/StdDef.h"
#include "eastwood/MapFile.h"

#include "pymapfile.h"
#include "pysurface.h"

using namespace eastwood;

PyDoc_STRVAR(MapFile_init__doc__,
"MapFile(data) -> MapFile object\n\
\n\
Creates a MapFile from data.\n\
");

static int
MapFile_init(Py_MapFile *self, PyObject *args)
{
    Py_buffer pdata;
    uint16_t size;
    if (!PyArg_ParseTuple(args, "y*", &pdata))
	return -1;

    self->stream = new std::istream(new std::stringbuf(std::string(reinterpret_cast<char*>(pdata.buf), pdata.len)));
    if(!self->stream->good()) {
	PyErr_SetFromErrno(PyExc_IOError);
	PyBuffer_Release(&pdata);
    	return -1;
    }

    self->mapFile = new MapFile(*self->stream);
    size = self->mapFile->size();
    self->tuple = PyTuple_New(size);
    for(uint16_t i = 0; i < size; i++) {
    	const std::vector<uint16_t> &mapRow = (*self->mapFile)[i];
	PyObject *row = PyTuple_New(mapRow.size());
	for(uint16_t j = 0; j < mapRow.size(); j++)
	    if(PyTuple_SetItem(row, j, Py_BuildValue("H", mapRow[j])))
		return -1;
	if(PyTuple_SetItem(self->tuple, i, row))
	    return -1;
    }

    PyBuffer_Release(&pdata);
    return 0;
}

static PyObject *
MapFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_MapFile *self = (Py_MapFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->stream = nullptr;
    self->mapFile = nullptr;
    self->tuple = nullptr;

    return (PyObject *)self;
}

static void
MapFile_dealloc(Py_MapFile *self)
{
    if(self->mapFile)
    	delete self->mapFile;
    if(self->stream) {
	delete self->stream->rdbuf();
    	delete self->stream;
    }
    Py_XDECREF(self->tuple);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject*
MapFile_subscript(Py_MapFile *self, PyObject *item)
{
    return PyTuple_Type.tp_as_mapping->mp_subscript(self->tuple, item);
}

static Py_ssize_t
MapFile_length(Py_MapFile *a)
{
    return PyTuple_Type.tp_as_mapping->mp_length(a->tuple);
}

static PyMappingMethods MapFile_as_mapping = {
    (lenfunc)MapFile_length,
    (binaryfunc)MapFile_subscript,
    0
};

PyTypeObject MapFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.MapFile";
    type.tp_basicsize = sizeof(Py_MapFile);
    type.tp_dealloc = (destructor)MapFile_dealloc;
    type.tp_as_mapping = &MapFile_as_mapping;
    type.tp_flags = Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE;
    type.tp_doc = MapFile_init__doc__;
    type.tp_init = (initproc)MapFile_init;
    type.tp_alloc = MapFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
