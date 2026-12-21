// This header must work standalone, without StdDef.h or accidental include order.
#include <eastwood/Log.h>
#include <stdexcept>

int main()
{
    errno = 0;
    LOG_INFO("logging smoke");
    LOG_WARNING("warning %d", 7);
    LOG_ERROR("error %s", "checked");
    LOG_FATAL("fatal detail %d", 3); // Reports, but does not abort.
    int sideEffect = 0;
    LOG_DEBUG("debug %d", ++sideEffect);
#ifdef NDEBUG
    if (sideEffect != 0)
        throw std::runtime_error("disabled debug evaluated arguments");
#else
    if (sideEffect != 1)
        throw std::runtime_error("enabled debug lost its arguments");
#endif
}
