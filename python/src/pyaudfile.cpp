#include "pyaudfile.h"

#include <memory>
#include <stdexcept>

#include "eastwood/AudFile.h"
#include "eastwood/Exception.h"
#include "pyinputstream.h"
#include "pysound.h"

namespace {

struct Py_AudFile {
    PyObject_HEAD
    eastwood::AudFile* decoder;
};

int audInit(PyObject* object, PyObject* args, PyObject* keywords)
{
    auto* self = reinterpret_cast<Py_AudFile*>(object);
    if (keywords && PyDict_Size(keywords) != 0) {
        PyErr_SetString(PyExc_TypeError, "AudFile does not take keyword arguments");
        return -1;
    }
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    if (!PyArg_ParseTuple(args, "y*:AudFile", &data.view))
        return -1;

    try {
        auto stream = pyEastwood::openInputStream(data.view);
        auto replacement = std::make_unique<eastwood::AudFile>(*stream);
        delete self->decoder;
        self->decoder = replacement.release();
        return 0;
    } catch (eastwood::Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(),
                     error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return -1;
}

void audDealloc(PyObject* object)
{
    auto* self = reinterpret_cast<Py_AudFile*>(object);
    delete self->decoder;
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyObject* audGetSound(PyObject* object, PyObject*)
{
    auto* self = reinterpret_cast<Py_AudFile*>(object);
    if (!self->decoder) {
        PyErr_SetString(PyExc_RuntimeError, "AudFile is not initialized");
        return nullptr;
    }
    try {
        return Sound_wrap(new eastwood::Sound(self->decoder->getSound()));
    } catch (eastwood::Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(),
                     error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return nullptr;
}

PyMethodDef audMethods[] = {
    {"getSound", audGetSound, METH_NOARGS,
     "Return the decoded audio as a Sound."},
    {nullptr, nullptr, 0, nullptr},
};

} // namespace

PyTypeObject AudFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.AudFile";
    type.tp_basicsize = sizeof(Py_AudFile);
    type.tp_dealloc = audDealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE;
    type.tp_doc = "AudFile(data): decode Westwood AUD from a bytes-like object.";
    type.tp_methods = audMethods;
    type.tp_init = audInit;
    type.tp_new = PyType_GenericNew;
    return type;
}();
