#include_directories(${LIBEASTWOOD_SOURCE_DIR}/include)

option(LIBEASTWOOD_BUILD_BENCHMARKS "Build standalone audio and graphics benchmarks" OFF)

#add_executable(testy test.cpp)
#target_link_libraries(testy eastwood)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_READELF)
    add_test(NAME linux-shared-library-soname
        COMMAND "${CMAKE_COMMAND}" "-DREADELF=${CMAKE_READELF}"
            "-DLIBRARY=$<TARGET_FILE:eastwood>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/check-soname.cmake")
endif()

add_executable(eastwood-bmp-test bmp_test.cpp)
target_link_libraries(eastwood-bmp-test PRIVATE eastwood)
add_test(NAME bmp-indexed COMMAND eastwood-bmp-test)

add_executable(eastwood-wav-test wav_test.cpp)
target_link_libraries(eastwood-wav-test PRIVATE eastwood)
add_test(NAME wav-pcm COMMAND eastwood-wav-test)

add_executable(eastwood-resample-test resample_test.cpp)
target_link_libraries(eastwood-resample-test PRIVATE eastwood)
add_test(NAME resample-pcm COMMAND eastwood-resample-test)

add_executable(eastwood-pak-close-test pak_close_test.cpp)
target_link_libraries(eastwood-pak-close-test PRIVATE eastwood)
add_test(NAME pak-close-failure COMMAND eastwood-pak-close-test)

add_executable(eastwood-opl-smoke-test opl_smoke_test.cpp)
target_link_libraries(eastwood-opl-smoke-test PRIVATE eastwood)
add_test(NAME opl-playback COMMAND eastwood-opl-smoke-test)
add_executable(eastwood-adl-playback-test adl_playback_test.cpp)
target_link_libraries(eastwood-adl-playback-test PRIVATE eastwood)
add_test(NAME adl-stereo-playback COMMAND eastwood-adl-playback-test)

add_executable(eastwood-ini-test ini_test.cpp)
target_link_libraries(eastwood-ini-test PRIVATE eastwood)
add_test(NAME ini-stream-roundtrip COMMAND eastwood-ini-test)

add_executable(eastwood-xmi-test xmi_test.cpp)
target_link_libraries(eastwood-xmi-test PRIVATE eastwood)
add_test(NAME xmi-midi-conversion COMMAND eastwood-xmi-test)

add_executable(eastwood-iff-test iff_test.cpp)
target_link_libraries(eastwood-iff-test PRIVATE eastwood)
add_test(NAME iff-group-traversal COMMAND eastwood-iff-test)

add_executable(eastwood-fnt-test fnt_test.cpp)
target_link_libraries(eastwood-fnt-test PRIVATE eastwood)
add_test(NAME fnt-glyph-rendering COMMAND eastwood-fnt-test)

add_executable(eastwood-exe-test exe_test.cpp)
target_link_libraries(eastwood-exe-test PRIVATE eastwood)
add_test(NAME dos-exe-segments COMMAND eastwood-exe-test)

# Use stand-in C entry points to exercise wrapper allocation failure paths.
add_executable(eastwood-opl-ownership-test opl_ownership_test.cpp
    ${LIBEASTWOOD_SOURCE_DIR}/src/adl/emuopl.cpp)
target_include_directories(eastwood-opl-ownership-test PRIVATE "${LIBEASTWOOD_SOURCE_DIR}/include")
target_link_libraries(eastwood-opl-ownership-test PRIVATE Threads::Threads)
add_test(NAME opl-wrapper-ownership COMMAND eastwood-opl-ownership-test)

# Also run the PCX regression in the build tree on all platforms.
add_executable(eastwood-pcx-test installed_pcx_test.cpp)
target_link_libraries(eastwood-pcx-test PRIVATE eastwood)
add_test(NAME pcx-indexed COMMAND eastwood-pcx-test)

add_executable(eastwood-voc-test voc_test.cpp)
target_link_libraries(eastwood-voc-test PRIVATE eastwood)
add_test(NAME voc-pcm-blocks COMMAND eastwood-voc-test)

add_executable(eastwood-cps-test cps_test.cpp)
target_link_libraries(eastwood-cps-test PRIVATE eastwood)
add_test(NAME cps-indexed COMMAND eastwood-cps-test)

add_executable(eastwood-map-test map_test.cpp)
target_link_libraries(eastwood-map-test PRIVATE eastwood)
add_test(NAME map-tile-rows COMMAND eastwood-map-test)

add_executable(eastwood-emc-test emc_test.cpp)
target_link_libraries(eastwood-emc-test PRIVATE eastwood)
add_test(NAME emc-roundtrip COMMAND eastwood-emc-test)
set_tests_properties(emc-roundtrip PROPERTIES TIMEOUT 15)

