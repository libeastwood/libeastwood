#include <cstring>
#include <istream>
#include <limits>
#include <utility>
#include <fstream>
#include <sstream>
#include <memory>
#include <version>
#if defined(__cpp_lib_spanstream)
#include <spanstream>
#endif
#include "pyeastwood.h"
#include "pybuffer.h"
#include <structmember.h>

#include "eastwood/StdDef.h"
#include "eastwood/BmpFile.h"
#include "eastwood/CpsFile.h"
#include "eastwood/PcxFile.h"
#include "eastwood/Exception.h"
#include "eastwood/Surface.h"

#include "pysurface.h"
#include "pypalette.h"

using namespace eastwood;

PyObject *
Surface_wrap(Surface *surface)
{
    auto *self = reinterpret_cast<Py_Surface*>(Surface_Type.tp_alloc(&Surface_Type, 0));
    if (!self) {
        delete surface;
        return nullptr;
    }
    self->surface = surface;
    self->width = surface->width();
    self->height = surface->height();
    self->bpp = surface->bpp();
    return reinterpret_cast<PyObject*>(self);
}

static void
Surface_dealloc(Py_Surface *self)
{
    delete self->surface;
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

static int
Surface_getbuffer(PyObject *object, Py_buffer *view, int flags)
{
    const auto *self = reinterpret_cast<const Py_Surface*>(object);
    const auto pixels = std::as_const(*self->surface).pixels();
    // PyBuffer_FillInfo pins the exporting Surface until the view is released.
    return PyBuffer_FillInfo(view, object, const_cast<uint8_t*>(pixels.data()),
                             static_cast<Py_ssize_t>(pixels.size()), 1, flags);
}

static PyBufferProcs Surface_buffer = {Surface_getbuffer, nullptr};

PyDoc_STRVAR(Surface_getPixels__doc__,
"getPixels() -> bytes\n\
\n\
Returns a copy of the pixel bytes. Use memoryview(surface) for a read-only view.\n\
");

static PyObject *
Surface_getPixels(Py_Surface *self)
{
    const auto pixels = std::as_const(*self->surface).pixels();
    return PyBytes_FromStringAndSize(reinterpret_cast<const char*>(pixels.data()),
                                     static_cast<Py_ssize_t>(pixels.size()));
}

namespace {

class DetachedThreadState {
public:
    DetachedThreadState() : state_(PyEval_SaveThread()) {}
    ~DetachedThreadState() { PyEval_RestoreThread(state_); }

    DetachedThreadState(const DetachedThreadState&) = delete;
    DetachedThreadState& operator=(const DetachedThreadState&) = delete;

private:
    PyThreadState* state_;
};

} // namespace

PyDoc_STRVAR(Surface_getScaled__doc__,
"getScaled(scaler) -> Surface object\n\
\n\
Returns a scaled Surface object using scaler.\n\
Larger inputs can be scaled concurrently from separate Python threads.\n\
Use a Scale* constant, Mmpx2X (indexed), SuperXbr2X or Hq4X (both RGB24 output).\n\
");

static PyObject *
Surface_getScaled(Py_Surface *self, PyObject *args)
{
    unsigned int scaler;
    if (!PyArg_ParseTuple(args, "I:getScaled", &scaler))
        return nullptr;

    try {
        auto& source = *self->surface;
        const auto method = static_cast<Scaler>(scaler);
        // Python only exposes read-only pixels and has no source mutators.
        // Stay attached for tiny sprites, where releasing the lock costs more.
        if (static_cast<uint64_t>(source.width()) * source.height() < 4096)
            return Surface_wrap(new Surface(source.getScaled(method)));

        std::unique_ptr<Surface> scaled;
        {
            const DetachedThreadState detached;
            scaled = std::make_unique<Surface>(source.getScaled(method));
        }
        return Surface_wrap(scaled.release());
    } catch (const Exception &error) {
        PyErr_SetString(PyExc_ValueError, error.getMessage().c_str());
    } catch (const std::bad_alloc &) {
        PyErr_NoMemory();
    }
    return nullptr;
}

PyDoc_STRVAR(Surface_saveBMP__doc__,
"saveBMP() -> bytes\n\
\n\
Returns the surface encoded as BMP bytes.\n\
");

static PyObject *
Surface_saveBMP(Py_Surface *self)
{
    try {
        const auto size = self->surface->bmpSize();
        if (size > static_cast<std::size_t>(PY_SSIZE_T_MAX)) {
            PyErr_SetString(PyExc_OverflowError, "BMP output is too large for a Python bytes object");
            return nullptr;
        }
#if defined(__cpp_lib_spanstream)
        const auto release = [](PyObject *object) { Py_DECREF(object); };
        std::unique_ptr<PyObject, decltype(release)> result(
            PyBytes_FromStringAndSize(nullptr, static_cast<Py_ssize_t>(size)), release);
        if (!result)
            return nullptr;
        // Do not expose the uninitialized bytes until the encoder has filled them.
        std::ospanstream output(std::span(PyBytes_AS_STRING(result.get()), static_cast<std::size_t>(size)));
        if (!self->surface->saveBMP(output) || output.span().size() != size) {
            PyErr_SetString(PyExc_OSError, "Could not encode complete BMP output");
            return nullptr;
        }
        return result.release();
#else
        std::stringbuf buffer;
        std::ostream output(&buffer);
        if (!self->surface->saveBMP(output) || buffer.view().size() != size) {
            PyErr_SetString(PyExc_OSError, "Could not encode complete BMP output");
            return nullptr;
        }
        return PyBytes_FromStringAndSize(buffer.view().data(), static_cast<Py_ssize_t>(size));
#endif
    } catch (const Exception &e) {
        PyErr_Format(PyExc_Exception, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
        return nullptr;
    } catch (const std::bad_alloc &) {
        return PyErr_NoMemory();
    }
}

PyDoc_STRVAR(Surface_saveCPS__doc__,
"saveCPS(embed_palette=True) -> bytes\n"
"\n"
"Encode a 320x200 indexed surface as CPS, optionally embedding its VGA palette.\n"
"The palette is stored with six bits per channel.\n");

static PyObject*
Surface_saveCPS(Py_Surface* self, PyObject* args, PyObject* kwargs)
{
    static char embedPaletteName[] = "embed_palette";
    static char* keywords[] = {embedPaletteName, nullptr};
    int embedPalette = 1;
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|p:saveCPS", keywords, &embedPalette))
        return nullptr;

    try {
        std::ostringstream output(std::ios::binary);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        if (!CpsFile::saveCPS(output, *self->surface, embedPalette != 0)) {
            PyErr_SetString(PyExc_OSError, "Could not encode complete CPS output");
            return nullptr;
        }
        const auto bytes = output.view();
        // The CPS header limits the file to at most 65,537 bytes.
        return PyBytes_FromStringAndSize(bytes.data(), static_cast<Py_ssize_t>(bytes.size()));
    } catch (const Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(), error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::ios_base::failure& error) {
        PyErr_SetString(PyExc_OSError, error.what());
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return nullptr;
}

static PyObject* Surface_savePCX(PyObject* object, PyObject*)
{
    const auto* self = reinterpret_cast<Py_Surface*>(object);
    try {
        std::ostringstream output(std::ios::binary);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        if (!PcxFile::savePCX(output, *self->surface)) {
            PyErr_SetString(PyExc_OSError, "Could not encode complete PCX output");
            return nullptr;
        }
        const auto bytes = output.view();
        if (bytes.size() > static_cast<std::size_t>(PY_SSIZE_T_MAX)) {
            PyErr_SetString(PyExc_OverflowError, "PCX is too large for Python bytes");
            return nullptr;
        }
        return PyBytes_FromStringAndSize(bytes.data(), static_cast<Py_ssize_t>(bytes.size()));
    } catch (const Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(), error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::ios_base::failure& error) {
        PyErr_SetString(PyExc_OSError, error.what());
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return nullptr;
}

PyDoc_STRVAR(Surface_fromPixels__doc__,
"fromPixels(width, height, bpp, data, palette=None) -> Surface\n"
"\n"
"Copy packed, top-down pixels from a contiguous bytes-like object.\n"
"Use 8-bit indices with an optional Palette, or 24-bit RGB triples.\n");

static PyObject*
Surface_fromPixels(PyObject*, PyObject* args, PyObject* kwargs)
{
    pyEastwood::Buffer data;
    static char widthName[] = "width";
    static char heightName[] = "height";
    static char bppName[] = "bpp";
    static char dataName[] = "data";
    static char paletteName[] = "palette";
    static char* keywords[] = {widthName, heightName, bppName, dataName, paletteName, nullptr};
    int width, height, bpp;
    PyObject* paletteObject = Py_None;
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "iiiy*|O:fromPixels", keywords,
                                     &width, &height, &bpp, &data.view, &paletteObject))
        return nullptr;

    if (bpp != 8 && bpp != 24) {
        PyErr_SetString(PyExc_ValueError, "Surface requires 8-bit indexed or 24-bit RGB pixels");
        return nullptr;
    }
    const auto bytesPerPixel = bpp / 8;
    if (width <= 0 || height <= 0 || width > std::numeric_limits<uint16_t>::max() / bytesPerPixel ||
        height > std::numeric_limits<uint16_t>::max()) {
        PyErr_SetString(PyExc_ValueError, "Unsupported surface dimensions");
        return nullptr;
    }
    const auto expected = static_cast<int64_t>(width) * height * bytesPerPixel;
    if (expected > std::numeric_limits<int32_t>::max() || expected != data.view.len) {
        PyErr_SetString(PyExc_ValueError, "Pixel data length does not match surface dimensions");
        return nullptr;
    }

    const Palette* colors = nullptr;
    if (paletteObject != Py_None) {
        if (!PyObject_TypeCheck(paletteObject, &Palette_Type)) {
            PyErr_SetString(PyExc_TypeError, "palette must be a Palette object or None");
            return nullptr;
        }
        colors = reinterpret_cast<Py_Palette*>(paletteObject)->palette;
        if (!colors) {
            PyErr_SetString(PyExc_ValueError, "Palette is not initialized");
            return nullptr;
        }
        if (bpp != 8) {
            PyErr_SetString(PyExc_ValueError, "A palette is only supported with indexed pixels");
            return nullptr;
        }
    }

    try {
        auto surface = std::make_unique<Surface>(width, height, static_cast<uint8_t>(bpp),
                                                 colors ? *colors : Palette(0));
        const auto pixels = surface->pixels();
        std::memcpy(pixels.data(), data.view.buf, pixels.size());
        return Surface_wrap(surface.release());
    } catch (const Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(), error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return nullptr;
}

PyDoc_STRVAR(Surface_fromBMP__doc__,
"fromBMP(data) -> Surface\n"
"Decode uncompressed 8-bit indexed or 24-bit RGB BMP bytes.\n");

static PyObject* Surface_fromBMP(PyObject*, PyObject* args)
{
    pyEastwood::Buffer source;
    if (!PyArg_ParseTuple(args, "y*:fromBMP", &source.view))
        return nullptr;
    try {
        const std::string bytes(static_cast<const char*>(source.view.buf),
                                static_cast<std::size_t>(source.view.len));
        std::istringstream input(bytes, std::ios::binary | std::ios::in);
        return Surface_wrap(new Surface(BmpFile(input).getSurface()));
    } catch (const eastwood::Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s",
                     error.getLocation().c_str(), error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    }
    return nullptr;
}

static PyMethodDef Surface_methods[] = {
    {"fromBMP", Surface_fromBMP, METH_VARARGS | METH_STATIC, Surface_fromBMP__doc__},
    {"fromPixels", (PyCFunction)(void(*)(void))Surface_fromPixels, METH_VARARGS | METH_KEYWORDS | METH_STATIC,
     Surface_fromPixels__doc__},
    {"getPixels", (PyCFunction)Surface_getPixels, METH_NOARGS, Surface_getPixels__doc__},
    {"getScaled", (PyCFunction)Surface_getScaled, METH_VARARGS, Surface_getScaled__doc__},
    {"saveBMP", (PyCFunction)Surface_saveBMP, METH_NOARGS, Surface_saveBMP__doc__},
    {"saveCPS", (PyCFunction)(void(*)(void))Surface_saveCPS, METH_VARARGS | METH_KEYWORDS,
     Surface_saveCPS__doc__},
    {"savePCX", Surface_savePCX, METH_NOARGS, "Encode the indexed surface as PCX bytes."},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};

static PyMemberDef Surface_members[] = {
    {const_cast<char*>("width"), T_USHORT, offsetof(Py_Surface, width), READONLY, nullptr},
    {const_cast<char*>("height"), T_USHORT, offsetof(Py_Surface, height), READONLY, nullptr},
    {const_cast<char*>("bpp"), T_UBYTE, offsetof(Py_Surface, bpp), READONLY, nullptr},
    {nullptr, 0, 0, 0, nullptr}
};

PyTypeObject Surface_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.Surface";
    type.tp_basicsize = sizeof(Py_Surface);
    type.tp_dealloc = (destructor)Surface_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT;
    type.tp_as_buffer = &Surface_buffer;
    type.tp_methods = Surface_methods;
    type.tp_members = Surface_members;
    type.tp_alloc = PyType_GenericAlloc;
    return type;
}();
