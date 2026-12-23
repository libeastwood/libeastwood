INCLUDE_DIRECTORIES(${LIBEASTWOOD_SOURCE_DIR}/include)


SET( LIBEASTWOOD_HEADERS
  eastwood/AdlFile.h
  eastwood/AudFile.h
  eastwood/BmpFile.h
  eastwood/Buffer.h
  eastwood/CApi.h
  eastwood/CpsFile.h
  eastwood/Decode.h
  eastwood/Dune2File.h
  eastwood/EmcScript.h
  eastwood/EmcVm.h
  eastwood/EmcFileAssemble.h
  eastwood/EmcFileBase.h
  eastwood/EmcFileDisassemble.h
  eastwood/Exception.h
  eastwood/ExeFile.h
  eastwood/FntFile.h
  eastwood/GraphicsCompression.h
  eastwood/IcnFile.h
  eastwood/InstallShieldFile.h
  eastwood/IsoFile.h
  eastwood/IffFile.h
  eastwood/DuneMapSeed.h
  eastwood/IniFile.h
  eastwood/IOStream.h
  eastwood/IStream.h
  eastwood/Log.h
  eastwood/MapFile.h
  eastwood/OStream.h
  eastwood/PakFile.h
  eastwood/Palette.h
  eastwood/PcxFile.h
  eastwood/PalFile.h
  eastwood/ShpFile.h
  eastwood/Sound.h
  eastwood/StdDef.h
  eastwood/StringFile.h
  eastwood/Surface.h
  eastwood/TmpFile.h
  eastwood/VocFile.h
  eastwood/VqpFile.h
  eastwood/WsaFile.h
  eastwood/XmiFile.h
  eastwood/XmidiOpl.h
)

SET( LIBEASTWOOD_ADLIB_HEADERS
  eastwood/adl/adlibemu.h
  eastwood/adl/analopl.h
  eastwood/adl/diskopl.h
  eastwood/adl/emuopl.h
  eastwood/adl/fmopl.h
  eastwood/adl/kemuopl.h
  eastwood/adl/opl.h
  eastwood/adl/realopl.h
  eastwood/adl/silentopl.h  
  eastwood/adl/temuopl.h
)

SET( LIBEASTWOOD_SCALER_HEADERS
  eastwood/scaler/scalebit.h
)

INSTALL( FILES ${LIBEASTWOOD_HEADERS} DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/eastwood" )
INSTALL( FILES ${LIBEASTWOOD_ADLIB_HEADERS} DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/eastwood/adl" )
INSTALL( FILES ${LIBEASTWOOD_SCALER_HEADERS} DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/eastwood/scaler" )

