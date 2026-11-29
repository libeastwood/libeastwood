cmake_minimum_required(VERSION 3.30)
project(EastwoodInstalledConsumer LANGUAGES CXX)

find_package(LibEastwood REQUIRED MODULE)

add_executable(eastwood-cmake-consumer ../installed_pcx_test.cpp)
set_target_properties(eastwood-cmake-consumer PROPERTIES
    CXX_STANDARD 26
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS ON
)
target_link_libraries(eastwood-cmake-consumer PRIVATE LibEastwood::LibEastwood)
