#include <iostream>
#include <sstream>

#include "eastwood/Exception.h"
#include "eastwood/PakFile.h"

int main()
{
    {
        std::stringbuf bytes(std::ios::in);
        std::iostream inputOnly(&bytes);
        eastwood::PakFile archive(inputOnly);
        archive.open("TEST.BIN", std::ios::out | std::ios::trunc);
        archive.write("test", 4);
        try {
            archive.close();
            std::cerr << "closing a write to a read-only stream succeeded\n";
            return 1;
        } catch (const eastwood::Exception &) {
            if (archive.is_open()) {
                std::cerr << "failed close left the member open\n";
                return 1;
            }
        }
    }

    {
        std::stringbuf bytes(std::ios::in);
        std::iostream inputOnly(&bytes);
        inputOnly.exceptions(std::ios::failbit);
        eastwood::PakFile archive(inputOnly);
        archive.open("TEST.BIN", std::ios::out | std::ios::trunc);
        archive.write("test", 4);
    }
}
