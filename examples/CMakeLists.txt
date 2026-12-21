add_executable(eastwood-example-capi c-api.c)
target_link_libraries(eastwood-example-capi PRIVATE eastwood)

add_executable(eastwood-example-bmp bmp-info.cpp)
target_link_libraries(eastwood-example-bmp PRIVATE eastwood)

add_executable(eastwood-example-xmi xmi-opl-wav.cpp)
target_link_libraries(eastwood-example-xmi PRIVATE eastwood)

add_executable(eastwood-example-emc emc-run.cpp)
target_link_libraries(eastwood-example-emc PRIVATE eastwood)

if(LIBEASTWOOD_BUILD_GPL_DUNEMAP)
  add_executable(eastwood-example-dune-map dune-map.cpp)
  target_link_libraries(eastwood-example-dune-map PRIVATE eastwood-dunemap)
endif()
