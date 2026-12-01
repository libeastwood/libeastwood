#include "pyfntfile.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string_view>

#include "eastwood/Exception.h"
#include "eastwood/FntFile.h"
#include "pyinputstream.h"
#include "pysurface.h"

namespace {

struct Py_FntFile {
    PyObject_HEAD
    eastwood::FntFile* font;
};

struct Buffer {
    Py_buffer view{};
    ~Buffer() { if (view.obj) PyBuffer_Release(&view); }
    std::string_view text() const
    {
        return {static_cast<const char*>(view.buf), static_cast<std::size_t>(view.len)};
    }
};

void fntError()
{
    try {
        throw;
    } catch (const eastwood::Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(), error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    } catch (...) {
        PyErr_SetString(PyExc_RuntimeError, "Unknown FNT error");
    }
}

int fntInit(PyObject* object, PyObject* args, PyObject* keywords)
{
    if (keywords && PyDict_Size(keywords)) {
        PyErr_SetString(PyExc_TypeError, "FntFile does not take keyword arguments");
        return -1;
    }
    Buffer input;
    if (!PyArg_ParseTuple(args, "y*:FntFile", &input.view))
        return -1;

    auto* self = reinterpret_cast<Py_FntFile*>(object);
    try {
        auto stream = pyEastwood::openInputStream(input.view);
        auto replacement = std::make_unique<eastwood::FntFile>(*stream);
        delete self->font;
        self->font = replacement.release();
        return 0;
    } catch (...) {
        fntError();
        return -1;
    }
}

void fntDealloc(PyObject* object)
{
    delete reinterpret_cast<Py_FntFile*>(object)->font;
    Py_TYPE(object)->tp_free(object);
}

const eastwood::FntFile* fntDecoder(PyObject* object)
{
    const auto* font = reinterpret_cast<Py_FntFile*>(object)->font;
    if (!font)
        PyErr_SetString(PyExc_RuntimeError, "FntFile is not initialized");
    return font;
}

PyObject* fntMeasure(PyObject* object, PyObject* args)
{
    const auto* font = fntDecoder(object);
    if (!font)
        return nullptr;
    Buffer input;
    if (!PyArg_ParseTuple(args, "y*:measure", &input.view))
        return nullptr;
    try {
        const auto text = input.text();
        std::size_t total = 0;
        uint16_t width = 0, height = 0;
        // Each glyph can advance up to 257 pixels; measure at most 255 at
        // once so the legacy uint16_t width cannot wrap.
        constexpr std::size_t limit = 255;
        font->extents("", width, height);
        for (std::size_t pos = 0; pos < text.size();) {
            const auto count = std::min(limit, text.size() - pos);
            font->extents(std::string(text.substr(pos, count)), width, height);
            if (width > std::numeric_limits<std::size_t>::max() - total) {
                PyErr_SetString(PyExc_OverflowError, "FNT text width is too large");
                return nullptr;
            }
            total += width;
            pos += count;
        }
        return Py_BuildValue("(KI)", static_cast<unsigned long long>(total), static_cast<unsigned>(height));
    } catch (...) {
        fntError();
        return nullptr;
    }
}

PyObject* fntRender(PyObject* object, PyObject* args, PyObject* keywords)
{
    const auto* font = fntDecoder(object);
    if (!font)
        return nullptr;
    Buffer input;
    PyObject* surfaceObject;
    int x = 0, y = 0, offset = 0;
    static char textName[] = "text", surfaceName[] = "surface", xName[] = "x", yName[] = "y";
    static char offsetName[] = "palette_offset";
    static char* names[] = {textName, surfaceName, xName, yName, offsetName, nullptr};
    if (!PyArg_ParseTupleAndKeywords(args, keywords, "y*O|iii:render", names,
                                     &input.view, &surfaceObject, &x, &y, &offset))
        return nullptr;
    if (!PyObject_TypeCheck(surfaceObject, &Surface_Type)) {
        PyErr_SetString(PyExc_TypeError, "surface must be a Surface object");
        return nullptr;
    }
    const auto* base = reinterpret_cast<Py_Surface*>(surfaceObject)->surface;
    if (!base || base->bpp() != 8) {
        PyErr_SetString(PyExc_ValueError, "FNT rendering requires an indexed 8-bit surface");
        return nullptr;
    }
    if (x < 0 || y < 0 || x > 65535 || y > 65535 || offset < 0 || offset > 240) {
        PyErr_SetString(PyExc_ValueError, "FNT coordinates must be 0 to 65535 and palette_offset 0 to 240");
        return nullptr;
    }
    try {
        auto result = std::make_unique<eastwood::Surface>(*base);
        font->render(std::string(input.text()), *result, static_cast<uint16_t>(x),
                     static_cast<uint16_t>(y), static_cast<uint8_t>(offset));
        return Surface_wrap(result.release());
    } catch (...) {
        fntError();
        return nullptr;
    }
}

PyMethodDef fntMethods[] = {
    {"measure", fntMeasure, METH_VARARGS, "measure(text): return (width, height) for encoded glyph bytes."},
    {"render", reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(fntRender)),
     METH_VARARGS | METH_KEYWORDS,
     "render(text, surface, x=0, y=0, palette_offset=0): return a drawn copy of the indexed surface."},
    {nullptr, nullptr, 0, nullptr},
};

} // namespace

PyTypeObject FntFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.FntFile";
    type.tp_basicsize = sizeof(Py_FntFile);
    type.tp_dealloc = fntDealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT;
    type.tp_doc = "FntFile(data): load a Westwood bitmap font.";
    type.tp_methods = fntMethods;
    type.tp_init = fntInit;
    type.tp_new = PyType_GenericNew;
    return type;
}();
