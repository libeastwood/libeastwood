Python3_add_library(pyeastwood MODULE WITH_SOABI
    src/pyeastwood.cpp
    src/pyaudfile.cpp
    src/pycpsfile.cpp
    src/pyemcfile.cpp
    src/pyfntfile.cpp
    src/pyicnfile.cpp
    src/pyinifile.cpp
    src/pyisofile.cpp
    src/pymapfile.cpp
    src/pypakfile.cpp
    src/pypalette.cpp
    src/pypalfile.cpp
    src/pypcxfile.cpp
    src/pyshpfile.cpp
    src/pysound.cpp
    src/pystringfile.cpp
    src/pysurface.cpp
    src/pytmpfile.cpp
    src/pyvocfile.cpp
    src/pyvqpfile.cpp
    src/pywsafile.cpp
    src/pyxmifile.cpp
)
target_include_directories(pyeastwood PRIVATE "${LIBEASTWOOD_SOURCE_DIR}/include")
target_compile_definitions(pyeastwood PRIVATE VERSION="${PROJECT_VERSION}")
target_link_libraries(pyeastwood PRIVATE eastwood)

# Let packagers override the destination; the default follows the selected
# interpreter's prefix layout without pinning it to the build machine.
execute_process(
    COMMAND "${Python3_EXECUTABLE}" -c
        "import os, sysconfig; print(os.path.relpath(sysconfig.get_path('platlib', 'posix_prefix', vars={'base': '/eastwood', 'platbase': '/eastwood'}), '/eastwood'))"
    OUTPUT_VARIABLE python_install_default
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
)
set(LIBEASTWOOD_PYTHON_INSTALL_DIR "${python_install_default}" CACHE STRING
    "Python module directory relative to the installation prefix (or an absolute path)")
get_filename_component(python_install_full "${LIBEASTWOOD_PYTHON_INSTALL_DIR}"
    ABSOLUTE BASE_DIR "${CMAKE_INSTALL_PREFIX}")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    file(RELATIVE_PATH lib_from_module "${python_install_full}" "${CMAKE_INSTALL_FULL_LIBDIR}")
    set_property(TARGET pyeastwood PROPERTY INSTALL_RPATH "\$ORIGIN/${lib_from_module}")
endif()

install(TARGETS pyeastwood
    LIBRARY DESTINATION "${LIBEASTWOOD_PYTHON_INSTALL_DIR}"
    RUNTIME DESTINATION "${LIBEASTWOOD_PYTHON_INSTALL_DIR}")
install(FILES eastwood.py DESTINATION "${LIBEASTWOOD_PYTHON_INSTALL_DIR}")

file(RELATIVE_PATH module_from_bin "${CMAKE_INSTALL_FULL_BINDIR}" "${python_install_full}")
configure_file(eastwood.in "${CMAKE_CURRENT_BINARY_DIR}/eastwood" @ONLY)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/eastwood" DESTINATION "${CMAKE_INSTALL_BINDIR}")
if(WIN32)
    configure_file(eastwood.cmd.in "${CMAKE_CURRENT_BINARY_DIR}/eastwood.cmd" @ONLY NEWLINE_STYLE CRLF)
    install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/eastwood.cmd" DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()

if(BUILD_TESTING)
    add_test(NAME python-smoke COMMAND "${CMAKE_COMMAND}" -E env
        "PYTHONPATH=$<TARGET_FILE_DIR:pyeastwood>"
        "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_smoke.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/eastwood.py")
endif()
