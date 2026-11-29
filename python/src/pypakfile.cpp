// TODO: This is *very* crude for now, need to figure out some neat way for
// 	 python to deal with C++ streams ...
#include <istream>
#include <fstream>
#include <sstream>
#include <string_view>

#include "eastwood/StdDef.h"
#include "eastwood/Exception.h"

#include "pyeastwood.h"
#include "pypakfile.h"


using namespace eastwood;

namespace {

void setPakError(const Exception &error)
{
    PyErr_Format(PyExc_OSError, "%s: %s", error.getLocation().c_str(), error.getMessage().c_str());
}

template <auto method, typename... Args>
PyObject *pakMethod(Py_PakFile *self, Args... args)
{
    if (!self->pakFile) {
        PyErr_SetString(PyExc_ValueError, "PAK archive is not initialized");
        return nullptr;
    }

    // These methods keep the GIL while accessing the shared member stream.
    try {
        return method(self, args...);
    } catch (const Exception &error) {
        setPakError(error);
    } catch (const std::bad_alloc &) {
        PyErr_NoMemory();
    } catch (const std::exception &error) {
        PyErr_SetString(PyExc_OSError, error.what());
    }
    return nullptr;
}

}

PyDoc_STRVAR(PakFile_init__doc__,
"PakFile(filename=name [, create=False, read_only=False]) -> file object.\n\
\n\
Open a PAK archive file. If create is True, it will create a new, empty\n\
archive. If read_only is True, the archive cannot be modified.\n\
");

static int
PakFile_init(Py_PakFile *self, PyObject *args, PyObject *kwargs)
{
    const char *fileName;
    PyObject *create = Py_False;
    PyObject *readOnly = Py_False;
    std::ios_base::openmode mode = std::ios_base::in | std::ios_base::binary;
    static char *kwlist[] = {const_cast<char*>("filename"), const_cast<char*>("create"),
                            const_cast<char*>("read_only"), nullptr};

    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "s|OO:PakFile", kwlist,
                                     &fileName, &create, &readOnly))
        return -1;
    if (!PyBool_Check(create) || !PyBool_Check(readOnly)) {
        PyErr_SetString(PyExc_TypeError, "create and read_only must be True or False");
        return -1;
    }
    if (create == Py_True && readOnly == Py_True) {
        PyErr_SetString(PyExc_ValueError, "cannot create a read-only PAK archive");
        return -1;
    }
    if (self->pakFile) {
        PyErr_SetString(PyExc_RuntimeError, "PAK archive is already initialized");
        return -1;
    }
    const bool archiveReadOnly = readOnly == Py_True;
    if (!archiveReadOnly)
        mode |= std::ios_base::out;
    if (create == Py_True)
        mode |= std::ios_base::trunc;

    try {
        // PyArg_ParseTuple's "s" supplies UTF-8, not the Windows ANSI code page.
        // Keep the same native path for both opening and resizing the archive.
        const std::string_view utf8(fileName);
        auto path = std::make_unique<std::filesystem::path>(
            std::u8string(utf8.begin(), utf8.end()));
        auto stream = std::make_unique<std::fstream>(*path, mode);
        if (!*stream) {
            PyErr_SetFromErrnoWithFilename(PyExc_OSError, fileName);
            return -1;
        }
        auto pakFile = std::make_unique<PakFile>(*stream);
        self->readOnly = archiveReadOnly;
        self->archivePath = path.release();
        self->stream = stream.release();
        self->pakFile = pakFile.release();
        return 0;
    } catch (const Exception &error) {
        setPakError(error);
    } catch (const std::bad_alloc &) {
        PyErr_NoMemory();
    } catch (const std::exception &e) {
        PyErr_SetString(PyExc_OSError, e.what());
    }
    return -1;
}

static PyObject *
PakFile_alloc(PyTypeObject *type, Py_ssize_t nitems)
{
    Py_PakFile *self = (Py_PakFile *)PyType_GenericAlloc(type, nitems);
    if (!self)
        return nullptr;
    self->pakFile = nullptr;
    self->stream = nullptr;
    self->archivePath = nullptr;
    self->readOnly = false;
    self->mode = std::ios_base::binary;

    return (PyObject *)self;
}

PyDoc_STRVAR(PakFile_close__doc__,
"close() -> None\n\
\n\
Close the file. Sets data attribute .closed to true. A closed file\n\
cannot be used for further I/O operations. close() may be called more\n\
than once without error.\n\
");

static PyObject *
PakFile_close(Py_PakFile *self, PyObject *)
{

    self->mode = std::ios_base::binary;
    self->pakFile->close();


    Py_RETURN_NONE;
}

