#include <istream>
#include <fstream>
#include <sstream>
#include <limits>
#include <memory>
#include <utility>
#include <version>
#if defined(__cpp_lib_spanstream)
#include <spanstream>
#endif
#include "pyeastwood.h"
#include <structmember.h>

#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"
#include "eastwood/Sound.h"

#include "pysound.h"

using namespace eastwood;

PyObject *
Sound_wrap(Sound *sound)
{
    auto *self = reinterpret_cast<Py_Sound*>(Sound_Type.tp_alloc(&Sound_Type, 0));
    if (!self) {
        delete sound;
        return nullptr;
    }
    self->sound = sound;
    self->channels = sound->channels();
    self->frequency = sound->frequency();
    self->format = sound->format();
    return reinterpret_cast<PyObject*>(self);
}

static void
Sound_dealloc(Py_Sound *self)
{
    if(self->sound)
    	delete self->sound;
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

static int
Sound_getbuffer(PyObject *object, Py_buffer *view, int flags)
{
    const auto *self = reinterpret_cast<const Py_Sound*>(object);
    const auto samples = self->sound->samples();
    if (samples.size() > static_cast<std::size_t>(PY_SSIZE_T_MAX)) {
        PyErr_SetString(PyExc_OverflowError, "PCM data is too large for a Python view");
        return -1;
    }
    // PyBuffer_FillInfo keeps the Sound alive until the view is released.
    return PyBuffer_FillInfo(view, object, const_cast<uint8_t*>(samples.data()),
                            static_cast<Py_ssize_t>(samples.size()), 1, flags);
}

static PyBufferProcs Sound_buffer = {Sound_getbuffer, nullptr};

PyDoc_STRVAR(Sound_getBuffer__doc__,
"getBuffer() -> bytes\n\
\n\
Returns a copy of the PCM bytes. Use memoryview(sound) for a read-only view.\n\
");

static PyObject *
Sound_getBuffer(Py_Sound *self)
{
    const auto samples = self->sound->samples();
    if (samples.size() > static_cast<std::size_t>(PY_SSIZE_T_MAX)) {
        PyErr_SetString(PyExc_OverflowError, "PCM data is too large for a Python bytes object");
        return nullptr;
    }
    return PyBytes_FromStringAndSize(reinterpret_cast<const char*>(samples.data()),
                                     static_cast<Py_ssize_t>(samples.size()));
}

PyDoc_STRVAR(Sound_getResampled__doc__,
"getResampled(channels, frequency, format, interpolator) -> Sound object\n\
\n\
Returns a resampled Sound object using format & interpolator.\n\
Available formats and interpolators are FMT_* & I_* constants.\n\
");

static PyObject *
Sound_getResampled(Py_Sound *self, PyObject *args)
{
    int channels, interpolator;
    PyObject *rate;
    int format;
    if (!PyArg_ParseTuple(args, "iOii:getResampled", &channels, &rate, &format, &interpolator))
        return nullptr;
    const auto frequency = PyLong_AsUnsignedLong(rate);
    if (PyErr_Occurred())
        return nullptr;
    if (channels < 1 || channels > UINT8_MAX || frequency < 1 || frequency > UINT32_MAX ||
        format < 0 || format > UINT16_MAX || interpolator < I_SINC_BEST_QUALITY ||
        interpolator > I_LINEAR) {
        PyErr_SetString(PyExc_ValueError, "invalid channel count, rate, format or interpolator");
        return nullptr;
    }

    try {
        return Sound_wrap(new Sound(self->sound->getResampled(static_cast<uint8_t>(channels),
            static_cast<uint32_t>(frequency), static_cast<AudioFormat>(format),
            static_cast<Interpolator>(interpolator))));
    } catch (const Exception &e) {
        PyErr_Format(PyExc_ValueError, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
    } catch (const std::bad_alloc &) {
        PyErr_NoMemory();
    }
    return nullptr;
}

PyDoc_STRVAR(Sound_saveWAV__doc__,
"saveWAV() -> bytes\n\
\n\
Returns the sound encoded as WAV bytes.\n\
");

static PyObject *
Sound_saveWAV(Py_Sound *self)
{
    try {
        const auto size = self->sound->wavSize();
        if (size - 8 > (std::numeric_limits<uint32_t>::max)()) {
            PyErr_SetString(PyExc_ValueError, "WAV exceeds the RIFF size limit");
            return nullptr;
        }
        if (size > static_cast<uint64_t>(PY_SSIZE_T_MAX)) {
            PyErr_SetString(PyExc_OverflowError, "WAV is too large for a Python bytes object");
            return nullptr;
        }
#if defined(__cpp_lib_spanstream)
        const auto release = [](PyObject *object) { Py_DECREF(object); };
        std::unique_ptr<PyObject, decltype(release)> result(
            PyBytes_FromStringAndSize(nullptr, static_cast<Py_ssize_t>(size)), release);
        if (!result)
            return nullptr;
        // The new bytes object is not exposed until encoding writes every byte.
        std::ospanstream output(std::span(PyBytes_AS_STRING(result.get()), static_cast<std::size_t>(size)));
        self->sound->saveWAV(output);
        if (!output || output.span().size() != size) {
            PyErr_SetString(PyExc_OSError, "Could not encode complete WAV output");
            return nullptr;
        }
        return result.release();
#else
        std::ostringstream output;
        self->sound->saveWAV(output);
        if (!output) {
            PyErr_SetString(PyExc_OSError, "Could not encode WAV output");
            return nullptr;
        }
        const auto bytes = std::move(output).str();
        return PyBytes_FromStringAndSize(bytes.data(), static_cast<Py_ssize_t>(bytes.size()));
#endif
    } catch (const Exception &e) {
        PyErr_Format(PyExc_ValueError, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
        return nullptr;
    } catch (const std::bad_alloc &) {
        return PyErr_NoMemory();
    }
}

static PyMethodDef Sound_methods[] = {
    {"getBuffer", (PyCFunction)Sound_getBuffer, METH_NOARGS, Sound_getBuffer__doc__},
    {"getResampled", (PyCFunction)Sound_getResampled, METH_VARARGS, Sound_getResampled__doc__},
    {"saveWAV", (PyCFunction)Sound_saveWAV, METH_NOARGS, Sound_saveWAV__doc__},
    {nullptr, nullptr, 0, nullptr}		/* sentinel */
};

static PyMemberDef Sound_members[] = {
    {const_cast<char*>("channels"), T_UBYTE, offsetof(Py_Sound, channels), READONLY, nullptr},
    {const_cast<char*>("frequency"), T_UINT, offsetof(Py_Sound, frequency), READONLY, nullptr},
    {const_cast<char*>("format"), T_INT, offsetof(Py_Sound, format), READONLY, nullptr},
    {nullptr, 0, 0, 0, nullptr}
};

PyTypeObject Sound_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.Sound";
    type.tp_basicsize = sizeof(Py_Sound);
    type.tp_dealloc = (destructor)Sound_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT;
    type.tp_as_buffer = &Sound_buffer;
    type.tp_methods = Sound_methods;
    type.tp_members = Sound_members;
    type.tp_alloc = PyType_GenericAlloc;
    return type;
}();
