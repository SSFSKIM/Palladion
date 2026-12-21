# Producer callbacks can read a frame without linking its factory or GPU code.
add_library(pld_render_context INTERFACE)
target_include_directories(pld_render_context INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(pld_render_context INTERFACE pld_scene)
pld_test(pld_motion_worker_test SOURCES tests/worker_test.cpp DEPS pld_render_context pld_render_tier0 pld_view3d_prepare)

pld_library(pld_regions SOURCES src/regions.cpp src/mesh.cpp src/submission.cpp PUBLIC_DEPS pld_scene)
pld_test(pld_regions_test SOURCES tests/regions_test.cpp tests/mesh_test.cpp tests/submission_test.cpp DEPS pld_regions)

pld_library(pld_motion_composite SOURCES src/composite.cpp PUBLIC_DEPS pld_regions pld_graph pld_render_context)
pld_test(pld_motion_composite_test SOURCES tests/composite_test.cpp tests/context_test.cpp tests/counters_test.cpp
  tests/hull_test.cpp tests/grid_test.cpp DEPS pld_motion_composite pld_render_tier0_overlay pld_perf_pdl)
target_link_libraries(pld_motion_composite PRIVATE pld_motion_shaders pld_curve)
target_include_directories(pld_motion_composite PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/frame/src")

# Through gpu/testkit/run_battery.sh, not a host-default ctest.
add_executable(pld-motion-check tests/cluster_gpu_test.cpp tests/composite_gpu_test.cpp)
target_compile_options(pld-motion-check PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld-motion-check PRIVATE pld_motion_composite pld_regions_check_shaders
  pld_gpu_testkit GTest::gtest_main pld_gpu_test_guard)
set_target_properties(pld-motion-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME pld_motion_check_script_test COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_test.sh")

# Only identity harnesses link the default-contraction control.
pld_library(pld_motion_reference SOURCES tests/reference.cpp PUBLIC_DEPS pld_motion_composite
  DEPS pld_motion_reference_shaders)
pld_test(pld_motion_reference_test SOURCES tests/reference_test.cpp DEPS pld_motion_reference)

# Private Linux comparison. Use the same installation as the CLI control.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND PALLADION_INSTALL_BIN AND EXISTS "${PALLADION_INSTALL_BIN}/ffmpeg")
  file(REAL_PATH "${PALLADION_INSTALL_BIN}/ffmpeg" cli)
  get_filename_component(bin "${cli}" DIRECTORY)
  get_filename_component(prefix "${bin}" DIRECTORY)
  set(delivery "${CMAKE_SOURCE_DIR}/cpp/media/tests/delivery")
  add_library(n1_borrow STATIC "${delivery}/n1_linked.c")
  add_executable(n1_check EXCLUDE_FROM_ALL "${delivery}/n1_linked.c")
  foreach(t IN ITEMS n1_borrow n1_check)
    target_include_directories(${t} PRIVATE "${prefix}/include")
    target_link_libraries(${t} PRIVATE "${prefix}/lib/libavformat.so" "${prefix}/lib/libavcodec.so"
                                      "${prefix}/lib/libavutil.so")
    target_compile_features(${t} PRIVATE c_std_11)
  endforeach()
  target_compile_definitions(n1_borrow PRIVATE N1_BORROW)
  target_compile_definitions(pld_motion_composite_test PRIVATE PLD_LINKED_TRIAL)
  target_include_directories(pld_motion_composite_test PRIVATE "${delivery}")
  target_link_libraries(pld_motion_composite_test PRIVATE n1_borrow)
  set_target_properties(n1_check pld_motion_composite_test PROPERTIES BUILD_RPATH "${prefix}/lib")
endif()

include("${CMAKE_SOURCE_DIR}/perf/c11/pq_incremental/n1/retained.cmake")
include("${CMAKE_SOURCE_DIR}/perf/c11/pq_incremental/n1/opening.cmake")
include("${CMAKE_SOURCE_DIR}/perf/pq_shot/group.cmake")
target_include_directories(pld_motion_composite_test PRIVATE "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}")
target_link_libraries(pld_motion_composite_test PRIVATE pq-gather)
include("${CMAKE_SOURCE_DIR}/perf/c11/pq_incremental/n1/motion.cmake")

# The private delivery probe needs the same generated headers and pinned
# dependencies as the CPU renderer; don't reconstruct the link line in Python.
if(TARGET n1_borrow)
  add_executable(pq-tangent-frames EXCLUDE_FROM_ALL "${delivery}/tangent_frames.cpp")
  target_include_directories(pq-tangent-frames PRIVATE "${CMAKE_SOURCE_DIR}")
  target_compile_options(pq-tangent-frames PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
  target_link_libraries(pq-tangent-frames PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve pld_render_tier0)
  set_target_properties(pq-tangent-frames PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

  # Private alternative consumer of the same snapshot and strip program.
  # tangent_sparse.h is supplied by the cooperating painter trial.
  add_executable(pq-tangent-borrow EXCLUDE_FROM_ALL "${delivery}/tangent_frames.cpp")
  target_compile_definitions(pq-tangent-borrow PRIVATE PQ_TANGENT_BORROW=1)
  target_compile_options(pq-tangent-borrow PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
  target_include_directories(pq-tangent-borrow PRIVATE
    "${CMAKE_SOURCE_DIR}/perf/c11/pq_incremental/n1" "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src"
    "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/perf/pq_shot" "${CMAKE_SOURCE_DIR}" "${prefix}/include")
  target_link_libraries(pq-tangent-borrow PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve
    pld_render_tier0 "${prefix}/lib/libavformat.so" "${prefix}/lib/libavcodec.so" "${prefix}/lib/libavutil.so")
  set_target_properties(pq-tangent-borrow PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    BUILD_RPATH "${prefix}/lib")
endif()

# Standalone CPU intermediate, no sink, daemon protocol or graph changes.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(zstd CONFIG REQUIRED)
  add_executable(pq-ink-regions EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/cpp/media/tests/delivery/ink_regions.cpp")
  # Same private rolling CPU producer as pq-illustration-test. Its SHA-
  # guarded sweep and bridge includes are generated by motion.cmake.
  set(ink_src "${CMAKE_SOURCE_DIR}/perf/c11/pq_incremental/n1")
  target_sources(pq-ink-regions PRIVATE "${ink_src}/motion_gate.cpp" "${ink_src}/motion_band.cpp")
  target_compile_definitions(pq-ink-regions PRIVATE PLD_MOTION_1080=1)
  target_include_directories(pq-ink-regions PRIVATE "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}"
    "${ink_src}" "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src")
  target_compile_options(pq-ink-regions PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
  target_link_libraries(pq-ink-regions PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve
    pld_render_tier0 zstd::libzstd_static)
  set_target_properties(pq-ink-regions PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

  # Private geometry comparator only. LocalRows uses motion-sweep.inc
  # generated above from the SHA-guarded CPU strip source.
  add_executable(pq-geometry-rows EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/cpp/media/tests/delivery/geometry_rows.cpp")
  target_include_directories(pq-geometry-rows PRIVATE "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}"
    "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src")
  target_compile_options(pq-geometry-rows PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
  target_link_libraries(pq-geometry-rows PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve
    pld_render_tier0 zstd::libzstd_static)
  set_target_properties(pq-geometry-rows PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

  # Test-only: joint Screen revision and independent shutter clock.
  add_executable(pq-beam-revision EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/cpp/media/tests/delivery/beam_revision.cpp")
  add_executable(pq-beam-clock EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/cpp/media/tests/delivery/beam_clock.cpp")
  add_executable(pq-beam-clock48 EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/cpp/media/tests/delivery/beam_clock.cpp")
  target_compile_definitions(pq-beam-clock48 PRIVATE PQ_CLOCK_48=1)
  add_executable(pq-beam-stream EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/cpp/media/tests/delivery/beam_clock.cpp"
    "${CMAKE_SOURCE_DIR}/docs/doperpowers/ledgers/2026-12-20-classroom-joint/parallax-refine.cpp")
  target_compile_definitions(pq-beam-stream PRIVATE PQ_STREAM_CLOCK=1)
  add_executable(pq-panel-study EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/docs/doperpowers/ledgers/2026-12-20-classroom-joint/parallax-refine.cpp")
  target_compile_definitions(pq-panel-study PRIVATE PQ_PANEL_STUDY=1)
  target_compile_options(pq-panel-study PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
  target_link_libraries(pq-panel-study PRIVATE pld_ir zstd::libzstd_static)
  set_target_properties(pq-panel-study PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  add_executable(pq-beam-eight EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/cpp/media/tests/delivery/beam_eight.cpp")
  add_executable(pq-beam-pan EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/cpp/media/tests/delivery/beam_pan.cpp")
  # Same compilation options as pld_eval, not the stock-lane FP overrides.
  # Include the original realization TU only in the private shutter trials.
  add_library(pq-clock-slice OBJECT EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/cpp/media/tests/delivery/beam_clock_slice.cpp")
  target_include_directories(pq-clock-slice PRIVATE "${CMAKE_SOURCE_DIR}")
  target_compile_options(pq-clock-slice PRIVATE -Wall -Wextra)
  target_link_libraries(pq-clock-slice PRIVATE pld_eval)
  target_sources(pq-beam-clock PRIVATE $<TARGET_OBJECTS:pq-clock-slice>)
  target_sources(pq-beam-clock48 PRIVATE $<TARGET_OBJECTS:pq-clock-slice>)
  target_sources(pq-beam-stream PRIVATE $<TARGET_OBJECTS:pq-clock-slice>)
  target_sources(pq-beam-eight PRIVATE $<TARGET_OBJECTS:pq-clock-slice>)
  target_sources(pq-beam-pan PRIVATE $<TARGET_OBJECTS:pq-clock-slice>)
  foreach(t IN ITEMS pq-beam-revision pq-beam-clock pq-beam-clock48 pq-beam-stream pq-beam-eight pq-beam-pan)
    target_include_directories(${t} PRIVATE "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}"
      "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src" "${CMAKE_SOURCE_DIR}/perf/pq_shot" "${ink_src}")
    target_compile_options(${t} PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
    target_link_libraries(${t} PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve
      pld_render_tier0 zstd::libzstd_static)
    set_target_properties(${t} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  endforeach()
endif()
