#ifndef EASTWOOD_LOG_H
#define EASTWOOD_LOG_H

#include <cerrno>
#include <cstdio>
#include <cstring>

// Kept for existing callers: read the current errno before formatting.
#define clean_errno() (errno == 0 ? "None" : std::strerror(errno))

// A single fprintf call per message avoids interleaving the prefix and
// payload. C++26 __VA_OPT__ replaces the GNU comma-swallow extension.
#define EASTWOOD_LOG_WITH_ERR(LEVEL, M, ...)                                   \
    do {                                                                       \
        const int eastwood_saved_errno = errno;                                \
        std::fprintf(stderr, "[" LEVEL "] (%s:%s:%d: errno: %s) " M "\n",    \
                     __FILE__, __func__, __LINE__,                             \
                     eastwood_saved_errno ? std::strerror(eastwood_saved_errno) \
                                         : "None"                               \
                     __VA_OPT__(,) __VA_ARGS__);                               \
    } while (false)

#define EASTWOOD_LOG_SIMPLE(LEVEL, M, ...)                                     \
    do {                                                                       \
        std::fprintf(stderr, "[" LEVEL "] (%s:%s:%d): " M "\n",              \
                     __FILE__, __func__, __LINE__                              \
                     __VA_OPT__(,) __VA_ARGS__);                               \
    } while (false)

#ifdef NDEBUG
#define LOG_DEBUG(...) ((void)0)
#else
#define LOG_DEBUG(M, ...) EASTWOOD_LOG_SIMPLE("DEBUG", M __VA_OPT__(,) __VA_ARGS__)
#endif

// Fatal means severity, not an unconditional abort. Older callers had a
// silent no-op; emitting the diagnostic is safer without changing control flow.
#define LOG_FATAL(M, ...) EASTWOOD_LOG_WITH_ERR("FATAL", M __VA_OPT__(,) __VA_ARGS__)
#define LOG_ERROR(M, ...) EASTWOOD_LOG_WITH_ERR("ERROR", M __VA_OPT__(,) __VA_ARGS__)
#define LOG_WARNING(M, ...) EASTWOOD_LOG_WITH_ERR("WARN", M __VA_OPT__(,) __VA_ARGS__)
#define LOG_INFO(M, ...) EASTWOOD_LOG_SIMPLE("INFO", M __VA_OPT__(,) __VA_ARGS__)

#endif
