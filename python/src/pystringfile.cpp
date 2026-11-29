#include <memory>
#include <sstream>
#include <stdexcept>

#include "eastwood/StdDef.h"

#include "pyeastwood.h"
#include <structmember.h>

#include "eastwood/Exception.h"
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
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    if (!PyArg_ParseTuple(args, "y*", &data.view))
        return -1;

    try {
        // StringFile reads its input completely during construction.
        std::istringstream stream(std::string(static_cast<const char*>(data.view.buf),
                                              static_cast<std::size_t>(data.view.len)),
                                  std::ios::binary);
        auto replacement = std::make_unique<StringFile>(stream);
        delete self->stringFile;
        self->stringFile = replacement.release();
        self->size = self->stringFile->size();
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
StringFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_StringFile *self = (Py_StringFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->stringFile = nullptr;
    self->size = 0;

    return (PyObject *)self;
}

static void
StringFile_dealloc(Py_StringFile *self)
{
    delete self->stringFile;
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
    uint16_t missionType = MISSION_INVALID;

    if(!PyArg_ParseTuple(args, "HH", &mission, &missionType))
	return nullptr;

    if(missionType >= MISSION_INVALID) {
	PyErr_SetString(PyExc_TypeError, "If given, second argument must be a valid mission type");
	return nullptr;
    }

    if (!self->stringFile) {
        PyErr_SetString(PyExc_RuntimeError, "StringFile is not initialized");
        return nullptr;
    }

    try {
        const auto& str = self->stringFile->getString(mission, static_cast<MissionType>(missionType));
        return PyUnicode_DecodeLatin1(str.data(), str.size(), nullptr);
    } catch (const std::out_of_range&) {
        PyErr_SetString(PyExc_IndexError, "StringFile index out of range");
        return nullptr;
    }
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

    if(!PyArg_ParseTuple(args, "H", &index))
	return nullptr;

    if (!self->stringFile) {
        PyErr_SetString(PyExc_RuntimeError, "StringFile is not initialized");
        return nullptr;
    }

    try {
        const auto& str = self->stringFile->getString(index);
        return PyUnicode_DecodeLatin1(str.data(), str.size(), nullptr);
    } catch (const std::out_of_range&) {
        PyErr_SetString(PyExc_IndexError, "StringFile index out of range");
        return nullptr;
    }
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
