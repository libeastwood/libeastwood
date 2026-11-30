#include <istream>
#include <utility>
#include <fstream>
#include <sstream>
#include "pyeastwood.h"
#include <structmember.h>

#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"
#include "eastwood/Surface.h"

#include "pysurface.h"

using namespace eastwood;

PyObject *
Surface_wrap(Surface *surface)
{
    auto *self = reinterpret_cast<Py_Surface*>(Surface_Type.tp_alloc(&Surface_Type, 0));
    if (!self) {
        delete surface;
        return nullptr;
    }
    self->surface = surface;
    self->width = surface->width();
    self->height = surface->height();
    self->bpp = surface->bpp();
    return reinterpret_cast<PyObject*>(self);
}

static void
Surface_dealloc(Py_Surface *self)
{
    delete self->surface;
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

static int
Surface_getbuffer(PyObject *object, Py_buffer *view, int flags)
{
    const auto *self = reinterpret_cast<const Py_Surface*>(object);
    const auto pixels = std::as_const(*self->surface).pixels();
    // PyBuffer_FillInfo pins the exporting Surface until the view is released.
    return PyBuffer_FillInfo(view, object, const_cast<uint8_t*>(pixels.data()),
                             static_cast<Py_ssize_t>(pixels.size()), 1, flags);
}

static PyBufferProcs Surface_buffer = {Surface_getbuffer, nullptr};

PyDoc_STRVAR(Surface_getPixels__doc__,
"getPixels() -> bytes\n\
\n\
Returns a copy of the pixel bytes. Use memoryview(surface) for a read-only view.\n\
");

static PyObject *
Surface_getPixels(Py_Surface *self)
{
    const auto pixels = std::as_const(*self->surface).pixels();
    return PyBytes_FromStringAndSize(reinterpret_cast<const char*>(pixels.data()),
                                     static_cast<Py_ssize_t>(pixels.size()));
}

PyDoc_STRVAR(Surface_getScaled__doc__,
"getScaled(scaler) -> Surface object\n\
\n\
Returns a scaled Surface object using scaler.\n\
Use a Scale* constant, Mmpx2X (indexed), SuperXbr2X or Hq4X (both RGB24 output).\n\
");

static PyObject *
Surface_getScaled(Py_Surface *self, PyObject *args)
{
    unsigned int scaler;
    if (!PyArg_ParseTuple(args, "I:getScaled", &scaler))
        return nullptr;

    try {
        return Surface_wrap(new Surface(self->surface->getScaled(static_cast<Scaler>(scaler))));
    } catch (const Exception &error) {
        PyErr_SetString(PyExc_ValueError, error.getMessage().c_str());
    } catch (const std::bad_alloc &) {
        PyErr_NoMemory();
    }
    return nullptr;
}

PyDoc_STRVAR(Surface_saveBMP__doc__,
"saveBMP() -> string\n\
\n\
Returns surface as a BMP file in the form of a string.\n\
");

static PyObject *
Surface_saveBMP(Py_Surface *self)
{
    std::stringbuf rdbuf;
    std::ostream output(&rdbuf);
    if(!output.good()) {
	PyErr_SetFromErrno(PyExc_IOError);
	return nullptr;
    }

    try {
    	self->surface->saveBMP(output);
    } catch(Exception e) {
	PyErr_Format(PyExc_Exception, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
	return nullptr;
    }

    std::string buf = rdbuf.str();
    PyObject *ret = PyBytes_FromStringAndSize(buf.c_str(), buf.size());
    return ret;
}

static PyMethodDef Surface_methods[] = {
    {"getPixels", (PyCFunction)Surface_getPixels, METH_NOARGS, Surface_getPixels__doc__},
    {"getScaled", (PyCFunction)Surface_getScaled, METH_VARARGS, Surface_getScaled__doc__},
    {"saveBMP", (PyCFunction)Surface_saveBMP, METH_NOARGS, Surface_saveBMP__doc__},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};

static PyMemberDef Surface_members[] = {
    {const_cast<char*>("width"), T_USHORT, offsetof(Py_Surface, width), READONLY, nullptr},
    {const_cast<char*>("height"), T_USHORT, offsetof(Py_Surface, height), READONLY, nullptr},
    {const_cast<char*>("bpp"), T_UBYTE, offsetof(Py_Surface, bpp), READONLY, nullptr},
    {nullptr, 0, 0, 0, nullptr}
};

PyTypeObject Surface_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.Surface";
    type.tp_basicsize = sizeof(Py_Surface);
    type.tp_dealloc = (destructor)Surface_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT;
    type.tp_as_buffer = &Surface_buffer;
    type.tp_methods = Surface_methods;
    type.tp_members = Surface_members;
    type.tp_alloc = PyType_GenericAlloc;
    return type;
}();
