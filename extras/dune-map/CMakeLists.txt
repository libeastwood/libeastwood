add_library(eastwood-dunemap STATIC DuneMapSeed.cpp)
target_include_directories(eastwood-dunemap PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
install(TARGETS eastwood-dunemap ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES include/eastwood/DuneMapSeed.h DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/eastwood")
install(FILES COPYING DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/libeastwood" RENAME DuneMap-GPL2)
if(BUILD_TESTING)
  find_package(Threads REQUIRED)
  add_executable(eastwood-dunemap-test dune_map_test.cpp)
  target_link_libraries(eastwood-dunemap-test PRIVATE eastwood-dunemap Threads::Threads)
  add_test(NAME dune-map-seed-parity COMMAND eastwood-dunemap-test)
endif()
