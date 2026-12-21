#ifndef EASTWOOD_C_API_H
#define EASTWOOD_C_API_H
#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) && defined(EASTWOOD_BUILDING_DLL)
#define EASTWOOD_C_PUBLIC __declspec(dllexport)
#elif defined(_WIN32) && !defined(EASTWOOD_STATIC)
#define EASTWOOD_C_PUBLIC __declspec(dllimport)
#else
#define EASTWOOD_C_PUBLIC
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct eastwood_c_buffer {
    uint8_t* data;
    size_t size;
} eastwood_c_buffer;

enum {
    EASTWOOD_C_OK = 0,
    EASTWOOD_C_INVALID_ARGUMENT = 1,
    EASTWOOD_C_OUT_OF_MEMORY = 2,
    EASTWOOD_C_INTERNAL_ERROR = 3
};

/* Pass a fresh/empty out buffer. On success the caller owns its data and
   must call eastwood_c_buffer_free. No exceptions cross this ABI. */
EASTWOOD_C_PUBLIC uint32_t eastwood_c_api_version(void);
EASTWOOD_C_PUBLIC int eastwood_c_encode_format2(const uint8_t*, size_t, eastwood_c_buffer*);
EASTWOOD_C_PUBLIC int eastwood_c_encode_format40(const uint8_t*, const uint8_t*, size_t, eastwood_c_buffer*);
EASTWOOD_C_PUBLIC int eastwood_c_encode_format80(const uint8_t*, size_t, eastwood_c_buffer*);
EASTWOOD_C_PUBLIC void eastwood_c_buffer_free(eastwood_c_buffer*);

#ifdef __cplusplus
}
#endif
#endif
