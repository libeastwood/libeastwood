#include "pyxmifile.h"

#include <memory>
#include <string>
#include <vector>
#include <stdexcept>

#include "eastwood/Exception.h"
#include "eastwood/XmiFile.h"
#include "eastwood/XmidiOpl.h"
#include "pybuffer.h"
#include "pyinputstream.h"

namespace {

using Tracks = std::vector<std::string>;

struct Py_XmiFile {
    PyObject_HEAD
    Tracks* tracks;
};

void translateXmiError()
{
    try {
        throw;
    } catch (const eastwood::Exception& error) {
        PyErr_Format(PyExc_ValueError, "%s: %s", error.getLocation().c_str(),
                     error.getMessage().c_str());
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::ios_base::failure& error) {
        PyErr_SetString(PyExc_OSError, error.what());
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError, error.what());
    } catch (...) {
        PyErr_SetString(PyExc_RuntimeError, "Unknown XMI error");
    }
}

int xmiInit(PyObject* object, PyObject* args, PyObject* keywords)
{
    if (keywords && PyDict_Size(keywords)) {
        PyErr_SetString(PyExc_TypeError, "XmiFile does not take keyword arguments");
        return -1;
    }
    pyEastwood::Buffer buffer;
    if (!PyArg_ParseTuple(args, "y*:XmiFile", &buffer.view))
        return -1;
    auto* self = reinterpret_cast<Py_XmiFile*>(object);
    try {
        auto stream = pyEastwood::openInputStream(buffer.view);
        auto replacement = std::make_unique<Tracks>(eastwood::XmiFile::decodeMidi(*stream));
        delete self->tracks;
        self->tracks = replacement.release();
        return 0;
    } catch (...) {
        translateXmiError();
        return -1;
    }
}

void xmiDealloc(PyObject* object)
{
    delete reinterpret_cast<Py_XmiFile*>(object)->tracks;
    Py_TYPE(object)->tp_free(object);
}

const Tracks* xmiTracks(PyObject* object)
{
    const auto* tracks = reinterpret_cast<Py_XmiFile*>(object)->tracks;
    if (!tracks)
        PyErr_SetString(PyExc_RuntimeError, "XmiFile is not initialized");
    return tracks;
}

Py_ssize_t xmiLength(PyObject* object)
{
    const auto* tracks = xmiTracks(object);
    return tracks ? static_cast<Py_ssize_t>(tracks->size()) : -1;
}

PyObject* xmiSaveMIDI(PyObject* object, PyObject* args)
{
    Py_ssize_t track = 0;
    if (!PyArg_ParseTuple(args, "|n:saveMIDI", &track))
        return nullptr;
    const auto* tracks = xmiTracks(object);
    if (!tracks)
        return nullptr;
    if (track < 0 || static_cast<std::size_t>(track) >= tracks->size()) {
        PyErr_SetString(PyExc_IndexError, "XMI track index out of range");
        return nullptr;
    }
    const auto& bytes = (*tracks)[static_cast<std::size_t>(track)];
    return PyBytes_FromStringAndSize(bytes.data(), static_cast<Py_ssize_t>(bytes.size()));
}

PyObject* xmiRenderOpl(PyObject* object, PyObject* args, PyObject* kwargs)
{
    static char trackName[] = "track";
    static char rateName[] = "sampleRate";
    static char durationName[] = "maxDurationSeconds";
    static char* keywords[] = {trackName, rateName, durationName, nullptr};
    Py_ssize_t track=0;
    unsigned rate=44100, maxSeconds=300;
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|nII:renderOpl", keywords,
                                      &track, &rate, &maxSeconds))
        return nullptr;
    const auto* tracks=xmiTracks(object);
    if (!tracks) return nullptr;
    if (track<0 || static_cast<std::size_t>(track)>=tracks->size()) {
        PyErr_SetString(PyExc_IndexError, "XMI track index out of range");
        return nullptr;
    }
    try {
        const auto& midi=(*tracks)[static_cast<std::size_t>(track)];
        const auto pcm=eastwood::renderMidiOpl(
            {reinterpret_cast<const uint8_t*>(midi.data()),midi.size()},rate,maxSeconds);
        // Deterministic, explicit signed little-endian 16-bit samples.
        std::string bytes(pcm.size()*2,'\\0');
        for(std::size_t i=0;i<pcm.size();++i) {
            const auto value=static_cast<uint16_t>(pcm[i]);
            bytes[2*i]=static_cast<char>(value);
            bytes[2*i+1]=static_cast<char>(value>>8);
        }
        return PyBytes_FromStringAndSize(bytes.data(),static_cast<Py_ssize_t>(bytes.size()));
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::invalid_argument& error) {
        PyErr_SetString(PyExc_ValueError,error.what());
    } catch (const std::length_error& error) {
        PyErr_SetString(PyExc_ValueError,error.what());
    } catch (const std::exception& error) {
        PyErr_SetString(PyExc_RuntimeError,error.what());
    }
    return nullptr;
}

PyMethodDef xmiMethods[] = {
    {"saveMIDI", xmiSaveMIDI, METH_VARARGS, "saveMIDI([track=0]): return one standard MIDI file."},
    {"renderOpl", (PyCFunction)(void(*)(void))xmiRenderOpl,
     METH_VARARGS | METH_KEYWORDS,
     "renderOpl(track=0, sampleRate=44100, maxDurationSeconds=300): mono PCM16LE bytes."},
    {nullptr, nullptr, 0, nullptr},
};

PySequenceMethods xmiSequence = [] {
    PySequenceMethods methods{};
    methods.sq_length = xmiLength;
    return methods;
}();

} // namespace

PyTypeObject XmiFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.XmiFile";
    type.tp_basicsize = sizeof(Py_XmiFile);
    type.tp_dealloc = xmiDealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT;
    type.tp_doc = "XmiFile(data): load XMIDI tracks from a bytes-like object.";
    type.tp_methods = xmiMethods;
    type.tp_as_sequence = &xmiSequence;
    type.tp_init = xmiInit;
    type.tp_new = PyType_GenericNew;
    return type;
}();
