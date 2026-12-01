#include <eastwood/VqpFile.h>

#include <sstream>
#include <string>

int main()
{
    // Minimal native API check. Table layouts and palette generation are
    // exercised through the installed Python binding.
    std::string raw(256 * 256, '\0');
    raw[3 * 256 + 5] = 42;
    std::istringstream input(raw, std::ios::binary);
    const eastwood::VqpFile vqp(input);
    return vqp.size() == 1 && vqp.getAverage(3, 5) == 42 ? 0 : 1;
}
