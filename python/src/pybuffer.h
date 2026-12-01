#ifndef EASTWOOD_PYTHON_PYBUFFER_H
#define EASTWOOD_PYTHON_PYBUFFER_H

#include <string_view>

#include "pyeastwood.h"

namespace pyEastwood {

// Own one acquisition made by a y* argument converter. If CPython
// unwinds argument parsing, PyBuffer_Release has already cleared obj.
struct Buffer {
    Py_buffer view{};

    Buffer() = default;
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;
    ~Buffer() { if (view.obj) PyBuffer_Release(&view); }

    [[nodiscard]] std::string_view text() const noexcept
    {
        return {static_cast<const char*>(view.buf), static_cast<std::size_t>(view.len)};
    }
};

} // namespace pyEastwood

#endif