add_executable(eastwood-wsa-test wsa_test.cpp)
target_link_libraries(eastwood-wsa-test PRIVATE eastwood)
add_test(NAME wsa-frames COMMAND eastwood-wsa-test)

add_executable(eastwood-icn-test icn_test.cpp)
target_link_libraries(eastwood-icn-test PRIVATE eastwood)
add_test(NAME icn-map-tiles COMMAND eastwood-icn-test)

add_executable(eastwood-mmpx-test mmpx_test.cpp)
target_link_libraries(eastwood-mmpx-test PRIVATE eastwood)
add_test(NAME mmpx-indexed COMMAND eastwood-mmpx-test)

# Compare the optimized SIMD scaler with the complete, unmodified
# MIT-licensed scalar implementation across diverse boundary conditions.
add_executable(eastwood-mmpx-simd-test mmpx_simd_test.cpp mmpx_scalar_reference.cpp)
target_link_libraries(eastwood-mmpx-simd-test PRIVATE eastwood)
add_test(NAME mmpx-simd-bitexact COMMAND eastwood-mmpx-simd-test)

if(LIBEASTWOOD_BUILD_BENCHMARKS)
  add_executable(eastwood-mmpx-benchmark mmpx_benchmark.cpp mmpx_scalar_reference.cpp)
  target_link_libraries(eastwood-mmpx-benchmark PRIVATE eastwood)
endif()




add_executable(eastwood-superxbr-test superxbr_test.cpp)
target_link_libraries(eastwood-superxbr-test PRIVATE eastwood)
add_test(NAME superxbr-rgb COMMAND eastwood-superxbr-test)

add_executable(eastwood-shp-test shp_test.cpp)
target_link_libraries(eastwood-shp-test PRIVATE eastwood)
add_test(NAME shp-shared-frames COMMAND eastwood-shp-test "${CMAKE_CURRENT_SOURCE_DIR}/einstein.shp")

add_executable(eastwood-scale2x-test scale2x_test.cpp)
target_link_libraries(eastwood-scale2x-test PRIVATE eastwood)
add_test(NAME scale2x-upstream-parity COMMAND eastwood-scale2x-test)

add_executable(eastwood-hq4x-test hq4x_test.cpp)
target_link_libraries(eastwood-hq4x-test PRIVATE eastwood)
add_test(NAME hq4x-rgb COMMAND eastwood-hq4x-test)

add_executable(eastwood-hq4x-simd-test hq4x_simd_test.cpp hq4x_scalar_reference.cpp)
target_link_libraries(eastwood-hq4x-simd-test PRIVATE eastwood)
add_test(NAME hq4x-simd-bitexact COMMAND eastwood-hq4x-simd-test)

if(LIBEASTWOOD_BUILD_BENCHMARKS)
  add_executable(eastwood-hq4x-benchmark hq4x_benchmark.cpp hq4x_scalar_reference.cpp)
  target_link_libraries(eastwood-hq4x-benchmark PRIVATE eastwood)
endif()


add_executable(eastwood-palette-test palette_test.cpp)
target_link_libraries(eastwood-palette-test PRIVATE eastwood)
add_test(NAME palette-pal-export COMMAND eastwood-palette-test)

add_executable(eastwood-graphics-compression-test graphics_compression_test.cpp)
target_link_libraries(eastwood-graphics-compression-test PRIVATE eastwood)
add_test(NAME graphics-payload-encoding COMMAND eastwood-graphics-compression-test)

add_executable(eastwood-format80-simd-test format80_simd_test.cpp format80_scalar_reference.cpp)
target_link_libraries(eastwood-format80-simd-test PRIVATE eastwood)
add_test(NAME format80-byteexact COMMAND eastwood-format80-simd-test)
if(LIBEASTWOOD_BUILD_BENCHMARKS)
  add_executable(eastwood-format80-benchmark format80_benchmark.cpp format80_scalar_reference.cpp)
  target_link_libraries(eastwood-format80-benchmark PRIVATE eastwood)
endif()

# Preserve the old complete encoders/scalers as independent test oracles.
set(graphics_references format80_scalar_reference.cpp superxbr_reference.cpp)
add_executable(eastwood-graphics-parity-test graphics_parity_test.cpp ${graphics_references})
target_link_libraries(eastwood-graphics-parity-test PRIVATE eastwood)
add_test(NAME graphics-format80-superxbr-parity COMMAND eastwood-graphics-parity-test)
if(EASTWOOD_HAS_STD_SIMD)
  target_compile_definitions(eastwood-graphics-parity-test PRIVATE EASTWOOD_PCM_STD_SIMD=1)
