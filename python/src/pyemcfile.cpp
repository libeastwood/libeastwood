#include <memory>
#include <sstream>
#include <stdexcept>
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
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    Py_UCS4 mode;
    if (!PyArg_ParseTuple(args, "y*C", &data.view, &mode))
        return -1;
    if (mode != 'a' && mode != 'd') {
        PyErr_SetString(PyExc_ValueError, "expected mode 'a' or 'd'");
        return -1;
    }

    try {
        std::istringstream input(std::string(static_cast<const char*>(data.view.buf),
                                             static_cast<std::size_t>(data.view.len)),
                                 std::ios::binary);
        std::ostringstream output(std::ios::binary);
        std::unique_ptr<EmcFileBase> converter;
        if (mode == 'a')
            converter = std::make_unique<EmcFileAssemble>(input, output);
        else
            converter = std::make_unique<EmcFileDisassemble>(input, output);

        if (!converter->execute()) {
            PyErr_Format(PyExc_ValueError, "Failed at line: %zu!", converter->labelCountGet());
            return -1;
        }

        const char* scriptType;
        switch (converter->type()) {
        case script_BUILD: scriptType = "BUILD"; break;
        case script_UNIT: scriptType = "UNIT"; break;
        case script_TEAM: scriptType = "TEAM"; break;
        default:
            PyErr_Format(PyExc_TypeError, "invalid type: %d!", static_cast<int>(converter->type()));
            return -1;
        }

        const auto bytes = output.view();
        if (bytes.size() > static_cast<std::size_t>(PY_SSIZE_T_MAX)) {
            PyErr_SetString(PyExc_OverflowError, "EMC result is too large for Python bytes");
            return -1;
        }
        auto* result = PyBytes_FromStringAndSize(bytes.data(), static_cast<Py_ssize_t>(bytes.size()));
        if (!result)
            return -1;
        auto* type = PyUnicode_FromString(scriptType);
        if (!type) {
            Py_DECREF(result);
            return -1;
        }

        Py_XSETREF(self->result, result);
        Py_XSETREF(self->type, type);
        self->mode = static_cast<char>(mode);
        return 0;
    } catch (const Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(), error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return -1;
}

static PyObject *
EmcFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_EmcFile *self = (Py_EmcFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->result = nullptr;
    self->mode = 0;
    self->type = nullptr;

    return (PyObject *)self;
}

static void
EmcFile_dealloc(Py_EmcFile *self)
{
    Py_XDECREF(self->result);
    Py_XDECREF(self->type);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *
EmcFile_get(Py_EmcFile *self)
{
    if (!self->result) {
        PyErr_SetString(PyExc_RuntimeError, "EmcFile is not initialized");
        return nullptr;
    }
    Py_INCREF(self->result);
    return self->result;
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
