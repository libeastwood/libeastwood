#ifndef EASTWOOD_PYTHON_FRAME_WRITER_H
#define EASTWOOD_PYTHON_FRAME_WRITER_H

#include <memory>
#include <sstream>
#include <vector>

#include "pyeastwood.h"
#include "pysurface.h"
#include "eastwood/Exception.h"

namespace pyEastwood {

using FrameWriter = bool (*)(std::ostream&, std::span<const eastwood::Surface>);

inline PyObject* writeIndexedFrames(PyObject* frames, const char* format,
                                   Py_ssize_t maxFrames, int maxHeight, FrameWriter writeFrames)
{
    const auto release = [](PyObject* value) { Py_DECREF(value); };
    std::unique_ptr<PyObject, decltype(release)> sequence(
        PySequence_Fast(frames, "frames must be a sequence of Surface objects"), release);
    if (!sequence)
        return nullptr;
    const auto count = PySequence_Fast_GET_SIZE(sequence.get());
    if (count == 0 || count > maxFrames) {
        PyErr_Format(PyExc_ValueError, "Unsupported Dune II %s frame count", format);
        return nullptr;
    }

    try {
        std::vector<eastwood::Surface> surfaces;
        surfaces.reserve(static_cast<std::size_t>(count));
        for (Py_ssize_t i = 0; i < count; ++i) {
            PyObject* object = PySequence_Fast_GET_ITEM(sequence.get(), i);
            if (!PyObject_TypeCheck(object, &Surface_Type)) {
                PyErr_Format(PyExc_TypeError, "frames[%zd] must be a Surface object", i);
                return nullptr;
            }
            const auto* surface = reinterpret_cast<const Py_Surface*>(object)->surface;
            if (!surface || surface->bpp() != 8 || surface->height() > maxHeight) {
                PyErr_Format(PyExc_ValueError, "frames[%zd] must be an indexed %s surface", i, format);
                return nullptr;
            }
            surfaces.emplace_back(*surface);
        }

        std::ostringstream output(std::ios::binary);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        if (!writeFrames(output, surfaces)) {
            PyErr_Format(PyExc_OSError, "Could not encode complete %s output", format);
            return nullptr;
        }
        const auto bytes = output.view();
        if (bytes.size() > static_cast<std::size_t>(PY_SSIZE_T_MAX)) {
            PyErr_Format(PyExc_OverflowError, "%s output is too large for Python bytes", format);
            return nullptr;
        }
        return PyBytes_FromStringAndSize(bytes.data(), static_cast<Py_ssize_t>(bytes.size()));
    } catch (const eastwood::Exception& error) {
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

} // namespace pyEastwood

#endif