endif()
if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood-graphics-parity-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood-graphics-parity-test PRIVATE PkgConfig::DRAKX_CPUINFO)
endif()
if(LIBEASTWOOD_BUILD_BENCHMARKS)
  add_executable(eastwood-graphics-benchmark graphics_benchmark.cpp ${graphics_references})
  target_link_libraries(eastwood-graphics-benchmark PRIVATE eastwood)
endif()

add_executable(eastwood-vqp-test vqp_test.cpp)
target_link_libraries(eastwood-vqp-test PRIVATE eastwood)
add_test(NAME vqp-cxx-api COMMAND eastwood-vqp-test)

add_executable(eastwood-tmp-test tmp_test.cpp)
target_link_libraries(eastwood-tmp-test PRIVATE eastwood)
add_test(NAME tmp-cxx-api COMMAND eastwood-tmp-test)

add_executable(eastwood-aud-test aud_test.cpp)
target_link_libraries(eastwood-aud-test PRIVATE eastwood)
add_test(NAME aud-cxx-api COMMAND eastwood-aud-test)

add_executable(eastwood-pcm-simd-test pcm_simd_test.cpp)
if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood-pcm-simd-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood-pcm-simd-test PRIVATE PkgConfig::DRAKX_CPUINFO)
endif()
add_test(NAME pcm-simd-parity COMMAND eastwood-pcm-simd-test)

# Direct kernel parity checks are always built. Benchmarks are opt-in.
add_executable(eastwood-pcm-mix-test pcm_mix_test.cpp)
add_test(NAME pcm-stereo-mix-parity COMMAND eastwood-pcm-mix-test)
if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood-pcm-mix-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood-pcm-mix-test PRIVATE PkgConfig::DRAKX_CPUINFO)
endif()
if(EASTWOOD_HAS_STD_SIMD)
  target_compile_definitions(eastwood-pcm-mix-test PRIVATE EASTWOOD_PCM_STD_SIMD=1)
endif()

add_executable(eastwood-vqp-simd-test vqp_simd_test.cpp)
add_test(NAME vqp-simd-parity COMMAND eastwood-vqp-simd-test)
if(EASTWOOD_HAS_STD_SIMD)
  target_compile_definitions(eastwood-pcm-simd-test PRIVATE EASTWOOD_PCM_STD_SIMD=1)
  target_compile_definitions(eastwood-vqp-simd-test PRIVATE EASTWOOD_PCM_STD_SIMD=1)
endif()
if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood-vqp-simd-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood-vqp-simd-test PRIVATE PkgConfig::DRAKX_CPUINFO)
endif()

if(LIBEASTWOOD_BUILD_BENCHMARKS)
  add_executable(eastwood-pcm-benchmark pcm_benchmark.cpp)
  add_executable(eastwood-vqp-benchmark vqp_benchmark.cpp)
  add_executable(eastwood-pcm-mix-benchmark pcm_mix_benchmark.cpp)
  if(EASTWOOD_HAS_STD_SIMD)
    target_compile_definitions(eastwood-pcm-benchmark PRIVATE EASTWOOD_PCM_STD_SIMD=1)
    target_compile_definitions(eastwood-vqp-benchmark PRIVATE EASTWOOD_PCM_STD_SIMD=1)
    target_compile_definitions(eastwood-pcm-mix-benchmark PRIVATE EASTWOOD_PCM_STD_SIMD=1)
  endif()
  if(LIBEASTWOOD_USE_CPUINFO)
    foreach(benchmark_target IN ITEMS eastwood-pcm-benchmark eastwood-vqp-benchmark eastwood-pcm-mix-benchmark)
      target_compile_definitions(${benchmark_target} PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
      target_link_libraries(${benchmark_target} PRIVATE PkgConfig::DRAKX_CPUINFO)
    endforeach()
  endif()
endif()


# Exact Format40 bitstream verification: independent original scalar encoder,
# deterministic patterns and boundary checks for 32/64-byte SIMD loads.
add_executable(eastwood-graphics-scan-test graphics_scan_test.cpp)
target_link_libraries(eastwood-graphics-scan-test PRIVATE eastwood)
add_test(NAME graphics-format40-simd-parity COMMAND eastwood-graphics-scan-test)
if(EASTWOOD_HAS_STD_SIMD)
  target_compile_definitions(eastwood-graphics-scan-test PRIVATE EASTWOOD_PCM_STD_SIMD=1)
endif()
if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood-graphics-scan-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood-graphics-scan-test PRIVATE PkgConfig::DRAKX_CPUINFO)
endif()

