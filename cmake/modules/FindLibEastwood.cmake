# Find the installed libeastwood headers and library.
#
# Result variables: LibEastwood_FOUND, LibEastwood_VERSION, LIBEASTWOOD_FOUND,
# LIBEASTWOOD_INCLUDE_DIRS, LIBEASTWOOD_LIBRARIES and LIBEASTWOOD_LIBRARY_DIRS.
# Imported target: LibEastwood::LibEastwood.

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(PC_LIBEASTWOOD QUIET libeastwood)
endif()

find_path(LIBEASTWOOD_INCLUDE_DIRS
    NAMES eastwood/PakFile.h
    HINTS ${PC_LIBEASTWOOD_INCLUDEDIR} ${PC_LIBEASTWOOD_INCLUDE_DIRS})
find_library(LIBEASTWOOD_LIBRARIES
    NAMES eastwood
    HINTS ${PC_LIBEASTWOOD_LIBDIR} ${PC_LIBEASTWOOD_LIBRARY_DIRS})

# Read the version of the selected headers, not of a separate pkg-config
# installation that may have supplied only hints to the search.
set(LibEastwood_VERSION "")
set(_LibEastwood_version_header "${LIBEASTWOOD_INCLUDE_DIRS}/eastwood/Version.h")
if(LIBEASTWOOD_INCLUDE_DIRS AND EXISTS "${_LibEastwood_version_header}")
    file(STRINGS "${_LibEastwood_version_header}" _LibEastwood_version_line
        LIMIT_COUNT 1 REGEX [=[^#define EASTWOOD_VERSION "[0-9]+[.][0-9]+[.][0-9]+"$]=])
    if(_LibEastwood_version_line)
        string(REGEX REPLACE [=[^#define EASTWOOD_VERSION "([^"]+)"$]=] [[\1]]
            LibEastwood_VERSION "${_LibEastwood_version_line}")
    endif()
endif()
unset(_LibEastwood_version_line)
unset(_LibEastwood_version_header)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(LibEastwood
    REQUIRED_VARS LIBEASTWOOD_INCLUDE_DIRS LIBEASTWOOD_LIBRARIES
    VERSION_VAR LibEastwood_VERSION HANDLE_VERSION_RANGE)

set(LIBEASTWOOD_FOUND ${LibEastwood_FOUND})
if(LibEastwood_FOUND)
    get_filename_component(LIBEASTWOOD_LIBRARY_DIRS "${LIBEASTWOOD_LIBRARIES}" DIRECTORY)
else()
    unset(LIBEASTWOOD_LIBRARY_DIRS)
endif()
if(LibEastwood_FOUND AND NOT TARGET LibEastwood::LibEastwood)
    add_library(LibEastwood::LibEastwood UNKNOWN IMPORTED)
    set_target_properties(LibEastwood::LibEastwood PROPERTIES
        IMPORTED_LOCATION "${LIBEASTWOOD_LIBRARIES}"
        INTERFACE_INCLUDE_DIRECTORIES "${LIBEASTWOOD_INCLUDE_DIRS}")
endif()

mark_as_advanced(LIBEASTWOOD_INCLUDE_DIRS LIBEASTWOOD_LIBRARIES)
