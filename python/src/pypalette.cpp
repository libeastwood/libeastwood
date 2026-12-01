#include <istream>
#include <ostream>
#include <sstream>
#include <new>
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
"savePAL(full_rgb=False): return RGB palette bytes.\n"
"Set full_rgb=True to preserve all 8 bits per channel.");

static PyObject* Palette_savePAL(PyObject* object, PyObject* args, PyObject* keywords)
{
    auto* self = reinterpret_cast<Py_Palette*>(object);
    int fullRgb = 0;
    static char depthName[] = "full_rgb";
    static char* names[] = {depthName, nullptr};
    if (!PyArg_ParseTupleAndKeywords(args, keywords, "|p:savePAL", names, &fullRgb))
        return nullptr;
    if (!self->palette) {
        PyErr_SetString(PyExc_RuntimeError, "Palette is not initialized");
        return nullptr;
    }
    try {
        std::ostringstream output(std::ios::binary);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        if (!self->palette->savePAL(output, fullRgb != 0)) {
            PyErr_SetString(PyExc_OSError, "Could not write complete PAL output");
            return nullptr;
        }
        const auto bytes = output.view();
        return PyBytes_FromStringAndSize(bytes.data(), static_cast<Py_ssize_t>(bytes.size()));
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::ios_base::failure& error) {
        PyErr_SetString(PyExc_OSError, error.what());
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return nullptr;
}

static PyMethodDef Palette_methods[] = {
    {"savePAL", reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(Palette_savePAL)),
     METH_VARARGS | METH_KEYWORDS, Palette_savePAL__doc__},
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
