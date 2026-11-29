INCLUDE_DIRECTORIES(${LIBEASTWOOD_SOURCE_DIR}/include)


SET( LIBEASTWOOD_SRCS
  AdlFile.cpp
  #  ArchiveManager.cpp
  #BlowFish.cpp
  CpsFile.cpp
  Decode.cpp
  Dune2File.cpp
  EmcFileAssemble.cpp
  EmcFileBase.cpp
  EmcFileDisassemble.cpp
  Exception.cpp
  ExeFile.cpp
  FntFile.cpp
  IcnFile.cpp
  IffFile.cpp
  IniFile.cpp
  MapFile.cpp
  PakFile.cpp
  Palette.cpp
  PalFile.cpp
  PcxFile.cpp
  ShpFile.cpp
  Sound.cpp
  StringFile.cpp
  Surface.cpp
  VocFile.cpp
  WsaFile.cpp
  #WsKey.cpp
  XmiFile.cpp
  adl/adlibemu.c
  adl/analopl.cpp
  adl/diskopl.cpp
  adl/emuopl.cpp
  adl/fmopl.c
  adl/realopl.cpp
  adl/temuopl.cpp
  scaler/scale2xARM.s
  scaler/scale2x.cpp
  scaler/scale3x.cpp
  scaler/scalebit.cpp
)

#These files break if optimization is used on 64bit, at least with GCC
#set_source_files_properties(WsKey.cpp PROPERTIES COMPILE_FLAGS "-O0 -DNDEBUG")
#set_source_files_properties(BlowFish.cpp PROPERTIES COMPILE_FLAGS "-O0 -DNDEBUG")


ADD_LIBRARY( eastwood SHARED ${LIBEASTWOOD_SRCS} )
TARGET_INCLUDE_DIRECTORIES(eastwood PUBLIC "$<BUILD_INTERFACE:${LIBEASTWOOD_SOURCE_DIR}/include>")

IF (BUILD_STATIC_LIBS)
  ADD_LIBRARY( eastwood-static STATIC ${LIBEASTWOOD_SRCS} )
  SET_TARGET_PROPERTIES(eastwood-static PROPERTIES OUTPUT_NAME eastwood CLEAN_DIRECT_OUTPUT 1)
ENDIF(BUILD_STATIC_LIBS)

TARGET_LINK_LIBRARIES( eastwood ${LIBSAMPLERATE_LINK_LIBRARIES} )
IF(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  TARGET_LINK_OPTIONS(eastwood PRIVATE "LINKER:-z,defs")
ENDIF()
IF(WIN32)
  IF(MSVC)
    TARGET_LINK_LIBRARIES( eastwood "ws2_32.lib" )
  ELSE(MSVC)
    TARGET_LINK_LIBRARIES( eastwood "-lws2_32" )
  ENDIF(MSVC)
ENDIF(WIN32)
SET_TARGET_PROPERTIES( eastwood PROPERTIES SOVERSION "${LIBEASTWOOD_SOVERSION_INFO}" )
IF(NOT WIN32)
  IF( DEFINED CMAKE_INSTALL_LIBDIR )
    INSTALL(TARGETS eastwood ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} )
  ENDIF( DEFINED CMAKE_INSTALL_LIBDIR )
ENDIF(NOT WIN32)

