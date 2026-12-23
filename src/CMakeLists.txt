set_source_files_properties(vendor/blast/blast.c PROPERTIES COMPILE_DEFINITIONS blast=eastwood_blast)
INCLUDE_DIRECTORIES(${LIBEASTWOOD_SOURCE_DIR}/include)


SET( LIBEASTWOOD_SRCS
  AdlFile.cpp
  AudFile.cpp
  #  ArchiveManager.cpp
  #BlowFish.cpp
  EmcVm.cpp
  BmpFile.cpp
  CApi.cpp
  CpsFile.cpp
  Decode.cpp
  Dune2File.cpp
  EmcFileAssemble.cpp
  EmcFileBase.cpp
  EmcFileDisassemble.cpp
  Exception.cpp
  ExeFile.cpp
  FntFile.cpp
  GraphicsCompression.cpp
  IcnFile.cpp
  InstallShieldFile.cpp
  vendor/blast/blast.c
  IsoFile.cpp
  IffFile.cpp
  DuneMapSeed.cpp
  IniFile.cpp
  MapFile.cpp
  OplBank.cpp
  PakFile.cpp
  Palette.cpp
  PalFile.cpp
  PcxFile.cpp
  ShpFile.cpp
  Sound.cpp
  StringFile.cpp
  Surface.cpp
  TmpFile.cpp
  VocFile.cpp
  VqpFile.cpp
  WsaFile.cpp
  #WsKey.cpp
  XmiFile.cpp
  XmidiOpl.cpp
  adl/adlibemu.c
  adl/analopl.cpp
  adl/diskopl.cpp
  adl/emuopl.cpp
  adl/fmopl.c
  adl/OplSimdDispatch.cpp
  adl/realopl.cpp
  adl/temuopl.cpp
  scaler/scale2x-upstream/scale2x.c
  scaler/scale2x-upstream/scale3x.c
  scaler/scale2x-upstream/scalebit.c
  scaler/mmpx.cpp
  scaler/superxbr.cpp
  scaler/hq4x.cpp
  scaler/scalebit.cpp
)

#These files break if optimization is used on 64bit, at least with GCC
#set_source_files_properties(WsKey.cpp PROPERTIES COMPILE_FLAGS "-O0 -DNDEBUG")
#set_source_files_properties(BlowFish.cpp PROPERTIES COMPILE_FLAGS "-O0 -DNDEBUG")


ADD_LIBRARY( eastwood SHARED ${LIBEASTWOOD_SRCS} )
target_compile_definitions(eastwood PRIVATE EASTWOOD_OPL_ENABLE_SIMD=1)
TARGET_INCLUDE_DIRECTORIES(eastwood PUBLIC
  "$<BUILD_INTERFACE:${LIBEASTWOOD_SOURCE_DIR}/include>"
  "$<BUILD_INTERFACE:${LIBEASTWOOD_BINARY_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")

IF (BUILD_STATIC_LIBS)
  ADD_LIBRARY( eastwood-static STATIC ${LIBEASTWOOD_SRCS} )
  target_compile_definitions(eastwood-static PRIVATE EASTWOOD_OPL_ENABLE_SIMD=1)
  target_link_libraries(eastwood-static PRIVATE Threads::Threads)
  SET_TARGET_PROPERTIES(eastwood-static PROPERTIES OUTPUT_NAME eastwood CLEAN_DIRECT_OUTPUT 1)
ENDIF(BUILD_STATIC_LIBS)

TARGET_LINK_LIBRARIES( eastwood PRIVATE ${LIBSAMPLERATE_LINK_LIBRARIES} Threads::Threads )
IF(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  TARGET_LINK_OPTIONS(eastwood PRIVATE "LINKER:-z,defs")
ENDIF()
IF(WIN32)
  TARGET_LINK_LIBRARIES(eastwood PRIVATE ws2_32)
ENDIF(WIN32)
SET_TARGET_PROPERTIES(eastwood PROPERTIES
  SOVERSION "${LIBEASTWOOD_SOVERSION_INFO}" EXPORT_NAME LibEastwood)
INSTALL(TARGETS eastwood EXPORT LibEastwoodTargets
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")

INSTALL(FILES scaler/scale2x-upstream/COPYING
  DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/libeastwood" RENAME Scale2x-COPYING)

if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood PRIVATE PkgConfig::DRAKX_CPUINFO)
  if(TARGET eastwood-static)
    target_compile_definitions(eastwood-static PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
    target_link_libraries(eastwood-static PRIVATE PkgConfig::DRAKX_CPUINFO)
  endif()
endif()

if(EASTWOOD_HAS_STD_SIMD)
  target_compile_definitions(eastwood PRIVATE EASTWOOD_PCM_STD_SIMD=1)
  if(TARGET eastwood-static)
    target_compile_definitions(eastwood-static PRIVATE EASTWOOD_PCM_STD_SIMD=1)
  endif()
endif()
