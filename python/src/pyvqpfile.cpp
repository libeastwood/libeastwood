#include "pyvqpfile.h"

#include <memory>
#include <stdexcept>
#include <string_view>

#include "eastwood/Exception.h"
#include "eastwood/VqpFile.h"
#include "pyinputstream.h"
#include "pypalette.h"

namespace {

struct Py_VqpFile {
    PyObject_HEAD
    eastwood::VqpFile* decoder;
};

eastwood::VqpFile* vqpDecoder(PyObject* object)
{
    auto* decoder = reinterpret_cast<Py_VqpFile*>(object)->decoder;
    if (!decoder)
        PyErr_SetString(PyExc_RuntimeError, "VqpFile is not initialized");
    return decoder;
}

void translateVqpException()
{
    try {
        throw;
    } catch (eastwood::Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(),
                     error.getMessage().c_str());
    } catch (const std::out_of_range& error) {
        PyErr_SetString(PyExc_IndexError, error.what());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    } catch (...) {
        PyErr_SetString(PyExc_RuntimeError, "Unknown VQP error");
    }
}

int vqpInit(PyObject* object, PyObject* args, PyObject* keywords)
{
    if (keywords && PyDict_Size(keywords) != 0) {
        PyErr_SetString(PyExc_TypeError, "VqpFile does not take keyword arguments");
        return -1;
    }
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    if (!PyArg_ParseTuple(args, "y*:VqpFile", &data.view))
        return -1;

    auto* self = reinterpret_cast<Py_VqpFile*>(object);
    try {
        auto stream = pyEastwood::openInputStream(data.view);
        auto replacement = std::make_unique<eastwood::VqpFile>(*stream);
        delete self->decoder;
        self->decoder = replacement.release();
        return 0;
    } catch (...) {
        translateVqpException();
        return -1;
    }
}

void vqpDealloc(PyObject* object)
{
    delete reinterpret_cast<Py_VqpFile*>(object)->decoder;
    Py_TYPE(object)->tp_free(object);
}

Py_ssize_t vqpLength(PyObject* object)
{
    const auto* decoder = vqpDecoder(object);
    return decoder ? static_cast<Py_ssize_t>(decoder->size()) : -1;
}

PyObject* vqpGetAverage(PyObject* object, PyObject* args)
{
    int first, second;
    Py_ssize_t table = 0;
    if (!PyArg_ParseTuple(args, "ii|n:getAverage", &first, &second, &table))
        return nullptr;
    const auto* decoder = vqpDecoder(object);
    if (!decoder)
        return nullptr;
    if (first < 0 || first > 255 || second < 0 || second > 255) {
        PyErr_SetString(PyExc_ValueError, "VQP color indices must be between 0 and 255");
        return nullptr;
    }
    if (table < 0) {
        PyErr_SetString(PyExc_IndexError, "VQP table index out of range");
        return nullptr;
    }
    try {
        return PyLong_FromUnsignedLong(decoder->getAverage(static_cast<uint8_t>(first),
            static_cast<uint8_t>(second), static_cast<std::size_t>(table)));
    } catch (...) {
        translateVqpException();
        return nullptr;
    }
}

PyObject* vqpFromPalette(PyObject* cls, PyObject* args, PyObject* keywords)
{
    static char paletteKeyword[] = "palette";
    static char metricKeyword[] = "metric";
    static char* names[] = {paletteKeyword, metricKeyword, nullptr};
    PyObject* paletteObject;
    PyObject* metricObject = nullptr;
    if (!PyArg_ParseTupleAndKeywords(args, keywords, "O|U:fromPalette", names,
                                     &paletteObject, &metricObject))
        return nullptr;
    auto metric = eastwood::VqpColorMetric::Rgb;
    if (metricObject) {
        Py_ssize_t size;
        const auto* value = PyUnicode_AsUTF8AndSize(metricObject, &size);
        if (!value)
            return nullptr;
        const auto name = std::string_view(value, static_cast<std::size_t>(size));
        if (name == "redmean")
            metric = eastwood::VqpColorMetric::RedMean;
        else if (name != "rgb") {
            PyErr_SetString(PyExc_ValueError, "metric must be 'rgb' or 'redmean'");
            return nullptr;
        }
    }
    if (!PyObject_TypeCheck(paletteObject, &Palette_Type)) {
        PyErr_SetString(PyExc_TypeError, "palette must be a Palette object");
        return nullptr;
    }
    const auto* palette = reinterpret_cast<Py_Palette*>(paletteObject)->palette;
    if (!palette) {
        PyErr_SetString(PyExc_ValueError, "Palette is not initialized");
        return nullptr;
    }
    try {
        auto decoder = std::make_unique<eastwood::VqpFile>(*palette, metric);
        auto* type = reinterpret_cast<PyTypeObject*>(cls);
        auto* self = reinterpret_cast<Py_VqpFile*>(type->tp_alloc(type, 0));
        if (!self)
            return nullptr;
        self->decoder = decoder.release();
        return reinterpret_cast<PyObject*>(self);
    } catch (...) {
        translateVqpException();
        return nullptr;
    }
}

PyMethodDef vqpMethods[] = {
    {"getAverage", vqpGetAverage, METH_VARARGS,
     "getAverage(first, second[, table]): return the blended color index."},
    {"fromPalette", reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(vqpFromPalette)), METH_VARARGS | METH_KEYWORDS | METH_CLASS,
     "fromPalette(palette, metric='rgb'): generate a table using 'rgb' or 'redmean' distance."},
    {nullptr, nullptr, 0, nullptr},
};

PySequenceMethods vqpSequence = [] {
    PySequenceMethods methods{};
    methods.sq_length = vqpLength;
    return methods;
}();

} // namespace

PyTypeObject VqpFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.VqpFile";
    type.tp_basicsize = sizeof(Py_VqpFile);
    type.tp_dealloc = vqpDealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT;
    type.tp_doc = "VqpFile(data): load Westwood indexed color blending tables.";
    type.tp_methods = vqpMethods;
    type.tp_as_sequence = &vqpSequence;
    type.tp_init = vqpInit;
    type.tp_new = PyType_GenericNew;
    return type;
}();
