#include "pypcxfile.h"

#include <memory>
#include <stdexcept>

#include "eastwood/Exception.h"
#include "eastwood/PcxFile.h"
#include "pyinputstream.h"
#include "pysurface.h"

namespace {

struct Py_PcxFile {
    PyObject_HEAD
    PyObject* surface;
};

int pcxInit(PyObject* object, PyObject* args, PyObject* keywords)
{
    if (keywords && PyDict_Size(keywords)) {
        PyErr_SetString(PyExc_TypeError, "PcxFile does not take keyword arguments");
        return -1;
    }
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    if (!PyArg_ParseTuple(args, "y*:PcxFile", &data.view))
        return -1;

    auto* self = reinterpret_cast<Py_PcxFile*>(object);
    try {
        auto stream = pyEastwood::openInputStream(data.view);
        eastwood::PcxFile decoder(*stream);
        auto* surface = Surface_wrap(new eastwood::Surface(decoder.getSurface()));
        if (!surface)
            return -1;
        Py_XSETREF(self->surface, surface);
        return 0;
    } catch (const eastwood::Exception& e) {
        PyErr_Format(PyExc_ValueError, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& e) {
        PyErr_SetString(PyExc_RuntimeError, e.what());
    }
    return -1;
}

void pcxDealloc(PyObject* object)
{
    auto* self = reinterpret_cast<Py_PcxFile*>(object);
    Py_XDECREF(self->surface);
    Py_TYPE(object)->tp_free(object);
}

PyObject* pcxGetSurface(PyObject* object, PyObject*)
{
    const auto* self = reinterpret_cast<Py_PcxFile*>(object);
    if (!self->surface) {
        PyErr_SetString(PyExc_RuntimeError, "PcxFile is not initialized");
        return nullptr;
    }
    Py_INCREF(self->surface);
    return self->surface;
}

PyMethodDef pcxMethods[] = {
    {"getSurface", pcxGetSurface, METH_NOARGS, "Return the decoded indexed Surface."},
    {nullptr, nullptr, 0, nullptr},
};

} // namespace

PyTypeObject PcxFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.PcxFile";
    type.tp_basicsize = sizeof(Py_PcxFile);
    type.tp_dealloc = pcxDealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT;
    type.tp_doc = "PcxFile(data): decode an 8-bit indexed PCX from a bytes-like object.";
    type.tp_methods = pcxMethods;
    type.tp_init = pcxInit;
    type.tp_new = PyType_GenericNew;
    return type;
}();
