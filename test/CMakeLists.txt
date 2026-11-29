#include_directories(${LIBEASTWOOD_SOURCE_DIR}/include)

#add_executable(testy test.cpp)
#target_link_libraries(testy eastwood)

if(LIBEASTWOOD_BUILD_SDL)
  add_executable(eastwood-sdl-test sdl_surface_test.cpp)
  target_link_libraries(eastwood-sdl-test PRIVATE SDL_eastwood)
  add_test(NAME sdl-surface COMMAND eastwood-sdl-test)
endif()

add_executable(eastwood-bmp-test bmp_test.cpp)
target_link_libraries(eastwood-bmp-test PRIVATE eastwood)
add_test(NAME bmp-indexed COMMAND eastwood-bmp-test)

add_executable(eastwood-wav-test wav_test.cpp)
target_link_libraries(eastwood-wav-test PRIVATE eastwood)
add_test(NAME wav-pcm COMMAND eastwood-wav-test)
