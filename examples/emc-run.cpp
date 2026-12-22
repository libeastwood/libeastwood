// Run a bounded entry, optionally answering Delay with a simulated clock.
#include <eastwood/EmcVm.h>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace {
void printResult(const eastwood::EmcVmState& result)
{
    std::cout << "Return " << result.returnValue
              << " after " << result.executed << " instructions\n";
}
}

int main(int argc, char** argv)
{
    const bool simulate = argc == 3 && std::string_view(argv[2]) == "--simulate-delay";
    if (argc != 2 && !simulate) {
        std::cerr << "Usage: eastwood-example-emc input.emc [--simulate-delay]\n";
        return 2;
    }
    try {
        std::ifstream input(argv[1], std::ios::binary);
        if (!input) throw std::runtime_error("Could not open EMC script");
        const std::vector<uint8_t> bytes{
            std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        eastwood::EmcVm vm(bytes);
        if (!simulate) {
            printResult(vm.run());
            return 0;
        }

        eastwood::EmcVmSession session(std::move(vm));
        const unsigned delaySlot = session.type() == eastwood::script_UNIT ? 16 : 0;
        uint64_t elapsed = 0;
        while (const auto function = session.function()) {
            if (*function != delaySlot)
                throw std::runtime_error("Only Delay is supported by this example");
            const auto ticks = static_cast<uint16_t>(session.argument(1) / 5);
            elapsed += ticks;
            session.resume(ticks);
        }
        std::cout << "Simulated " << elapsed << " ticks\n";
        printResult(session.state());
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
