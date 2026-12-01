# An existing ELF consumer looks for this exact name at runtime.
execute_process(COMMAND "${READELF}" --dynamic "${LIBRARY}"
    RESULT_VARIABLE status OUTPUT_VARIABLE section ERROR_VARIABLE errors)
if(NOT status STREQUAL "0")
    message(FATAL_ERROR "Cannot read the dynamic section of ${LIBRARY}: ${errors}")
endif()
string(REGEX MATCH "\\(SONAME\\)[^\n]*\\[libeastwood\\.so\\.1\\.0\\.0\\]" soname "${section}")
if(NOT soname)
    message(FATAL_ERROR "Expected libeastwood.so.1.0.0 as the ELF SONAME of ${LIBRARY}")
endif()