static void
PakFile_dealloc(Py_PakFile *self)
{
    int32_t sizediff = 0;
    if (self->pakFile) {
        // Finish a pending member write while the archive is still open.
        try {
            self->pakFile->close();
            if (!self->readOnly)
                sizediff = self->pakFile->sizediff();
        } catch (...) {
            // Deallocation must release the archive even after a write failure.
        }
        delete self->pakFile;
    }
    if (self->stream) {
        self->stream->close();
        if (!self->stream->fail() && sizediff < 0)
            truncateFilePath(*self->archivePath,
                         static_cast<uint32_t>(-static_cast<int64_t>(sizediff)));
        delete self->stream;
    }
    delete self->archivePath;
    Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyDoc_STRVAR(PakFile_listfiles__doc__,
"listfiles() -> tuple.\n\
\n\
Returns the names of the files available in the archive.\n\
");

static PyObject *
PakFile_listfiles(Py_PakFile *self, PyObject *)
{
    PyObject *fileList = PyTuple_New(self->pakFile->entries());
    if (!fileList)
        return nullptr;
    for (uint32_t i = 0; i < self->pakFile->entries(); ++i) {
        auto name = self->pakFile->getFileName(i);
        PyObject *entry = PyUnicode_DecodeFSDefaultAndSize(name.data(), name.size());
        if (!entry) {
            Py_DECREF(fileList);
            return nullptr;
        }
        PyTuple_SET_ITEM(fileList, i, entry);
    }
    return fileList;
}

PyDoc_STRVAR(PakFile_open__doc__,
"open(name [, mode='r']) -> bool.\n\
\n\
Open a file in the archive. The mode can be the following:\n\
'r'\tOpen file for reading. The stream is positioned at the beginning of\n\
\tthe file.\n\
'r+'\tOpen for reading and writing. The stream is positioned at the\n\
\tbeginning of the file.\n\
'w'\tTruncate file to zero length or create file for writing. The stream\n\
\tis positioned at the beginning of the file.\n\
'w+'\tOpen for reading and writing. The file is created if it does not\n\
\texist, otherwise it is truncated. The stream is positioned at the\n\
\tbeginning of the file.\n\
'a'\tOpen for appending (writing at end of file). The file is created if it\n\
\tdoes not exist. The stream is positioned at the end of the file.\n\
'a+'\tOpen for reading and appending (writing at end of file). The file is\n\
\tcreated if it does not exist. The initial file position for reading is\n\
\tat the  beginning of the file, but output is always appended to the end\n\
\tof the file.\n\
");

static PyObject *
PakFile_open(Py_PakFile *self, PyObject *args, PyObject *kwargs)
{
    const char *name = nullptr;
    const char *mode = "r";
    bool error = false;
    static char *kwlist[] = {const_cast<char*>("name"), const_cast<char*>("mode"), nullptr};

    auto requestedMode = std::ios_base::binary;

    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "s|s:open", kwlist, &name, &mode))
	return nullptr;

    if(mode[0] == 'r') {
	requestedMode |= std::ios_base::in; if(mode[1]){if(mode[1] == '+')
	requestedMode |= std::ios_base::out; else error = true;}
    } else if(mode[0] == 'a') {
	requestedMode |= std::ios_base::in | std::ios_base::out | std::ios_base::ate; if(mode[1]){if(mode[1] == '+')
	requestedMode |= std::ios_base::app; else error = true;}
    } else if(mode[0] == 'w') {
	requestedMode |= std::ios_base::out | std::ios_base::trunc; if(mode[1]){if(mode[1] == '+')
	requestedMode |= std::ios_base::in; else error = true;}
    } else error = true;

    if(error) {
	PyErr_Format(PyExc_ValueError, "invalid mode char %s", mode);
	return nullptr;
    }

    if (self->readOnly && (requestedMode & std::ios_base::out)) {
        PyErr_SetString(PyExc_PermissionError, "PAK archive is read-only");
        return nullptr;
    }

    self->mode = std::ios_base::binary;
    self->pakFile->open(name, requestedMode);
    self->mode = requestedMode;

    Py_RETURN_TRUE;
}

PyDoc_STRVAR(PakFile_delete__doc__,
"delete(name) -> None.\n\
\n\
Deletes file from the archive.\n\
");

static PyObject *
PakFile_delete(Py_PakFile *self, PyObject *args)
{
    const char *name = nullptr;
    if (!PyArg_ParseTuple(args, "s:delete", &name))
        return nullptr;
    if (self->readOnly) {
        PyErr_SetString(PyExc_PermissionError, "PAK archive is read-only");
        return nullptr;
    }
    self->pakFile->close();
    self->mode = std::ios_base::binary;

    self->pakFile->erase(name);

    Py_RETURN_NONE;
}

