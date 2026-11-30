cmake_minimum_required(VERSION 3.30)
project(EastwoodInstalledConsumer LANGUAGES CXX)

find_package(LibEastwood 999.0.0 EXACT QUIET MODULE)
if(LibEastwood_FOUND OR TARGET LibEastwood::LibEastwood)
    message(FATAL_ERROR "FindLibEastwood accepted an incompatible version")
endif()

find_package(LibEastwood 1.0 REQUIRED MODULE)
if(NOT LibEastwood_VERSION MATCHES "^[0-9]+[.][0-9]+[.][0-9]+$")
    message(FATAL_ERROR "Missing installed libeastwood version")
endif()

add_executable(eastwood-cmake-consumer ../installed_pcx_test.cpp)
set_target_properties(eastwood-cmake-consumer PROPERTIES
    CXX_STANDARD 26
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS ON
)
target_link_libraries(eastwood-cmake-consumer PRIVATE LibEastwood::LibEastwood)