if(LIBEASTWOOD_BUILD_BENCHMARKS)
  add_executable(eastwood-graphics-scan-benchmark graphics_scan_benchmark.cpp)
  if(EASTWOOD_HAS_STD_SIMD)
    target_compile_definitions(eastwood-graphics-scan-benchmark PRIVATE EASTWOOD_PCM_STD_SIMD=1)
  endif()
  if(LIBEASTWOOD_USE_CPUINFO)
    target_compile_definitions(eastwood-graphics-scan-benchmark PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
    target_link_libraries(eastwood-graphics-scan-benchmark PRIVATE PkgConfig::DRAKX_CPUINFO)
  endif()
endif()

if(LIBEASTWOOD_BUILD_BENCHMARKS)
  add_executable(eastwood-format40-literal-benchmark
    format40_literal_benchmark.cpp format40_prior_reference.cpp)
  target_link_libraries(eastwood-format40-literal-benchmark PRIVATE eastwood)
endif()

# Validate bounded exception formatting and null-location callers.
add_executable(eastwood-exception-safety-test exception_test.cpp)
target_link_libraries(eastwood-exception-safety-test PRIVATE eastwood)
add_test(NAME exception-format-safety COMMAND eastwood-exception-safety-test)
add_executable(eastwood-bmp-read-test bmp_read_test.cpp)
target_link_libraries(eastwood-bmp-read-test PRIVATE eastwood)
add_test(NAME bmp-import-roundtrip COMMAND eastwood-bmp-read-test)

add_executable(eastwood-logging-test logging_test.cpp)
target_include_directories(eastwood-logging-test PRIVATE "${LIBEASTWOOD_SOURCE_DIR}/include")
add_test(NAME logging-standalone COMMAND eastwood-logging-test)

add_executable(eastwood-c-api-test c_api_test.c)
target_link_libraries(eastwood-c-api-test PRIVATE eastwood)
add_test(NAME c-encoder-api COMMAND eastwood-c-api-test)

add_executable(eastwood-xmidi-opl-test xmidi_opl_test.cpp)
target_link_libraries(eastwood-xmidi-opl-test PRIVATE eastwood Threads::Threads)
add_test(NAME xmidi-opl-rendering COMMAND eastwood-xmidi-opl-test)

add_executable(eastwood-opl-rhythm-test opl_rhythm_test.cpp)
target_link_libraries(eastwood-opl-rhythm-test PRIVATE eastwood Threads::Threads)
add_test(NAME opl-instrument-rhythm COMMAND eastwood-opl-rhythm-test)

add_executable(eastwood-emc-vm-test emc_vm_test.cpp)
target_link_libraries(eastwood-emc-vm-test PRIVATE eastwood)
add_test(NAME emc-bytecode-interpreter COMMAND eastwood-emc-vm-test)
set_tests_properties(emc-bytecode-interpreter xmidi-opl-rendering opl-instrument-rhythm PROPERTIES TIMEOUT 30)

# Boundary, alignment and sentinel checks for optional AVX-512 VBMI BMP conversion.
add_executable(eastwood-rgb-vbmi-test rgb_vbmi_test.cpp)
if(EASTWOOD_HAS_STD_SIMD)
  target_compile_definitions(eastwood-rgb-vbmi-test PRIVATE EASTWOOD_PCM_STD_SIMD=1)
endif()
if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood-rgb-vbmi-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood-rgb-vbmi-test PRIVATE PkgConfig::DRAKX_CPUINFO)
endif()
add_test(NAME rgb-vbmi-bitexact COMMAND eastwood-rgb-vbmi-test)

# Use real API declarations but stand-in functions to force CPUinfo rejection
# independently of the machine's actual hardware and OS support.
if(LIBEASTWOOD_USE_CPUINFO AND LIBEASTWOOD_CPUINFO_VBMI_OK)
  add_executable(eastwood-rgb-vbmi-dispatch-test rgb_vbmi_dispatch_test.cpp)
  target_compile_definitions(eastwood-rgb-vbmi-dispatch-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_include_directories(eastwood-rgb-vbmi-dispatch-test PRIVATE ${DRAKX_CPUINFO_INCLUDE_DIRS})
  foreach(fixture IN ITEMS allow deny-vbmi deny-f deny-bw no-cpu)
    add_test(NAME rgb-vbmi-dispatch-${fixture} COMMAND eastwood-rgb-vbmi-dispatch-test ${fixture})
  endforeach()
endif()

# Direct PAL packing/unpacking and Dune SHP remap parity, plus opt-in --bench.
add_executable(eastwood-palette-simd-test palette_simd_test.cpp)
target_include_directories(eastwood-palette-simd-test PRIVATE "${LIBEASTWOOD_SOURCE_DIR}/include")
if(EASTWOOD_HAS_STD_SIMD)
  target_compile_definitions(eastwood-palette-simd-test PRIVATE EASTWOOD_PCM_STD_SIMD=1)
endif()
if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood-palette-simd-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood-palette-simd-test PRIVATE PkgConfig::DRAKX_CPUINFO)
endif()
add_test(NAME palette-simd-bitexact COMMAND eastwood-palette-simd-test)

