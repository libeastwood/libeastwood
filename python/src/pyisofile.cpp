#include "pyisofile.h"

#include <memory>
#include <stdexcept>

#include "eastwood/IsoFile.h"
#include "eastwood/Exception.h"

namespace {

struct Py_IsoFile {
    PyObject_HEAD
    eastwood::IsoFile* iso;
};

void isoException(PyObject* member = nullptr)
{
    try {
        throw;
    } catch (eastwood::Exception& e) {
        PyErr_Format(PyExc_ValueError, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
    } catch (const std::out_of_range& e) {
        if (member)
            PyErr_SetObject(PyExc_KeyError, member);
        else
            PyErr_SetString(PyExc_RuntimeError, e.what());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& e) {
        PyErr_SetString(PyExc_RuntimeError, e.what());
    } catch (...) {
        PyErr_SetString(PyExc_RuntimeError, "Unknown ISO error");
    }
}

struct PyDelete {
    void operator()(PyObject* obj) const { Py_DECREF(obj); }
};
struct PyMemFree {
    void operator()(wchar_t* ptr) const { PyMem_Free(ptr); }
};

int isoInit(PyObject* object, PyObject* args, PyObject* keywords)
{
    if (keywords && PyDict_Size(keywords)) {
        PyErr_SetString(PyExc_TypeError, "IsoFile does not take keyword arguments");
        return -1;
    }
    PyObject* pathArg;
    if (!PyArg_ParseTuple(args, "O:IsoFile", &pathArg))
        return -1;
    try {
#ifdef _WIN32
        PyObject* converted = nullptr;
        if (!PyUnicode_FSDecoder(pathArg, &converted))
            return -1;
        const std::unique_ptr<PyObject, PyDelete> name(converted);
        Py_ssize_t length;
        const std::unique_ptr<wchar_t, PyMemFree> data(PyUnicode_AsWideCharString(name.get(), &length));
        if (!data)
            return -1;
        const auto path = std::filesystem::path(std::wstring_view(data.get(), static_cast<std::size_t>(length)));
#else
        PyObject* converted = nullptr;
        if (!PyUnicode_FSConverter(pathArg, &converted))
            return -1;
        const std::unique_ptr<PyObject, PyDelete> name(converted);
        const auto path = std::filesystem::path(PyBytes_AS_STRING(name.get()));
#endif
        auto replacement = std::make_unique<eastwood::IsoFile>(path);
        auto* self = reinterpret_cast<Py_IsoFile*>(object);
        delete self->iso;
        self->iso = replacement.release();
        return 0;
    } catch (...) {
        isoException();
        return -1;
    }
}

void isoDealloc(PyObject* object)
{
    delete reinterpret_cast<Py_IsoFile*>(object)->iso;
    Py_TYPE(object)->tp_free(object);
}

eastwood::IsoFile* isoDecoder(PyObject* object)
{
    auto* iso = reinterpret_cast<Py_IsoFile*>(object)->iso;
    if (!iso)
        PyErr_SetString(PyExc_RuntimeError, "IsoFile is not initialized");
    return iso;
}

PyObject* isoNames(PyObject* object, PyObject*)
{
    auto* iso = isoDecoder(object);
    if (!iso)
        return nullptr;
    try {
        const auto names = iso->names();
        PyObject* list = PyList_New(static_cast<Py_ssize_t>(names.size()));
        if (!list)
            return nullptr;
        for (std::size_t i = 0; i < names.size(); ++i) {
            auto* name = PyUnicode_FromStringAndSize(names[i].data(), static_cast<Py_ssize_t>(names[i].size()));
            if (!name) {
                Py_DECREF(list);
                return nullptr;
            }
            PyList_SET_ITEM(list, static_cast<Py_ssize_t>(i), name);
        }
        return list;
    } catch (...) {
        isoException();
        return nullptr;
    }
}

PyObject* isoRead(PyObject* object, PyObject* member)
{
    auto* iso = isoDecoder(object);
    if (!iso)
        return nullptr;
    Py_ssize_t length;
    const auto* name = PyUnicode_AsUTF8AndSize(member, &length);
    if (!name)
        return nullptr;
    try {
        const auto data = iso->read(std::string_view(name, static_cast<std::size_t>(length)));
        if (data.size() > static_cast<std::size_t>(PY_SSIZE_T_MAX)) {
            PyErr_SetString(PyExc_OverflowError, "ISO member is too large for Python bytes");
            return nullptr;
        }
        return PyBytes_FromStringAndSize(reinterpret_cast<const char*>(data.data()),
                                         static_cast<Py_ssize_t>(data.size()));
    } catch (...) {
        isoException(member);
        return nullptr;
    }
}

PyMethodDef isoMethods[] = {
    {"names", isoNames, METH_NOARGS, "Return sorted member names in the primary ISO tree."},
    {"read", isoRead, METH_O, "Read one member by its name, as bytes."},
    {nullptr, nullptr, 0, nullptr},
};

} // namespace

PyTypeObject IsoFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.IsoFile";
    type.tp_basicsize = sizeof(Py_IsoFile);
    type.tp_dealloc = isoDealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT;
    type.tp_doc = "IsoFile(path): open a plain ISO 9660 CD image.";
    type.tp_methods = isoMethods;
    type.tp_init = isoInit;
    type.tp_new = PyType_GenericNew;
    return type;
}();
