cmake_minimum_required(VERSION 3.30)
PROJECT(LIBEASTWOOD VERSION 1.0.0 LANGUAGES C CXX)
SET( PACKAGE "libeastwood" )
SET( CMAKE_MODULE_PATH ${LIBEASTWOOD_SOURCE_DIR}/cmake/modules )


SET(CMAKE_CXX_STANDARD 26)
SET(CMAKE_CXX_STANDARD_REQUIRED ON)
SET(CMAKE_CXX_EXTENSIONS ON)

IF(NOT MSVC)
  SET( WARN_FLAGS "-Wall -Wno-variadic-macros" )
  IF ("${CMAKE_CXX_COMPILER_ID}" STREQUAL "Clang")
    SET( WARN_FLAGS "${WARN_FLAGS} -Wno-gnu-zero-variadic-macro-arguments" )
  ENDIF()
  SET( WARN_FLAGS_DEBUG "-Wextra -Weffc++ -pedantic -Wold-style-cast -Woverloaded-virtual -Wctor-dtor-privacy -Wreorder -Wabi -Wstrict-null-sentinel -Wc++0x-compat -Wformat=2 -Winit-self -Wswitch-default -Wsign-conversion -Wlogical-op -Wmissing-declarations -Wmissing-noreturn -Wmissing-format-attribute -Wredundant-decls -Winline" )
  # Don't enable these for now, but leave them around to investigate closer later
  SET( WARN_FLAGS_DEBUG_EXCESSIVE "-Wpadded -Wunreachable-code -Wconversion" )
  SET( CMAKE_CXX_FLAGS "${WARN_FLAGS} ${CMAKE_CXX_FLAGS}" )
  SET( CMAKE_CXX_FLAGS_DEBUG "${WARN_FLAGS_DEBUG} -g -O0 ${CMAKE_CXX_FLAGS_DEBUG}" )
ENDIF(NOT MSVC)

# Keep the existing loader name independent of the release version.
SET(LIBEASTWOOD_SOVERSION_INFO "1.0.0")

SET(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")

SET(CPACK_SOURCE_IGNORE_FILES
  "/[.](git|bzr)(/|$)" "/build[^/]*(/|$)" "/_CPack_Packages(/|$)"
  "/__pycache__(/|$)" "[.]py[co]$" "[.]swp$" "~$")

SET( CPACK_PACKAGE_NAME "${PACKAGE}" )
SET( CPACK_SOURCE_GENERATOR "TGZ;TXZ")
SET( CPACK_SOURCE_PACKAGE_FILE_NAME "${PACKAGE}-${PROJECT_VERSION}" )

INCLUDE(CPack)

INCLUDE(GNUInstallDirs)

FIND_PACKAGE(LibSamplerate REQUIRED)
IF ( NOT LIBSAMPLERATE_FOUND)
  MESSAGE( FATAL_ERROR " libsamplerate-devel not found" )
ELSE ( NOT LIBSAMPLERATE_FOUND)
  INCLUDE_DIRECTORIES(${LIBSAMPLERATE_INCLUDE_DIRS})
ENDIF( NOT LIBSAMPLERATE_FOUND)

MESSAGE(STATUS "soname: ${LIBEASTWOOD_SOVERSION_INFO}")
MESSAGE(STATUS "version: ${PROJECT_VERSION}")

OPTION(LIBEASTWOOD_BUILD_PYTHON
  "Build python module."
  OFF)
IF(LIBEASTWOOD_BUILD_PYTHON)
    FIND_PACKAGE(Python3 3.9 REQUIRED COMPONENTS Interpreter Development.Module)
ENDIF(LIBEASTWOOD_BUILD_PYTHON)

# Optional DrakXtools/cpuinfo integration. Probe the exact API to avoid
# accidentally selecting an unrelated library with the same name.
option(LIBEASTWOOD_USE_CPUINFO "Use DrakXtools libcpuinfo for SIMD dispatch" OFF)
set(LIBEASTWOOD_CPUINFO_PC "")
if(LIBEASTWOOD_USE_CPUINFO)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(DRAKX_CPUINFO REQUIRED IMPORTED_TARGET libcpuinfo)
  include(CheckCXXSourceCompiles)
  include(CMakePushCheckState)
  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_LIBRARIES PkgConfig::DRAKX_CPUINFO)
  check_cxx_source_compiles("
    #include <cpuinfo.h>
    int main() {
      auto* cpu = cpuinfo_new();
      int ok = cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_AVX2);
      cpuinfo_destroy(cpu);
      return ok;
    }" LIBEASTWOOD_CPUINFO_API_OK)
  # Older SDKs have the base API but not the appended VBMI feature ID.
  # Reprobe on configure so upgrading the installed SDK takes effect.
  unset(LIBEASTWOOD_CPUINFO_VBMI_OK CACHE)
  check_cxx_source_compiles("
    #include <cpuinfo.h>
    int main() {
      auto* cpu = cpuinfo_new();
      int ok = cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_AVX512VBMI);
      cpuinfo_destroy(cpu);
      return ok;
    }" LIBEASTWOOD_CPUINFO_VBMI_OK)
  cmake_pop_check_state()
  if(NOT LIBEASTWOOD_CPUINFO_API_OK)
    message(FATAL_ERROR "DrakXtools libcpuinfo with cpuinfo_can_use_feature is required")
  endif()
  set(LIBEASTWOOD_CPUINFO_DEFINITIONS LIBEASTWOOD_HAVE_CPUINFO=1)
  if(LIBEASTWOOD_CPUINFO_VBMI_OK)
    list(APPEND LIBEASTWOOD_CPUINFO_DEFINITIONS LIBEASTWOOD_HAVE_CPUINFO_VBMI=1)
  else()
    message(STATUS "CPUinfo SDK lacks AVX-512 VBMI; optional VBMI kernels disabled")
  endif()
  set(LIBEASTWOOD_CPUINFO_PC " libcpuinfo")