PyDoc_STRVAR(PakFile_read__doc__,
"read([size]) -> bytes\n\
\n\
Read at most size uncompressed bytes, returned as bytes. If the size\n\
argument is negative or omitted, read until EOF is reached.\n\
");

static PyObject *
PakFile_read(Py_PakFile *self, PyObject *args)
{
    Py_ssize_t requested = -1;
    if (!PyArg_ParseTuple(args, "|n:read", &requested))
        return nullptr;
    if (!self->pakFile->is_open()) {
        PyErr_SetString(PyExc_ValueError, "I/O operation on closed file");
        return nullptr;
    }
    if (!(self->mode & std::ios_base::in)) {
        PyErr_SetString(PyExc_OSError, "file not opened for reading");
        return nullptr;
    }
    if (self->pakFile->eof())
        return PyBytes_FromStringAndSize("", 0);
    const std::streamoff left = self->pakFile->sizeg() - self->pakFile->tellg();
    if (left < 0) {
        PyErr_SetString(PyExc_OSError, "could not determine the remaining PAK entry size");
        return nullptr;
    }
    const auto count = requested < 0 ? left : std::min<std::streamoff>(requested, left);
    if (count > PY_SSIZE_T_MAX) {
        PyErr_SetString(PyExc_OverflowError, "requested data does not fit in a bytes object");
        return nullptr;
    }
    PyObject *result = PyBytes_FromStringAndSize(nullptr, static_cast<Py_ssize_t>(count));
    if (result && count && !self->pakFile->read(PyBytes_AS_STRING(result), count)) {
        Py_DECREF(result);
        PyErr_SetString(PyExc_OSError, "could not read PAK entry");
        return nullptr;
    }
    return result;
}


PyDoc_STRVAR(PakFile_write__doc__,
"write(data) -> None\n\
\n\
Write the bytes-like 'data' to file. Note that due to buffering, close() is\n\
needed before the file on disk reflects the data written.\n\
");

static PyObject *
PakFile_write(Py_PakFile *self, PyObject *args)
{
    PyObject *ret = nullptr;
    Py_buffer pbuf;
    char *buf;
    Py_ssize_t len;

    if (!PyArg_ParseTuple(args, "y*:write", &pbuf))
	return nullptr;
    buf = (char*)pbuf.buf;
    len = pbuf.len;

    if(!self->pakFile->is_open()) {
	PyErr_SetString(PyExc_ValueError,
		"I/O operation on closed file");
	goto cleanup;
    } else if(!(self->mode & std::ios_base::out) || self->pakFile->eof() || !self->pakFile->good()) {
	PyErr_SetString(PyExc_IOError,
		"file is not ready for writing");
	goto cleanup;
    }

    try {
        if (self->pakFile->write(buf, len)) {
            Py_INCREF(Py_None);
            ret = Py_None;
        } else
            PyErr_SetString(PyExc_OSError, "could not write PAK member");
    } catch (...) {
        PyBuffer_Release(&pbuf);
        throw;
    }

cleanup:
    PyBuffer_Release(&pbuf);
    return ret;
}

static PyObject *
PakFile_seek(Py_PakFile *self, PyObject *args, bool in)
{
    long long offset;
    int where = 0;
    if (!PyArg_ParseTuple(args, "L|i:seek", &offset, &where))
        return nullptr;

    auto &stream = *self->pakFile;
    if (!stream.is_open()) {
        PyErr_SetString(PyExc_ValueError, "I/O operation on closed file");
        return nullptr;
    }
    if (!(self->mode & (in ? std::ios_base::in : std::ios_base::out))) {
        PyErr_SetString(PyExc_OSError, in ?
                        "file not opened for reading" : "file not opened for writing");
        return nullptr;
    }
    std::ios_base::seekdir direction;
    switch (where) {
        case 0: direction = std::ios_base::beg; break;
        case 1: direction = std::ios_base::cur; break;
        case 2: direction = std::ios_base::end; break;
        default:
            PyErr_SetString(PyExc_ValueError, "whence must be 0, 1, or 2");
            return nullptr;
    }

    if (in)
        stream.seekg(offset, direction);
    else
        stream.seekp(offset, direction);
    if (!stream) {
        // A failed seek must not leave the member unusable or prevent closing it.
        stream.clear();
        PyErr_SetString(PyExc_OSError, "could not seek within PAK member");
        return nullptr;
    }
    Py_RETURN_NONE;
}

PyDoc_STRVAR(PakFile_seekg__doc__,
"seekg(offset [, whence]) -> None\n\
\n\
Move to new read position. Argument offset is a byte count. Optional\n\
argument whence defaults to 0 (offset from start of file, offset\n\
should be >= 0); other values are 1 (move relative to current position,\n\
positive or negative), and 2 (move relative to end of file, usually\n\
negative).\n\
");

