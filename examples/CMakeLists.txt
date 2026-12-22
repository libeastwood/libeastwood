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

option(LIBEASTWOOD_BUILD_SDL3_PLAYER "Build the streaming XMIDI player example" OFF)
if(LIBEASTWOOD_BUILD_SDL3_PLAYER)
  find_package(SDL3 3.2 CONFIG REQUIRED)
  add_executable(eastwood-example-play xmi-opl-play.cpp)
  target_link_libraries(eastwood-example-play PRIVATE eastwood SDL3::SDL3)
endif()

if(BUILD_TESTING)
  add_test(NAME example-c-encoder COMMAND eastwood-example-capi)
  if(TARGET eastwood-example-dune-map)
    add_test(NAME example-dune-map COMMAND eastwood-example-dune-map 332)
    add_test(NAME example-dune-map-invalid COMMAND eastwood-example-dune-map 332extra)
    set_tests_properties(example-dune-map-invalid PROPERTIES WILL_FAIL TRUE)
  endif()
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    if(TARGET eastwood-example-play)
      set(player_arg $<TARGET_FILE:eastwood-example-play>)
    endif()
    add_test(NAME example-readers COMMAND Python3::Interpreter
      "${CMAKE_CURRENT_SOURCE_DIR}/test_readers.py"
      $<TARGET_FILE:eastwood-example-bmp> $<TARGET_FILE:eastwood-example-xmi>
      $<TARGET_FILE:eastwood-example-emc> ${player_arg})
    if(TARGET eastwood-example-play)
      set_tests_properties(example-readers PROPERTIES ENVIRONMENT "SDL_AUDIO_DRIVER=dummy")
    endif()
  endif()
endif()
