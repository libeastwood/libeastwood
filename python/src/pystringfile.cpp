// TODO: This is *very* crude for now, need to figure out some neat way for
// 	 python to deal with C++ streams ...
#include <istream>
#include <sstream>
#include <stdexcept>

#include "eastwood/StdDef.h"

#include "pyeastwood.h"
#include <structmember.h>

#include "eastwood/StringFile.h"

#include "pystringfile.h"

using namespace eastwood;

PyDoc_STRVAR(StringFile_init__doc__,
"StringFile(data) -> StringFile object\n\
\n\
Creates a StringFile from data.\n\
");

static int
StringFile_init(Py_StringFile *self, PyObject *args)
{
    Py_buffer pdata;
    if (!PyArg_ParseTuple(args, "y*", &pdata))
	return -1;

    self->stream = new std::istream(new std::stringbuf(std::string(reinterpret_cast<char*>(pdata.buf), pdata.len)));
    if(!self->stream->good()) {
	PyErr_SetFromErrno(PyExc_IOError);
	goto error;
    }

    self->stringFile = new StringFile(*self->stream);
    self->size = self->stringFile->size();

    PyBuffer_Release(&pdata);
    return 0;

error:
    PyBuffer_Release(&pdata);
    return -1;
}

static PyObject *
StringFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_StringFile *self = (Py_StringFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->stream = nullptr;
    self->stringFile = nullptr;
    self->size = 0;

    return (PyObject *)self;
}

static void
StringFile_dealloc(Py_StringFile *self)
{
    if(self->stringFile)
    	delete self->stringFile;
    if(self->stream) {
	delete self->stream->rdbuf();
    	delete self->stream;
    }
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyDoc_STRVAR(StringFile_getMissionString__doc__,
"getString(n, m) -> string\n\
\n\
Get string n of missiontype m.\n\
For valid missiontypes, use MISSION_* constants.\n\
");

static PyObject *
StringFile_getMissionString(Py_StringFile *self, PyObject *args)
{
    uint16_t mission = 0;
    MissionType missionType = MISSION_INVALID;
    std::string str;

    if(!PyArg_ParseTuple(args, "HH", &mission, &missionType))
	return nullptr;

    if(missionType >= MISSION_INVALID) {
	PyErr_SetString(PyExc_TypeError, "If given, second argument must be a valid mission type");
	return nullptr;
    }

    try {
	str = self->stringFile->getString(mission, missionType);
    } catch(std::out_of_range e) {
	PyErr_SetString(PyExc_IndexError, "StringFile index out of range");
	return nullptr;
    }

    return PyUnicode_DecodeLatin1(str.data(), str.size(), nullptr);
}

PyDoc_STRVAR(StringFile_getString__doc__,
"getString(n) -> string\n\
\n\
Get string n.\n\
");

static PyObject *
StringFile_getString(Py_StringFile *self, PyObject *args)
{
    uint16_t index = 0;
    std::string str;

    if(!PyArg_ParseTuple(args, "H", &index))
	return nullptr;

    try {
	str = self->stringFile->getString(index);
    } catch(std::out_of_range e) {
	PyErr_SetString(PyExc_IndexError, "StringFile index out of range");
	return nullptr;
    }

    return PyUnicode_DecodeLatin1(str.data(), str.size(), nullptr);
}

static PyMethodDef StringFile_methods[] = {
    {"getMissionString", (PyCFunction)StringFile_getMissionString, METH_VARARGS, StringFile_getMissionString__doc__},
    {"getString", (PyCFunction)StringFile_getString, METH_VARARGS, StringFile_getString__doc__},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};

static PyMemberDef StringFile_members[] = {
    {const_cast<char*>("size"), T_USHORT, offsetof(Py_StringFile, size), READONLY, nullptr},
    {nullptr, 0, 0, 0, nullptr}
};

PyTypeObject StringFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.StringFile";
    type.tp_basicsize = sizeof(Py_StringFile);
    type.tp_dealloc = (destructor)StringFile_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE;
    type.tp_doc = StringFile_init__doc__;
    type.tp_methods = StringFile_methods;
    type.tp_members = StringFile_members;
    type.tp_init = (initproc)StringFile_init;
    type.tp_alloc = StringFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
