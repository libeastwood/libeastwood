#include <eastwood/Exception.h>
#include <stdexcept>

static void require(bool okay) { if (!okay) throw std::runtime_error("Exception safety test failed"); }
#include <string>

int main()
{
    // An earlier fixed BUFSIZ buffer was overrun by long messages.
    const std::string huge(32768, 'x');
    const eastwood::Exception formatted(eastwood::LOG_ERROR, "format", "%s:%d", huge.c_str(), 42);
    require(formatted.getLocation() == "format");
    require(formatted.getMessage() == huge + ":42");
    require(formatted.getMessage().size() == huge.size() + 3);

    const eastwood::Exception nullLocation(eastwood::LOG_INFO, nullptr, std::string("safe"));
    require(nullLocation.getLocation().empty());
    require(nullLocation.getMessage() == "safe");

    const eastwood::Exception nullFormat(eastwood::LOG_ERROR, nullptr,
                                        static_cast<const char*>(nullptr));
    require(nullFormat.getLocation().empty());
    require(nullFormat.getMessage().empty());

    const eastwood::FileNotFoundException missing(eastwood::LOG_ERROR, "missing.pak");
    require(missing.getFilename() == "missing.pak");
    require(!missing.getLocation().empty());
    require(!missing.getMessage().empty());
}
