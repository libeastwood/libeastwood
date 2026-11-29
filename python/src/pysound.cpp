#include <istream>
#include <fstream>
#include <sstream>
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

PyDoc_STRVAR(Sound_getBuffer__doc__,
"getBuffer() -> bytes\n\
\n\
Returns the sound buffer from memory (mainly for debugging).\n\
");

static PyObject *
Sound_getBuffer(Py_Sound *self)
{
    return PyBytes_FromStringAndSize(reinterpret_cast<const char*>(static_cast<uint8_t*>(*self->sound)), self->sound->size());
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
    std::stringbuf rdbuf;
    std::ostream output(&rdbuf);
    if(!output.good()) {
	PyErr_SetFromErrno(PyExc_IOError);
	return nullptr;
    }

    try {
        self->sound->saveWAV(output);
    } catch (const Exception &e) {
        PyErr_Format(PyExc_ValueError, "%s: %s", e.getLocation().c_str(), e.getMessage().c_str());
        return nullptr;
    }
    std::string buf = rdbuf.str();
    PyObject *ret = PyBytes_FromStringAndSize(buf.c_str(), buf.size());
    return ret;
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
    type.tp_methods = Sound_methods;
    type.tp_members = Sound_members;
    type.tp_alloc = PyType_GenericAlloc;
    return type;
}();