add_executable(eastwood-shp-format2-simd-test shp_format2_simd_test.cpp)
if(EASTWOOD_HAS_STD_SIMD)
  target_compile_definitions(eastwood-shp-format2-simd-test PRIVATE EASTWOOD_PCM_STD_SIMD=1)
endif()
if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood-shp-format2-simd-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood-shp-format2-simd-test PRIVATE PkgConfig::DRAKX_CPUINFO)
endif()
add_test(NAME shp-format2-simd-bitexact COMMAND eastwood-shp-format2-simd-test)

add_executable(eastwood-graphics-decode-simd-test graphics_decode_simd_test.cpp)
if(EASTWOOD_HAS_STD_SIMD)
  target_compile_definitions(eastwood-graphics-decode-simd-test PRIVATE EASTWOOD_PCM_STD_SIMD=1)
endif()
if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood-graphics-decode-simd-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood-graphics-decode-simd-test PRIVATE PkgConfig::DRAKX_CPUINFO)
endif()
add_test(NAME graphics-decode-simd-bitexact COMMAND eastwood-graphics-decode-simd-test)

add_executable(eastwood-indexed-scale-simd-test indexed_scale_simd_test.cpp)
target_link_libraries(eastwood-indexed-scale-simd-test PRIVATE eastwood)
if(EASTWOOD_HAS_STD_SIMD)
  target_compile_definitions(eastwood-indexed-scale-simd-test PRIVATE EASTWOOD_PCM_STD_SIMD=1)
endif()
if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood-indexed-scale-simd-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood-indexed-scale-simd-test PRIVATE PkgConfig::DRAKX_CPUINFO)
endif()
add_test(NAME indexed-scale-simd-bitexact COMMAND eastwood-indexed-scale-simd-test)

# AUD delta scan and state transitions: bit-exact kernel checks and optional --bench.
add_executable(eastwood-aud-kernels-test aud_kernels_test.cpp)
if(EASTWOOD_HAS_STD_SIMD)
  target_compile_definitions(eastwood-aud-kernels-test PRIVATE EASTWOOD_PCM_STD_SIMD=1)
endif()
if(LIBEASTWOOD_USE_CPUINFO)
  target_compile_definitions(eastwood-aud-kernels-test PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
  target_link_libraries(eastwood-aud-kernels-test PRIVATE PkgConfig::DRAKX_CPUINFO)
endif()
add_test(NAME aud-kernels-bitexact COMMAND eastwood-aud-kernels-test)

# Compare the real FMOPL entry point with the original sample-major
# implementation. The standalone executable also supports --bench.
if(UNIX AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_executable(eastwood-opl-simd-experiment opl_simd_experiment.c
    ../src/adl/OplSimdDispatch.cpp)
  target_include_directories(eastwood-opl-simd-experiment PRIVATE "${LIBEASTWOOD_SOURCE_DIR}/include")
  target_compile_definitions(eastwood-opl-simd-experiment PRIVATE EASTWOOD_OPL_ENABLE_SIMD=1)
  if(EASTWOOD_HAS_STD_SIMD)
    target_compile_definitions(eastwood-opl-simd-experiment PRIVATE EASTWOOD_PCM_STD_SIMD=1)
  endif()
  if(LIBEASTWOOD_USE_CPUINFO)
    target_compile_definitions(eastwood-opl-simd-experiment PRIVATE ${LIBEASTWOOD_CPUINFO_DEFINITIONS})
    target_link_libraries(eastwood-opl-simd-experiment PRIVATE PkgConfig::DRAKX_CPUINFO)
  endif()
  target_link_libraries(eastwood-opl-simd-experiment PRIVATE m)
  add_test(NAME opl-operator-bitexact COMMAND eastwood-opl-simd-experiment)
endif()

add_executable(eastwood-dunemap-test dune_map_test.cpp)
target_link_libraries(eastwood-dunemap-test PRIVATE eastwood Threads::Threads)
add_test(NAME dune-map-seed-parity COMMAND eastwood-dunemap-test)
