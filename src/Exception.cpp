#include <string>
#include <sstream>
#include <iostream>
#include <cstdarg>
#include <cstdio>
#include <vector>
#include "eastwood/Exception.h"

namespace eastwood {



Exception::Exception(logLevel level, const char *location, const char *format, ...)
    : _level(level), _location(location ? location : "")
{
    if (!format)
        return;

    va_list args;
    va_start(args, format);
    va_list probe;
    va_copy(probe, args);
    const int length = std::vsnprintf(nullptr, 0, format, probe);
    va_end(probe);
    if (length >= 0) {
        std::vector<char> buffer(static_cast<std::size_t>(length) + 1);
        const int written = std::vsnprintf(buffer.data(), buffer.size(), format, args);
        if (written >= 0)
            _message.assign(buffer.data(), static_cast<std::size_t>(written));
    }
    va_end(args);
}

FileException::FileException(logLevel level, const char *location, const std::string& filename, const std::string&& message) : Exception(level, location, message), _filename(filename)
{
}

FileException::FileException(logLevel level, const char *location, std::string&& message) : Exception(level, location, message), _filename()
{
}

FileNotFoundException::FileNotFoundException(logLevel level, const std::string& filename) :
    FileException(level, "FileNotFoundException", filename, std::move("file not found!"))
{
}

}