endif()

# Do not infer C++26 std::simd from vendor/version macros. Some GCC 16
# libstdc++ snapshots expose the actual API without __cpp_lib_simd.
# Compile the exact operations that libeastwood uses instead.
include(CheckCXXSourceCompiles)
check_cxx_source_compiles([=[
  #include <simd>
  #include <span>
  #include <cstdint>
  int main() {
    using V = std::simd::vec<uint16_t>;
    uint16_t src[256]{}, dst[256]{};
    auto v = std::simd::unchecked_load<V>(std::span(src, 256));
    std::simd::unchecked_store((v << 8) | (v >> 8), std::span(dst, 256));
    return dst[0];
  }
]=] EASTWOOD_HAS_STD_SIMD)
if(EASTWOOD_HAS_STD_SIMD)
  message(STATUS "C++26 std::simd verified by compilation")
endif()

SET(LIBEASTWOOD_PC_PREFIX "${CMAKE_INSTALL_PREFIX}")
SET(LIBEASTWOOD_PC_LIBDIR "${CMAKE_INSTALL_FULL_LIBDIR}")
SET(LIBEASTWOOD_PC_INCLUDEDIR "${CMAKE_INSTALL_FULL_INCLUDEDIR}")
IF(NOT IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
  FILE(RELATIVE_PATH libeastwood_pc_to_prefix
    "${CMAKE_INSTALL_FULL_LIBDIR}/pkgconfig" "${CMAKE_INSTALL_PREFIX}")
  SET(LIBEASTWOOD_PC_PREFIX "\${pcfiledir}/${libeastwood_pc_to_prefix}")
  SET(LIBEASTWOOD_PC_LIBDIR "\${prefix}/${CMAKE_INSTALL_LIBDIR}")
  IF(NOT IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}")
    SET(LIBEASTWOOD_PC_INCLUDEDIR "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
  ENDIF()
ENDIF()

CONFIGURE_FILE(${LIBEASTWOOD_SOURCE_DIR}/libeastwood.pc.in ${LIBEASTWOOD_BINARY_DIR}/libeastwood.pc @ONLY)
INSTALL( FILES ${LIBEASTWOOD_BINARY_DIR}/libeastwood.pc DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig )

configure_file(include/eastwood/Version.h.in
    "${LIBEASTWOOD_BINARY_DIR}/include/eastwood/Version.h" @ONLY)
install(FILES "${LIBEASTWOOD_BINARY_DIR}/include/eastwood/Version.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/eastwood")

INSTALL( FILES ${LIBEASTWOOD_SOURCE_DIR}/cmake/modules/FindLibEastwood.cmake DESTINATION ${CMAKE_INSTALL_DATADIR}/cmake/Modules )

find_package(Threads REQUIRED)
ADD_SUBDIRECTORY( src )
ADD_SUBDIRECTORY( include )

include(CMakePackageConfigHelpers)
set(eastwood_config_dir "${CMAKE_INSTALL_LIBDIR}/cmake/LibEastwood")
configure_package_config_file(cmake/LibEastwoodConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/LibEastwoodConfig.cmake"
    INSTALL_DESTINATION "${eastwood_config_dir}")
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/LibEastwoodConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMajorVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/LibEastwoodConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/LibEastwoodConfigVersion.cmake"
    DESTINATION "${eastwood_config_dir}")
install(EXPORT LibEastwoodTargets NAMESPACE LibEastwood::
    DESTINATION "${eastwood_config_dir}")

INCLUDE(CTest)
IF(BUILD_TESTING)
  ADD_SUBDIRECTORY(test)
ENDIF()
IF(LIBEASTWOOD_BUILD_PYTHON)
ADD_SUBDIRECTORY( python )
ENDIF(LIBEASTWOOD_BUILD_PYTHON)


# Separate GPL-2.0-or-later Dune map generator add-on; not linked into LGPL core.
option(LIBEASTWOOD_BUILD_GPL_DUNEMAP "Build separately GPL-licensed Dune II map add-on" OFF)
if(LIBEASTWOOD_BUILD_GPL_DUNEMAP)
  add_subdirectory(extras/dune-map)
endif()

# Small standalone API examples for library consumers. Default OFF.
option(LIBEASTWOOD_BUILD_EXAMPLES "Build C++ consumer examples" OFF)
if(LIBEASTWOOD_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()
