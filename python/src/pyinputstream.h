#ifndef EASTWOOD_PYTHON_PYINPUTSTREAM_H
#define EASTWOOD_PYTHON_PYINPUTSTREAM_H

#include <memory>
#include <sstream>
#include <string>
#include <version>
#if defined(__cpp_lib_spanstream)
#include <spanstream>
#endif

#include "pyeastwood.h"

namespace pyEastwood {

#if defined(__cpp_lib_spanstream)
class BytesOwner {
protected:
    explicit BytesOwner(PyObject* bytes) noexcept : bytes_(bytes) { Py_INCREF(bytes_); }
    ~BytesOwner() { Py_DECREF(bytes_); }

    BytesOwner(const BytesOwner&) = delete;
    BytesOwner& operator=(const BytesOwner&) = delete;

private:
    PyObject* bytes_;
};

// Keep the data alive until after the borrowed stream base is destroyed.
// The owner is always exact bytes, which cannot refer back to the decoder.
class BytesInputStream final : private BytesOwner, public std::ispanstream {
public:
    explicit BytesInputStream(const Py_buffer& view)
        : BytesOwner(view.obj),
          std::ispanstream(std::span(static_cast<const char*>(view.buf),
                                     static_cast<std::size_t>(view.len)))
    {}
};
#endif

inline std::unique_ptr<std::istream> openInputStream(const Py_buffer& view)
{
#if defined(__cpp_lib_spanstream)
    if (PyBytes_CheckExact(view.obj))
        return std::make_unique<BytesInputStream>(view);
#endif
    // Other exporters may change their bytes after the call, even if the
    // supplied view is read-only. Preserve snapshot semantics.
    return std::make_unique<std::istringstream>(
        std::string(static_cast<const char*>(view.buf), static_cast<std::size_t>(view.len)),
        std::ios::binary);
}

} // namespace pyEastwood

#endif
