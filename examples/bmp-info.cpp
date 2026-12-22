// Read a Windows BMP into a safe top-down Surface.
#include <eastwood/BmpFile.h>
#include <eastwood/Exception.h>
#include <fstream>
#include <iostream>
#include <stdexcept>

int main(int argc,char** argv)
{
    if(argc!=2) {
        std::cerr<<"Usage: eastwood-example-bmp image.bmp\n";
        return 2;
    }
    try {
        std::ifstream input(argv[1],std::ios::binary);
        if(!input) throw std::runtime_error("Cannot open input BMP");
        const auto image=eastwood::BmpFile(input).getSurface();
        std::cout<<image.width()<<" x "<<image.height()<<" / "
                 <<int(image.bpp())<<"bpp / "<<image.pixels().size()
                 <<" pixel bytes\n";
    } catch(const eastwood::Exception& e) {
        std::cerr<<e.getMessage()<<'\n';
        return 1;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
