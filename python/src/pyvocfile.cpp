#include <memory>
#include <sstream>
#include <stdexcept>
#include "pyeastwood.h"

#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"
#include "eastwood/VocFile.h"

#include "pysound.h"
#include "pyvocfile.h"

using namespace eastwood;

struct VocInput {
    VocInput(const char *data, std::size_t size)
        : buffer(std::string(data, size), std::ios::in | std::ios::binary),
          stream(&buffer), decoder(stream) {}

    // The decoder borrows the stream, which in turn borrows the buffer.
    // Members are destroyed in reverse order.
    std::stringbuf buffer;
    eastwood::IStream stream;
    VocFile decoder;
};

PyDoc_STRVAR(VocFile_init__doc__,
"VocFile(data) -> VocFile object\n\
\n\
Creates a VocFile from data.\n\
");

static int
VocFile_init(Py_VocFile *self, PyObject *args)
{
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    if (!PyArg_ParseTuple(args, "y*", &data.view))
        return -1;

    try {
        auto replacement = std::make_unique<VocInput>(
            static_cast<const char*>(data.view.buf), static_cast<std::size_t>(data.view.len));
        delete self->input;
        self->input = replacement.release();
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
VocFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_VocFile *self = (Py_VocFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->input = nullptr;

    return (PyObject *)self;
}

static void
VocFile_dealloc(Py_VocFile *self)
{
    delete self->input;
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
    if (!self->input) {
        PyErr_SetString(PyExc_RuntimeError, "VocFile is not initialized");
        return nullptr;
    }

    try {
        return Sound_wrap(new Sound(self->input->decoder.getSound()));
    } catch (Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(), error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return nullptr;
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
