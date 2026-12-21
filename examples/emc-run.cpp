// Interpret the bounded scalar/control subset of a script.
#include <eastwood/EmcVm.h>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

int main(int argc,char** argv)
{
    if(argc!=2) {
        std::cerr<<"Usage: eastwood-example-emc input.emc\n";
        return 2;
    }
    try {
        std::ifstream input(argv[1],std::ios::binary);
        if(!input) throw std::runtime_error("Could not open EMC script");
        const std::vector<uint8_t> bytes{
            std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()};
        const eastwood::EmcVm vm(bytes);
        const auto result=vm.run(); // No untrusted game callbacks installed.
        std::cout<<"Return "<<result.returnValue
                 <<" after "<<result.executed<<" instructions\n";
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
