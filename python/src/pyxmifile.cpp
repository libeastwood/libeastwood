#include "pyxmifile.h"

#include <cstring>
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
    } catch (const std::invalid_argument& error) {
        PyErr_SetString(PyExc_ValueError, error.what());
    } catch (const std::length_error& error) {
        PyErr_SetString(PyExc_ValueError, error.what());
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

std::span<const uint8_t> oplData(const pyEastwood::Buffer& input)
{
    return {static_cast<const uint8_t*>(input.view.buf), static_cast<std::size_t>(input.view.len)};
}

PyObject* patchBytes(const eastwood::OplPatch& patch)
{
    return PyBytes_FromStringAndSize(reinterpret_cast<const char*>(patch.registers.data()),
                                     static_cast<Py_ssize_t>(patch.registers.size()));
}

PyObject* xmiReadOplIbk(PyObject*, PyObject* args)
{
    pyEastwood::Buffer input;
    if (!PyArg_ParseTuple(args, "y*:readOplIbk", &input.view))
        return nullptr;
    try {
        const auto bank = eastwood::readOplIbk(oplData(input));
        auto* result = PyDict_New();
        if (!result) return nullptr;
        for (std::size_t i = 0; i < bank.size(); ++i) {
            auto* key = PyLong_FromSize_t(i);
            auto* value = key ? patchBytes(bank[i]) : nullptr;
            const bool ok = value && PyDict_SetItem(result, key, value) == 0;
            Py_XDECREF(value);
            Py_XDECREF(key);
            if (!ok) {
                Py_DECREF(result);
                return nullptr;
            }
        }
        return result;
    } catch (...) {
        translateXmiError();
        return nullptr;
    }
}

PyObject* xmiReadOplSbi(PyObject*, PyObject* args)
{
    pyEastwood::Buffer input;
    if (!PyArg_ParseTuple(args, "y*:readOplSbi", &input.view))
        return nullptr;
    try {
        return patchBytes(eastwood::readOplSbi(oplData(input)));
    } catch (...) {
        translateXmiError();
        return nullptr;
    }
}

PyObject* xmiReadOplAdl(PyObject*, PyObject* args, PyObject* kwargs)
{
    static char dataName[] = "data";
    static char instrumentName[] = "instrument";
    static char entriesName[] = "tableEntries";
    static char* keywords[] = {dataName, instrumentName, entriesName, nullptr};
    pyEastwood::Buffer input;
    Py_ssize_t instrument, entries = 250;
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "y*n|n:readOplAdl", keywords,
                                     &input.view, &instrument, &entries))
        return nullptr;
    try {
        return patchBytes(eastwood::readOplAdl(oplData(input), static_cast<std::size_t>(instrument),
                                               static_cast<std::size_t>(entries)));
    } catch (...) {
        translateXmiError();
        return nullptr;
    }
}

bool loadPatches(PyObject* mapping, std::array<eastwood::OplPatch, 128>& patches)
{
    if (mapping == Py_None) return true;
    if (!PyDict_Check(mapping)) {
        PyErr_SetString(PyExc_TypeError, "OPL patches must be a dict of integer keys and bytes");
        return false;
    }
    Py_ssize_t pos = 0;
    PyObject *key, *value;
    while (PyDict_Next(mapping, &pos, &key, &value)) {
        if (!PyLong_Check(key) || !PyBytes_Check(value)) {
            PyErr_SetString(PyExc_TypeError, "Expected integer patch number and bytes data");
            return false;
        }
        const auto number = PyLong_AsLong(key);
        if (number == -1 && PyErr_Occurred()) return false;
        if (number < 0 || number >= 128) {
            PyErr_SetString(PyExc_ValueError, "Patch number must be between 0 and 127");
            return false;
        }
        auto& registers = patches[static_cast<std::size_t>(number)].registers;
        if (PyBytes_GET_SIZE(value) != static_cast<Py_ssize_t>(registers.size())) {
            PyErr_SetString(PyExc_ValueError, "An OPL2 patch must contain exactly 11 bytes");
            return false;
        }
        std::memcpy(registers.data(), PyBytes_AS_STRING(value), registers.size());
    }
    return true;
}

PyObject* xmiRenderOpl(PyObject* object, PyObject* args, PyObject* kwargs)
{
    static char trackName[] = "track";
    static char rateName[] = "sampleRate";
    static char durationName[] = "maxDurationSeconds";
    static char programsName[] = "programs";
    static char percussionName[] = "percussion";
    static char* keywords[] = {trackName, rateName, durationName, programsName,
                               percussionName, nullptr};
    Py_ssize_t track = 0, rate = 44100, maxSeconds = 300;
    PyObject *programs = Py_None, *percussion = Py_None;
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|nnn$OO:renderOpl", keywords,
                                     &track, &rate, &maxSeconds, &programs, &percussion))
        return nullptr;
    const auto* tracks = xmiTracks(object);
    if (!tracks) return nullptr;
    if (track < 0 || static_cast<std::size_t>(track) >= tracks->size()) {
        PyErr_SetString(PyExc_IndexError, "XMI track index out of range");
        return nullptr;
    }
    if (rate < 8000 || rate > 96000 || maxSeconds < 1 || maxSeconds > 300) {
        PyErr_SetString(PyExc_ValueError, "Unsupported MIDI output rate or duration cap");
        return nullptr;
    }
    eastwood::OplBank bank;
    if (!loadPatches(programs, bank.programs) || !loadPatches(percussion, bank.percussion))
        return nullptr;
    try {
        const auto& midi = (*tracks)[static_cast<std::size_t>(track)];
        const auto pcm = eastwood::renderMidiOpl(
            {reinterpret_cast<const uint8_t*>(midi.data()), midi.size()}, bank,
            static_cast<uint32_t>(rate), static_cast<uint32_t>(maxSeconds));
        // Fill the only Python allocation directly, including on big-endian hosts.
        auto* result = PyBytes_FromStringAndSize(nullptr, static_cast<Py_ssize_t>(pcm.size() * 2));
        if (!result) return nullptr;
        auto* bytes = PyBytes_AS_STRING(result);
        for (std::size_t i = 0; i < pcm.size(); ++i) {
            const auto value = static_cast<uint16_t>(pcm[i]);
            bytes[2 * i] = static_cast<char>(value);
            bytes[2 * i + 1] = static_cast<char>(value >> 8);
        }
        return result;
    } catch (...) {
        translateXmiError();
    }
    return nullptr;
}

PyMethodDef xmiMethods[] = {
    {"readOplIbk", xmiReadOplIbk, METH_VARARGS | METH_STATIC,
     "readOplIbk(data) returns a dictionary of 128 OPL patches for renderOpl."},
    {"readOplSbi", xmiReadOplSbi, METH_VARARGS | METH_STATIC,
     "readOplSbi(data) returns the 11 register bytes of a single SBI instrument."},
    {"readOplAdl", (PyCFunction)(void(*)(void))xmiReadOplAdl,
     METH_VARARGS | METH_KEYWORDS | METH_STATIC,
     "readOplAdl(data, instrument, tableEntries=250) extracts a Westwood ADL patch."},
    {"saveMIDI", xmiSaveMIDI, METH_VARARGS, "saveMIDI([track=0]): return one standard MIDI file."},
    {"renderOpl", (PyCFunction)(void(*)(void))xmiRenderOpl,
     METH_VARARGS | METH_KEYWORDS,
     "renderOpl(track=0, sampleRate=44100, maxDurationSeconds=300, *, programs=None, "
     "percussion=None) returns PCM16LE. Patch dictionaries map 0..127 to 11 register bytes."},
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