static PyObject *
PakFile_seekg(Py_PakFile *self, PyObject *args)
{
    return PakFile_seek(self, args, true);
}

PyDoc_STRVAR(PakFile_seekp__doc__,
"seekp(offset [, whence]) -> None\n\
\n\
Move to new write position. Argument offset is a byte count. Optional\n\
argument whence defaults to 0 (offset from start of file, offset\n\
should be >= 0); other values are 1 (move relative to current position,\n\
positive or negative), and 2 (move relative to end of file, usually\n\
negative).\n\
");

static PyObject *
PakFile_seekp(Py_PakFile *self, PyObject *args)
{
    return PakFile_seek(self, args, false);
}

static PyObject *
PakFile_tell(Py_PakFile *self, bool in)
{
    PyObject *ret = nullptr;

    if(!self->pakFile->is_open()) {
	PyErr_SetString(PyExc_ValueError,
		"I/O operation on closed file");
	goto cleanup;
    } else if(!(self->mode & (in ? std::ios_base::in : std::ios_base::out))) {
	PyErr_SetString(PyExc_IOError, in ?
		"file not opened for reading" :
		"file not opened for writing");
	goto cleanup;
    }

    ret = PyLong_FromLong(static_cast<uint32_t>(in ? self->pakFile->tellg() : self->pakFile->tellp()));

cleanup:
    return ret;
}

PyDoc_STRVAR(PakFile_tellg__doc__,
"tellg() -> int\n\
\n\
Return the current read position, an integer.\n\
");

static PyObject *
PakFile_tellg(Py_PakFile *self, __attribute__((unused)) PyObject *args)
{
    return PakFile_tell(self, true);
}

PyDoc_STRVAR(PakFile_tellp__doc__,
"tellp() -> int\n\
\n\
Return the current write position, an integer.\n\
");

static PyObject *
PakFile_tellp(Py_PakFile *self, __attribute__((unused)) PyObject *args)
{
    return PakFile_tell(self, false);
}

static PyMethodDef PakFile_methods[] = {
    {"listfiles", (PyCFunction)pakMethod<PakFile_listfiles, PyObject*>, METH_NOARGS, PakFile_listfiles__doc__},
    {"open", (PyCFunction)pakMethod<PakFile_open, PyObject*, PyObject*>, METH_VARARGS|METH_KEYWORDS, PakFile_open__doc__},
    {"close", (PyCFunction)pakMethod<PakFile_close, PyObject*>, METH_NOARGS, PakFile_close__doc__},
    {"delete", (PyCFunction)pakMethod<PakFile_delete, PyObject*>, METH_VARARGS, PakFile_delete__doc__},
    {"read", (PyCFunction)pakMethod<PakFile_read, PyObject*>, METH_VARARGS, PakFile_read__doc__},
    {"write", (PyCFunction)pakMethod<PakFile_write, PyObject*>, METH_VARARGS, PakFile_write__doc__},
    {"seekg", (PyCFunction)pakMethod<PakFile_seekg, PyObject*>, METH_VARARGS, PakFile_seekg__doc__},
    {"seekp", (PyCFunction)pakMethod<PakFile_seekp, PyObject*>, METH_VARARGS, PakFile_seekp__doc__},
    {"tellg", (PyCFunction)pakMethod<PakFile_tellg, PyObject*>, METH_NOARGS, PakFile_tellg__doc__},
    {"tellp", (PyCFunction)pakMethod<PakFile_tellp, PyObject*>, METH_NOARGS, PakFile_tellp__doc__},
    {0, 0, 0, 0}
};

static PyObject *
PakFile_get_closed(Py_PakFile *self, __attribute__((unused)) void *closure)
{
    return PyBool_FromLong(!self->pakFile || !self->pakFile->is_open());
}

static PyGetSetDef PakFile_getset[] = {
    {const_cast<char*>("closed"), (getter)PakFile_get_closed, nullptr,
	const_cast<char*>("True if the file is closed"), nullptr},
    {nullptr, nullptr, nullptr, nullptr, nullptr}	/* Sentinel */
};


PyTypeObject PakFile_Type = [] {
    PyTypeObject type = { PyVarObject_HEAD_INIT(nullptr, 0) };
    type.tp_name = "pyeastwood.PakFile";
    type.tp_basicsize = sizeof(Py_PakFile);
    type.tp_dealloc = (destructor)PakFile_dealloc;
    type.tp_flags = Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE;
    type.tp_doc = PakFile_init__doc__;
    type.tp_methods = PakFile_methods;
    type.tp_getset = PakFile_getset;
    type.tp_init = (initproc)PakFile_init;
    type.tp_alloc = PakFile_alloc;
    type.tp_new = PyType_GenericNew;
    return type;
}();
