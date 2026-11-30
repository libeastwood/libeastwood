cmake_minimum_required(VERSION 3.30)
project(EastwoodInstalledConsumer LANGUAGES CXX)

option(EASTWOOD_TEST_CONFIG "Find via the installed package configuration" OFF)
if(EASTWOOD_TEST_CONFIG)
    set(search_mode CONFIG)
else()
    set(search_mode MODULE)
endif()
find_package(LibEastwood 999.0.0 EXACT QUIET ${search_mode})
if(LibEastwood_FOUND OR TARGET LibEastwood::LibEastwood)
    message(FATAL_ERROR "FindLibEastwood accepted an incompatible version")
endif()

find_package(LibEastwood 1.0 REQUIRED ${search_mode})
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
