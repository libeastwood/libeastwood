#include <istream>
#include <ostream>
#include <sstream>
#include "pyeastwood.h"
#include <structmember.h>

#include "eastwood/StdDef.h"
#include "eastwood/Palette.h"

#include "pypalette.h"

using namespace eastwood;

PyObject *
Palette_wrap(Palette *palette)
{
    auto *self = reinterpret_cast<Py_Palette*>(Palette_Type.tp_alloc(&Palette_Type, 0));
    if (!self) {
        delete palette;
        return nullptr;
    }
    self->palette = palette;
    self->tuple = PyTuple_New(palette->size());
    if (!self->tuple) {
        Py_DECREF(self);
        return nullptr;
    }
    for (uint16_t i = 0; i < palette->size(); ++i) {
        Color color = (*palette)[i];
        PyObject *entry = Py_BuildValue("(BBB)", color.r, color.g, color.b);
        if (!entry) {
            Py_DECREF(self);
            return nullptr;
        }
        PyTuple_SET_ITEM(self->tuple, i, entry);
    }
    return reinterpret_cast<PyObject*>(self);
}

static PyObject *
Palette_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_Palette *self = (Py_Palette *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->palette = nullptr;
    self->tuple = nullptr;

    return (PyObject *)self;
}

static void
Palette_dealloc(Py_Palette *self)
{
    if(self->palette)
    	delete self->palette;
    Py_XDECREF(self->tuple);
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

static PyObject*
Palette_subscript(Py_Palette *self, PyObject *item)
{
    return PyTuple_Type.tp_as_mapping->mp_subscript(self->tuple, item);
}

static Py_ssize_t
Palette_length(Py_Palette *a)
{
    return PyTuple_Type.tp_as_mapping->mp_length(a->tuple);
}

static PyMappingMethods Palette_as_mapping = {
    (lenfunc)Palette_length,
    (binaryfunc)Palette_subscript,
    0
};

PyDoc_STRVAR(Palette_savePAL__doc__,
"savePAL() -> string\n\
\n\
Returns palette as a PAL file in the form of a string.\n\
");

static PyObject *
Palette_savePAL(Py_Palette *self)
{
    std::stringbuf rdbuf;
    std::ostream output(&rdbuf);
    if(!output.good()) {
	PyErr_SetFromErrno(PyExc_IOError);
	return nullptr;
    }

    self->palette->savePAL(output);
    std::string buf = rdbuf.str();
    PyObject *ret = PyBytes_FromStringAndSize(buf.c_str(), buf.size());
    return ret;
}

static PyMethodDef Palette_methods[] = {
    {"savePAL", (PyCFunction)Palette_savePAL, METH_NOARGS, Palette_savePAL__doc__},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};

PyTypeObject Palette_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.Palette";
    type.tp_basicsize = sizeof(Py_Palette);
    type.tp_dealloc = (destructor)Palette_dealloc;
    type.tp_as_mapping = &Palette_as_mapping;
    type.tp_flags = Py_TPFLAGS_DEFAULT;
    type.tp_methods = Palette_methods;
    type.tp_alloc = Palette_alloc;
    return type;
}();
