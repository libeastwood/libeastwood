// TODO: This is *very* crude for now, need to figure out some neat way for
// 	 python to deal with C++ streams ...
#include <istream>
#include <sstream>
#include "eastwood/StdDef.h"

#include "pyeastwood.h"
#include <structmember.h>

#include "eastwood/Exception.h"
#include "eastwood/EmcFileAssemble.h"
#include "eastwood/EmcFileDisassemble.h"

#include "pyemcfile.h"

using namespace eastwood;

static int
EmcFile_init(Py_EmcFile *self, PyObject *args)
{
    Py_buffer pdata;
    int mode;
    if (!PyArg_ParseTuple(args, "y*C", &pdata, &mode))
	return -1;

    if (mode != 'a' && mode != 'd') {
        PyBuffer_Release(&pdata);
        PyErr_SetString(PyExc_ValueError, "expected mode 'a' or 'd'");
        return -1;
    }
    self->mode = static_cast<char>(mode);
    self->input = new std::istream(new std::stringbuf(std::string(reinterpret_cast<char*>(pdata.buf), pdata.len)));
    if(!self->input->good()) {
	PyErr_SetFromErrno(PyExc_IOError);
	goto error;
    }

    self->output = new std::ostream(new std::stringbuf());
    if(!self->output->good()) {
	PyErr_SetFromErrno(PyExc_IOError);
	goto error;
    }

    try {
	switch(self->mode) {
	    case 'a':
		self->emcFile = new EmcFileAssemble(*self->input, *self->output);
		break;
	    case 'd':
		self->emcFile = new EmcFileDisassemble(*self->input, *self->output);
		break;
	    default:
		PyErr_Format(PyExc_ValueError, "invalid mode: %c!", self->mode);
		goto error;
		break;
	}

	if(!self->emcFile->execute()) {
	    PyErr_Format(PyExc_ValueError, "Failed at line: %lu!", self->emcFile->labelCountGet());
	    goto error;
	}
    } catch(Exception e) {
	PyErr_Format(PyExc_Exception, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
	goto error;
    }

    switch(self->emcFile->type()) {
	case script_BUILD:
	    self->type = PyUnicode_FromString("BUILD");
	    break;
	case script_UNIT:
	    self->type = PyUnicode_FromString("UNIT");
	    break;
	case script_TEAM:
	    self->type = PyUnicode_FromString("TEAM");
	    break;
	default:
	    PyErr_Format(PyExc_TypeError, "invalid type: %d!", self->emcFile->type());
	    goto error;
	    break;
    }

    PyBuffer_Release(&pdata);
    return 0;

error:
    PyBuffer_Release(&pdata);
    return -1;
}

static PyObject *
EmcFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_EmcFile *self = (Py_EmcFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->input = nullptr;
    self->output = nullptr;
    self->emcFile = nullptr;
    self->mode = 0;
    self->type = nullptr;

    return (PyObject *)self;
}

static void
EmcFile_dealloc(Py_EmcFile *self)
{
    if(self->emcFile)
    	delete self->emcFile;
    if(self->input) {
	delete self->input->rdbuf();
    	delete self->input;
    }
    if(self->output) {
	delete self->output->rdbuf();
    	delete self->output;
    }
    Py_XDECREF(self->type);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *
EmcFile_get(Py_EmcFile *self)
{
    std::string buf = ((std::stringbuf*)self->output->rdbuf())->str();
    return PyBytes_FromStringAndSize(buf.c_str(), buf.size());
}

static PyMethodDef EmcFile_methods[] = {
    {"get", (PyCFunction)EmcFile_get, METH_NOARGS, nullptr},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};

static PyMemberDef EmcFile_members[] = {
    {const_cast<char*>("mode"), T_CHAR, offsetof(Py_EmcFile, mode), READONLY, nullptr},
    {const_cast<char*>("type"), T_OBJECT, offsetof(Py_EmcFile, type), READONLY, nullptr},
    {nullptr, 0, 0, 0, nullptr}
};

PyTypeObject EmcFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.EmcFile";
    type.tp_basicsize = sizeof(Py_EmcFile);
    type.tp_dealloc = (destructor)EmcFile_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE;
    type.tp_methods = EmcFile_methods;
    type.tp_members = EmcFile_members;
    type.tp_init = (initproc)EmcFile_init;
    type.tp_alloc = EmcFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
