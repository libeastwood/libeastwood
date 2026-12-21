#include "eastwood/CApi.h"
#include "eastwood/GraphicsCompression.h"

#include <cstdlib>
#include <cstring>
#include <new>
#include <span>
#include <stdexcept>
#include <vector>

namespace {
std::span<const uint8_t> makeInput(const uint8_t* bytes, size_t count)
{
    static const uint8_t empty = 0;
    return {count ? bytes : &empty, count};
}

template<class F>
int run(eastwood_c_buffer* out, F&& encode) noexcept
{
    if (!out)
        return EASTWOOD_C_INVALID_ARGUMENT;
    out->data = nullptr;
    out->size = 0;
    try {
        const std::vector<uint8_t> encoded = encode();
        if (encoded.empty())
            return EASTWOOD_C_OK;
        auto* ptr = static_cast<uint8_t*>(std::malloc(encoded.size()));
        if (!ptr)
            return EASTWOOD_C_OUT_OF_MEMORY;
        std::memcpy(ptr, encoded.data(), encoded.size());
        out->data = ptr;
        out->size = encoded.size();
        return EASTWOOD_C_OK;
    } catch (const std::bad_alloc&) {
        return EASTWOOD_C_OUT_OF_MEMORY;
    } catch (const std::length_error&) {
        return EASTWOOD_C_OUT_OF_MEMORY;
    } catch (const std::invalid_argument&) {
        return EASTWOOD_C_INVALID_ARGUMENT;
    } catch (...) {
        return EASTWOOD_C_INTERNAL_ERROR;
    }
}
} // namespace

extern "C" {
uint32_t eastwood_c_api_version(void) { return 1; }

int eastwood_c_encode_format2(const uint8_t* data, size_t size, eastwood_c_buffer* out)
{
    if (!out)
        return EASTWOOD_C_INVALID_ARGUMENT;
    if (!data && size) {
        *out = {};
        return EASTWOOD_C_INVALID_ARGUMENT;
    }
    return run(out, [&] { return eastwood::encodeFormat2(makeInput(data,size)); });
}

int eastwood_c_encode_format40(const uint8_t* previous, const uint8_t* next,
                                size_t size, eastwood_c_buffer* out)
{
    if (!out)
        return EASTWOOD_C_INVALID_ARGUMENT;
    if (size && (!previous || !next)) {
        *out = {};
        return EASTWOOD_C_INVALID_ARGUMENT;
    }
    return run(out, [&] { return eastwood::encodeFormat40(
        makeInput(previous,size),makeInput(next,size)); });
}

int eastwood_c_encode_format80(const uint8_t* data, size_t size, eastwood_c_buffer* out)
{
    if (!out)
        return EASTWOOD_C_INVALID_ARGUMENT;
    if (!data && size) {
        *out = {};
        return EASTWOOD_C_INVALID_ARGUMENT;
    }
    return run(out, [&] { return eastwood::encodeFormat80(makeInput(data,size)); });
}

void eastwood_c_buffer_free(eastwood_c_buffer* out)
{
    if (out) {
        std::free(out->data);
        *out = {};
    }
}
}
