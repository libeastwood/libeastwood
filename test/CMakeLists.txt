#include_directories(${LIBEASTWOOD_SOURCE_DIR}/include)

#add_executable(testy test.cpp)
#target_link_libraries(testy eastwood)

if(LIBEASTWOOD_BUILD_SDL)
  add_executable(eastwood-sdl-test sdl_surface_test.cpp)
  target_link_libraries(eastwood-sdl-test PRIVATE SDL_eastwood)
  add_test(NAME sdl-surface COMMAND eastwood-sdl-test)
endif()
