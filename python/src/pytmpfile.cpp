#include "pytmpfile.h"

#include <memory>
#include <stdexcept>

#include "eastwood/Exception.h"
#include "eastwood/TmpFile.h"
#include "pyinputstream.h"
#include "pypalette.h"
#include "pysurface.h"

namespace {

struct Py_TmpFile {
    PyObject_HEAD
    eastwood::TmpFile* decoder;
};

eastwood::TmpFile* decoderFor(PyObject* object)
{
    auto* decoder = reinterpret_cast<Py_TmpFile*>(object)->decoder;
    if (!decoder)
        PyErr_SetString(PyExc_RuntimeError, "TmpFile is not initialized");
    return decoder;
}

const eastwood::Palette* paletteFor(PyObject* object)
{
    if (!PyObject_TypeCheck(object, &Palette_Type)) {
        PyErr_SetString(PyExc_TypeError, "palette must be a Palette object");
        return nullptr;
    }
    const auto* palette = reinterpret_cast<Py_Palette*>(object)->palette;
    if (!palette)
        PyErr_SetString(PyExc_ValueError, "Palette is not initialized");
    return palette;
}

void translateException()
{
    try {
        throw;
    } catch (eastwood::Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(),
                     error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    } catch (...) {
        PyErr_SetString(PyExc_RuntimeError, "Unknown TMP error");
    }
}

int tmpInit(PyObject* object, PyObject* args, PyObject* keywords)
{
    if (keywords && PyDict_Size(keywords) != 0) {
        PyErr_SetString(PyExc_TypeError, "TmpFile does not take keyword arguments");
        return -1;
    }
    struct Buffer {
        Py_buffer view{};
        ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    } data;
    if (!PyArg_ParseTuple(args, "y*:TmpFile", &data.view))
        return -1;

    auto* self = reinterpret_cast<Py_TmpFile*>(object);
    try {
        auto stream = pyEastwood::openInputStream(data.view);
        auto replacement = std::make_unique<eastwood::TmpFile>(*stream);
        delete self->decoder;
        self->decoder = replacement.release();
        return 0;
    } catch (...) {
        translateException();
    }
    return -1;
}

void tmpDealloc(PyObject* object)
{
    delete reinterpret_cast<Py_TmpFile*>(object)->decoder;
    Py_TYPE(object)->tp_free(object);
}

Py_ssize_t tmpLength(PyObject* object)
{
    const auto* decoder = decoderFor(object);
    if (!decoder)
        return -1;
    if (decoder->size() > static_cast<std::size_t>(PY_SSIZE_T_MAX)) {
        PyErr_SetString(PyExc_OverflowError, "TMP tile count exceeds Python length limit");
        return -1;
    }
    return static_cast<Py_ssize_t>(decoder->size());
}

PyObject* tmpWidth(PyObject* object, void*)
{
    const auto* decoder = decoderFor(object);
    return decoder ? PyLong_FromUnsignedLong(decoder->widthInTiles()) : nullptr;
}

PyObject* tmpHeight(PyObject* object, void*)
{
    const auto* decoder = decoderFor(object);
    return decoder ? PyLong_FromUnsignedLong(decoder->heightInTiles()) : nullptr;
}

PyObject* tmpGetTile(PyObject* object, PyObject* args)
{
    Py_ssize_t index;
    PyObject* paletteObject;
    if (!PyArg_ParseTuple(args, "nO:getTile", &index, &paletteObject))
        return nullptr;
    const auto* decoder = decoderFor(object);
    if (!decoder)
        return nullptr;
    const auto* palette = paletteFor(paletteObject);
    if (!palette)
        return nullptr;
    const auto distance = static_cast<std::size_t>(index < 0 ? -(index + 1) : index);
    if (distance >= decoder->size()) {
        PyErr_SetString(PyExc_IndexError, "TMP tile index out of range");
        return nullptr;
    }
    const auto tile = index < 0 ? decoder->size() - 1 - distance : distance;
    try {
        return Surface_wrap(new eastwood::Surface(decoder->getTile(tile, *palette)));
    } catch (...) {
        translateException();
        return nullptr;
    }
}

PyObject* tmpGetSurface(PyObject* object, PyObject* paletteObject)
{
    const auto* decoder = decoderFor(object);
    if (!decoder)
        return nullptr;
    const auto* palette = paletteFor(paletteObject);
    if (!palette)
        return nullptr;
    try {
        return Surface_wrap(new eastwood::Surface(decoder->getSurface(*palette)));
    } catch (...) {
        translateException();
        return nullptr;
    }
}

PyMethodDef tmpMethods[] = {
    {"getTile", tmpGetTile, METH_VARARGS, "getTile(index, palette): return a 24x24 indexed Surface."},
    {"getSurface", tmpGetSurface, METH_O, "getSurface(palette): return an indexed atlas Surface."},
    {nullptr, nullptr, 0, nullptr},
};

PyGetSetDef tmpProperties[] = {
    {"widthInTiles", tmpWidth, nullptr, "Number of columns in the atlas.", nullptr},
    {"heightInTiles", tmpHeight, nullptr, "Number of rows in the atlas.", nullptr},
    {nullptr, nullptr, nullptr, nullptr, nullptr},
};

PySequenceMethods tmpSequence = [] {
    PySequenceMethods methods{};
    methods.sq_length = tmpLength;
    return methods;
}();

} // namespace

PyTypeObject TmpFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.TmpFile";
    type.tp_basicsize = sizeof(Py_TmpFile);
    type.tp_dealloc = tmpDealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE;
    type.tp_doc = "TmpFile(data): load a Tiberian Dawn or Red Alert tile set.";
    type.tp_methods = tmpMethods;
    type.tp_getset = tmpProperties;
    type.tp_as_sequence = &tmpSequence;
    type.tp_init = tmpInit;
    type.tp_new = PyType_GenericNew;
    return type;
}();
