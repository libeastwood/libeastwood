#include "pyisofile.h"

#include <memory>
#include <stdexcept>

#include "eastwood/IsoFile.h"
#include "eastwood/InstallShieldFile.h"
#include "eastwood/Exception.h"

namespace {

template<class Archive>
struct Py_Archive {
    PyObject_HEAD
    Archive* archive;
};

void archiveException(PyObject* member = nullptr)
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
        PyErr_SetString(PyExc_RuntimeError, "Unknown archive error");
    }
}

struct PyDelete {
    void operator()(PyObject* obj) const { Py_DECREF(obj); }
};
struct PyMemFree {
    void operator()(wchar_t* ptr) const { PyMem_Free(ptr); }
};

template<class Archive>
int archiveInit(PyObject* object, PyObject* args, PyObject* keywords)
{
    if (keywords && PyDict_Size(keywords)) {
        PyErr_SetString(PyExc_TypeError, "Archive readers do not take keyword arguments");
        return -1;
    }
    PyObject* pathArg;
    if (!PyArg_ParseTuple(args, "O", &pathArg))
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
        auto replacement = std::make_unique<Archive>(path);
        auto* self = reinterpret_cast<Py_Archive<Archive>*>(object);
        delete self->archive;
        self->archive = replacement.release();
        return 0;
    } catch (...) {
        archiveException();
        return -1;
    }
}

template<class Archive>
void archiveDealloc(PyObject* object)
{
    delete reinterpret_cast<Py_Archive<Archive>*>(object)->archive;
    Py_TYPE(object)->tp_free(object);
}

template<class Archive>
Archive* archiveDecoder(PyObject* object)
{
    auto* archive = reinterpret_cast<Py_Archive<Archive>*>(object)->archive;
    if (!archive)
        PyErr_SetString(PyExc_RuntimeError, "Archive reader is not initialized");
    return archive;
}

template<class Archive>
PyObject* archiveNames(PyObject* object, PyObject*)
{
    auto* archive = archiveDecoder<Archive>(object);
    if (!archive)
        return nullptr;
    try {
        const auto names = archive->names();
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
        archiveException();
        return nullptr;
    }
}

template<class Archive>
PyObject* archiveRead(PyObject* object, PyObject* member)
{
    auto* archive = archiveDecoder<Archive>(object);
    if (!archive)
        return nullptr;
    Py_ssize_t length;
    const auto* name = PyUnicode_AsUTF8AndSize(member, &length);
    if (!name)
        return nullptr;
    try {
        const auto data = archive->read(std::string_view(name, static_cast<std::size_t>(length)));
        if (data.size() > static_cast<std::size_t>(PY_SSIZE_T_MAX)) {
            PyErr_SetString(PyExc_OverflowError, "Archive member is too large for Python bytes");
            return nullptr;
        }
        return PyBytes_FromStringAndSize(reinterpret_cast<const char*>(data.data()),
                                         static_cast<Py_ssize_t>(data.size()));
    } catch (...) {
        archiveException(member);
        return nullptr;
    }
}

template<class Archive>
PyMethodDef archiveMethods[] = {
    {"names", archiveNames<Archive>, METH_NOARGS, "Return sorted archive member names."},
    {"read", archiveRead<Archive>, METH_O, "Read one member by its name, as bytes."},
    {nullptr, nullptr, 0, nullptr},
};

template<class Archive>
PyTypeObject archiveType(const char* name, const char* docs)
{
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = name;
    type.tp_basicsize = sizeof(Py_Archive<Archive>);
    type.tp_dealloc = archiveDealloc<Archive>;
    type.tp_flags = Py_TPFLAGS_DEFAULT;
    type.tp_doc = docs;
    type.tp_methods = archiveMethods<Archive>;
    type.tp_init = archiveInit<Archive>;
    type.tp_new = PyType_GenericNew;
    return type;
}

} // namespace

PyTypeObject IsoFile_Type = archiveType<eastwood::IsoFile>(
    "pyeastwood.IsoFile", "IsoFile(path): open a plain ISO 9660 CD image.");

PyTypeObject InstallShieldFile_Type = archiveType<eastwood::InstallShieldFile>(
    "pyeastwood.InstallShieldFile", "InstallShieldFile(path): open an InstallShield 3 archive.");
