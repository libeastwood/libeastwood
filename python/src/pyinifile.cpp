#include "pyinifile.h"

#include <algorithm>
#include <memory>
#include <sstream>
#include <string_view>

#include "eastwood/IniFile.h"
#include "pyinputstream.h"

namespace {

struct IniInput {
    explicit IniInput(const Py_buffer& view) : stream(pyEastwood::openInputStream(view)), ini(*stream) {}
    std::unique_ptr<std::istream> stream;
    eastwood::IniFile ini;
};

struct Py_IniFile {
    PyObject_HEAD
    IniInput* state;
};

struct PyDelete {
    void operator()(PyObject* value) const { Py_DECREF(value); }
};
using Ref = std::unique_ptr<PyObject, PyDelete>;

void iniError()
{
    try {
        throw;
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::ios_base::failure& error) {
        PyErr_SetString(PyExc_OSError, error.what());
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    } catch (...) {
        PyErr_SetString(PyExc_RuntimeError, "Unknown INI error");
    }
}

int iniInit(PyObject* object, PyObject* args, PyObject* keywords)
{
    if (keywords && PyDict_Size(keywords)) {
        PyErr_SetString(PyExc_TypeError, "IniFile does not take keyword arguments");
        return -1;
    }
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    if (!PyArg_ParseTuple(args, "y*:IniFile", &data.view))
        return -1;
    auto* self = reinterpret_cast<Py_IniFile*>(object);
    try {
        auto replacement = std::make_unique<IniInput>(data.view);
        delete self->state;
        self->state = replacement.release();
        return 0;
    } catch (...) {
        iniError();
        return -1;
    }
}

void iniDealloc(PyObject* object)
{
    delete reinterpret_cast<Py_IniFile*>(object)->state;
    Py_TYPE(object)->tp_free(object);
}

eastwood::IniFile* decoder(PyObject* object)
{
    auto* state = reinterpret_cast<Py_IniFile*>(object)->state;
    if (!state)
        PyErr_SetString(PyExc_RuntimeError, "IniFile is not initialized");
    return state ? &state->ini : nullptr;
}

bool toText(PyObject* value, std::string& text)
{
    const Ref encoded(PyUnicode_AsEncodedString(value, "utf-8", "surrogateescape"));
    if (!encoded)
        return false;
    text.assign(PyBytes_AS_STRING(encoded.get()), static_cast<std::size_t>(PyBytes_GET_SIZE(encoded.get())));
    return true;
}

PyObject* fromText(const std::string& text)
{
    return PyUnicode_DecodeUTF8(text.data(), static_cast<Py_ssize_t>(text.size()), "surrogateescape");
}

bool validName(std::string_view text, bool allowEmpty)
{
    if (text.empty())
        return allowEmpty;
    const auto whitespace = [](unsigned char c) { return c == ' ' || c == '\t'; };
    return !whitespace(text.front()) && !whitespace(text.back()) &&
           std::ranges::all_of(text, [&](unsigned char c) {
               return whitespace(c) || (c >= 33 && std::string_view("\";#[]=").find(c) == std::string_view::npos);
           });
}

PyObject* iniGet(PyObject* object, PyObject* args)
{
    PyObject *section, *key, *fallback = nullptr;
    if (!PyArg_ParseTuple(args, "UU|U:get", &section, &key, &fallback))
        return nullptr;
    auto* ini = decoder(object);
    if (!ini)
        return nullptr;
    try {
        std::string s, k, d;
        if (!toText(section, s) || !toText(key, k) || (fallback && !toText(fallback, d)))
            return nullptr;
        return fromText(ini->getStringValue(std::move(s), std::move(k), std::move(d)));
    } catch (...) {
        iniError();
        return nullptr;
    }
}

PyObject* iniSet(PyObject* object, PyObject* args)
{
    PyObject *section, *key, *value;
    if (!PyArg_ParseTuple(args, "UUU:set", &section, &key, &value))
        return nullptr;
    auto* ini = decoder(object);
    if (!ini)
        return nullptr;
    try {
        std::string s, k, v;
        if (!toText(section, s) || !toText(key, k) || !toText(value, v))
            return nullptr;
        if (!validName(s, true) || !validName(k, false)) {
            PyErr_SetString(PyExc_ValueError, "Invalid INI section or key name");
            return nullptr;
        }
        if (v.find_first_of(std::string_view("\"\0\r\n", 4)) != std::string::npos) {
            PyErr_SetString(PyExc_ValueError, "INI values cannot contain quotes, NUL or newlines");
            return nullptr;
        }
        ini->setStringValue(std::move(s), std::move(k), std::move(v));
        Py_RETURN_NONE;
    } catch (...) {
        iniError();
        return nullptr;
    }
}

PyObject* iniKeys(PyObject* object, PyObject* section)
{
    auto* ini = decoder(object);
    if (!ini)
        return nullptr;
    try {
        std::string name;
        if (!toText(section, name))
            return nullptr;
        auto handle = ini->KeyList_Open(std::move(name));
        const Ref names(PyList_New(0));
        if (!names)
            return nullptr;
        while (!ini->KeyList_EOF(handle)) {
            const Ref key(fromText(ini->KeyList_GetNextKey(&handle)));
            if (!key || PyList_Append(names.get(), key.get()) < 0)
                return nullptr;
        }
        ini->KeyList_Close(&handle);
        Py_INCREF(names.get());
        return names.get();
    } catch (...) {
        iniError();
        return nullptr;
    }
}

PyObject* iniSave(PyObject* object, PyObject*)
{
    auto* ini = decoder(object);
    if (!ini)
        return nullptr;
    try {
        std::ostringstream output(std::ios::binary);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        if (!ini->SaveChangesTo(output)) {
            PyErr_SetString(PyExc_OSError, "Could not write INI data");
            return nullptr;
        }
        const auto bytes = output.view();
        if (bytes.size() > static_cast<std::size_t>(PY_SSIZE_T_MAX)) {
            PyErr_SetString(PyExc_OverflowError, "INI cannot fit in Python bytes");
            return nullptr;
        }
        return PyBytes_FromStringAndSize(bytes.data(), static_cast<Py_ssize_t>(bytes.size()));
    } catch (...) {
        iniError();
        return nullptr;
    }
}

PyMethodDef iniMethods[] = {
    {"get", iniGet, METH_VARARGS, "get(section, key[, default]): read a text value; use '' for root."},
    {"set", iniSet, METH_VARARGS, "set(section, key, value): set a text value in the document."},
    {"keys", iniKeys, METH_O, "keys(section): list key names in file order."},
    {"saveINI", iniSave, METH_NOARGS, "Return INI bytes with comments preserved and CRLF line endings."},
    {nullptr, nullptr, 0, nullptr},
};

} // namespace

PyTypeObject IniFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.IniFile";
    type.tp_basicsize = sizeof(Py_IniFile);
    type.tp_dealloc = iniDealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT;
    type.tp_doc = "IniFile(data): load Westwood-style INI from a bytes-like object.";
    type.tp_methods = iniMethods;
    type.tp_init = iniInit;
    type.tp_new = PyType_GenericNew;
    return type;
}();
