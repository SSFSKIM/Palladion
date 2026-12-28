# cpp/daemon/jobs/ — owner K9 (C1 FD2, FD3, FD14): the build job's stages (pld_daemon_build: K1's
# stages with the typeset and blob stages among them, no daemon needed) and palladiond's jobs
# (pld_daemon_jobs: build, render, sheet, keys, lint, dump, blobs, pick, meter, frame, chunk_plan, chunk_encode, and the CPU jobs
# solve, layout_boxes and session.build from their object libraries, registered through
# PALLADION_DAEMON_JOBS and linked whole into palladiond by
# cpp/daemon/core). The Python runner's
# generated module (python/palladion/runner/jobs_fb.py) comes from the same schema.
find_package(flatbuffers CONFIG REQUIRED)

# Of a surface that bends, a simulation's names hold what its points are made from and the text that makes them (src/bakes.cpp), or
# a repair there would leave what was made of the wrong ones.
set(_points "")
foreach(_file daemon/jobs/src/bakes.cpp eval/src/surface_points.cpp eval/src/skin.cpp eval/src/divide.cpp eval/src/expr_ops.cpp eval/include/palladion/eval/expr_ops.h
        eval/src/expr_program.cpp eval/include/palladion/eval/expr_program.h eval/src/resources.cpp
        ir/src/shape_block.cpp ir/include/palladion/ir/shape_block.h)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/cpp/${_file}")
  file(SHA256 "${CMAKE_SOURCE_DIR}/cpp/${_file}" _hash)
  string(APPEND _points "${_hash}")
endforeach()
string(SHA256 _points "${_points}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen/palladion/daemon/jobs/points_text.h"
  CONTENT "#pragma once\nnamespace palladion::daemon::jobs {\ninline constexpr char kPointsText[] = \"points/1 @_points@ @CMAKE_CXX_COMPILER_ID@ @CMAKE_CXX_COMPILER_VERSION@\";\n}\n" @ONLY)

pld_library(pld_daemon_build SOURCES src/build.cpp src/bakes.cpp src/pieces.cpp src/layout.cpp src/layout_css.cpp src/layout_items.cpp
  src/layout_poses.cpp src/layout_state.cpp src/layout_text.cpp src/layout_avoid.cpp
  src/opened_packages.cpp src/publish_order.cpp src/saved_shaders.cpp src/shader_answers.cpp src/shader_stage.cpp src/squeeze.cpp
  DEPS pld_shaderc pld_shaderc_answers pld_scene pld_sim pld_render_expr_core pld_typeset pld_curve pld_daemon_item_outline pld_daemon_font_files pld_eval PUBLIC_DEPS pld_ir_build pld_ir)

target_include_directories(pld_daemon_build PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen")

pld_test(pld_daemon_build_test SOURCES tests/build_test.cpp tests/layout_test.cpp tests/layout_bytes_test.cpp
  tests/layout_avoid_test.cpp tests/layout_items_test.cpp tests/layout_members_test.cpp tests/layout_poses_test.cpp tests/layout_state_test.cpp
  tests/layout_text_test.cpp tests/layout_travel_test.cpp tests/shader_light_test.cpp tests/shader_stage_test.cpp tests/typeset_call_test.cpp
  DEPS pld_shaderc pld_daemon_build pld_daemon_lint pld_eval pld_curve pld_daemon_item_outline pld_typeset pld_render_package)
target_include_directories(pld_daemon_build_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests"
  "${CMAKE_CURRENT_SOURCE_DIR}/src")  # typeset_call.h, the layout stage's headers
pld_test_memory(pld_daemon_build_test 2 9)
pld_source_paths(tests/build_test.cpp PLD_TEST_FONTS=${CMAKE_SOURCE_DIR}/rust/palladion_typeset/tests/fonts)

pld_test(pld_daemon_opened_packages_test SOURCES tests/opened_packages_test.cpp DEPS pld_daemon_build pld_eval pld_ir_build)
target_include_directories(pld_daemon_opened_packages_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests"
  "${CMAKE_CURRENT_SOURCE_DIR}/src")  # opened_packages.h

# Simulations (P3): what a run's names hang on, and what the build puts in of what the store has.
pld_test(pld_daemon_bakes_test SOURCES tests/bakes_test.cpp DEPS pld_daemon_build pld_eval pld_ir_build pld_sim)
target_include_directories(pld_daemon_bakes_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_CURRENT_SOURCE_DIR}/src")  # bakes.h

pld_test(pld_daemon_pieces_test SOURCES tests/pieces_test.cpp DEPS pld_daemon_build)
target_include_directories(pld_daemon_pieces_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")  # pieces.h

# A change of shape through the build job (C3 V2): the bake stage captures its outlines after layout.
pld_test(pld_daemon_outline_build_test SOURCES tests/outline_build_test.cpp DEPS pld_daemon_build pld_eval)
# What the layout stage places, through each build (C3 V1): K1's build alone refuses it at its close.
pld_test(pld_daemon_placement_build_test SOURCES tests/placement_build_test.cpp DEPS pld_daemon_build pld_eval)
target_include_directories(pld_daemon_outline_build_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
target_include_directories(pld_daemon_placement_build_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")

set(_schema "${CMAKE_CURRENT_SOURCE_DIR}/schema/jobs.fbs")
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_command(
  OUTPUT "${_gen}/palladion/daemon/jobs/wire/jobs_generated.h"
  COMMAND flatbuffers::flatc --cpp --scoped-enums -o "${_gen}/palladion/daemon/jobs/wire" "${_schema}"
  DEPENDS "${_schema}"
  COMMENT "flatc: palladiond's K9 jobs"
  VERBATIM)
add_custom_target(pld_daemon_jobs_generated DEPENDS "${_gen}/palladion/daemon/jobs/wire/jobs_generated.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_schema}")
file(SHA256 "${_schema}" _jobs_schema_id)
file(CONFIGURE OUTPUT "${_gen}/palladion/daemon/jobs/schema_id.h" CONTENT
  "// Generated by cpp/daemon/jobs/CMakeLists.txt; do not edit.\n#pragma once\nnamespace palladion::daemon::jobs {\ninline constexpr char kJobsSchemaId[] = \"${_jobs_schema_id}\";\n}\n")

# The payloads' generated header and the schema's id, for clients (cpp/daemon/cli).
add_library(pld_daemon_jobs_wire INTERFACE)
add_dependencies(pld_daemon_jobs_wire pld_daemon_jobs_generated)
target_include_directories(pld_daemon_jobs_wire INTERFACE "${_gen}")
target_link_libraries(pld_daemon_jobs_wire INTERFACE flatbuffers::flatbuffers)

pld_library(pld_daemon_jobs SOURCES src/jobs.cpp src/bake.cpp src/chunks.cpp src/chunks_present.cpp src/chunks_loop.cpp src/frame_keys.cpp src/mixed.cpp src/plan_ahead.cpp src/film_looks.cpp
  src/exposure.cpp src/loop_request.cpp src/kept_pipelines.cpp src/pictures_present.cpp src/pictures_loop.cpp src/png.cpp src/box_filter.cpp src/caption.cpp
  DEPS pld_shaderc pld_sim pld_view3d_meter pld_scene pld_package_source pld_render_materials pld_render_traced pld_coverage2d_frame pld_loop_engine pld_loop_sinks pld_media_clip
  PUBLIC_DEPS pld_daemon_build pld_daemon_core pld_render_delegate pld_daemon_lint pld_daemon_jobs_wire pld_media pld_media_chunks pld_media_pictures)

# loop_request.h: the frame loop's hardware encoder, where the platform's SDK is there to build it with.
target_link_libraries(pld_daemon_jobs PRIVATE ${CMAKE_DL_LIBS} $<TARGET_NAME_IF_EXISTS:pld_loop_encoder>)
target_compile_definitions(pld_daemon_jobs PRIVATE $<$<TARGET_EXISTS:pld_loop_encoder>:PLD_LOOP_ENCODER>)

# The PNG writer, read back by Python's zlib. The probe also times it.
add_executable(pld-png-probe tests/png_probe.cpp src/png.cpp)
target_include_directories(pld-png-probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(pld-png-probe PRIVATE pld_render_tier0)
target_compile_options(pld-png-probe PRIVATE -Wall -Wextra)
add_test(NAME pld_daemon_png
  COMMAND "${PALLADION_PYTHON3}" -m pytest -q -p no:cacheprovider "${CMAKE_CURRENT_SOURCE_DIR}/tests/png_test.py")
set_tests_properties(pld_daemon_png PROPERTIES ENVIRONMENT "PALLADION_PNG_PROBE=$<TARGET_FILE:pld-png-probe>")

# The `solve` job (src/solve.cpp, C3 V3 B9, on leave in this path): the timing solve alone, which
# touches no device, renderer or frame state. Its own object library, and a test that links it
# alone with the IR build and the daemon core, so a reference from solve.cpp that needs the
# renderer, RHI or render-frame libraries fails that link. Its objects are archived into pld_daemon_jobs (an object library linked directly),
# so palladiond's whole-archive link carries its registration.
add_library(pld_daemon_solve_job OBJECT src/solve.cpp)
target_compile_options(pld_daemon_solve_job PRIVATE -Wall -Wextra)
target_link_libraries(pld_daemon_solve_job PUBLIC pld_ir_build pld_daemon_core pld_daemon_jobs_wire)
target_link_libraries(pld_daemon_jobs PRIVATE pld_daemon_solve_job)
pld_test(pld_daemon_solve_job_test SOURCES tests/solve_job_test.cpp DEPS pld_daemon_solve_job pld_ir_build)
target_include_directories(pld_daemon_solve_job_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
target_compile_definitions(pld_daemon_solve_job_test PRIVATE
  PALLADION_SOLVE_JOB_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}/src/solve.cpp")  # its #include allow-list

# Like solve, register the read in palladiond but link its test without any renderer.
# The request and reply are in the IPC measure schema, not the build job's schema.
add_library(pld_daemon_layout_boxes_job OBJECT src/layout_boxes.cpp)
target_compile_options(pld_daemon_layout_boxes_job PRIVATE -Wall -Wextra)
target_link_libraries(pld_daemon_layout_boxes_job PUBLIC pld_daemon_build pld_daemon_core)
target_link_libraries(pld_daemon_jobs PRIVATE pld_daemon_layout_boxes_job)
pld_test(pld_daemon_layout_boxes_test SOURCES tests/layout_boxes_test.cpp DEPS pld_daemon_layout_boxes_job)
target_include_directories(pld_daemon_layout_boxes_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")

# The `session.build` job (src/session_build.cpp, C3's bake session, on leave in this path): the
# build as a job that may call its client, with the session's jobs layer (src/session_build.h:
# the canonical read record, the callout adapter, the answer's envelope). Its own object
# library, archived into pld_daemon_jobs as solve's is, so palladiond's whole-archive link carries
# its registration.
add_library(pld_daemon_session_build_job OBJECT src/session_build.cpp)
target_compile_options(pld_daemon_session_build_job PRIVATE -Wall -Wextra)
target_link_libraries(pld_daemon_session_build_job PUBLIC pld_daemon_build pld_ir_build pld_eval pld_daemon_core
  pld_daemon_jobs_wire)
target_link_libraries(pld_daemon_jobs PRIVATE pld_daemon_session_build_job)
pld_test(pld_daemon_session_build_test SOURCES tests/session_build_test.cpp
  DEPS pld_daemon_session_build_job pld_daemon_build pld_ir_build pld_eval)
target_include_directories(pld_daemon_session_build_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests"
  "${CMAKE_CURRENT_SOURCE_DIR}/src")  # session_build.h

# The jobs in process: refusals that come before a device (jobs_test) and the render-side ones
# (jobs_gpu_test, on this host's device).
pld_test(pld_daemon_jobs_test SOURCES tests/jobs_test.cpp tests/plan_ahead_test.cpp
  tests/kept_pipelines_test.cpp tests/film_looks_test.cpp DEPS pld_daemon_jobs pld_ir_build pld_graph
  pld_exprnodes_layout pld_package_source pld_render_traced)  # as frame_keys.h includes it
target_include_directories(pld_daemon_jobs_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests"
  "${CMAKE_CURRENT_SOURCE_DIR}/src")  # frame_files.h
pld_test_memory(pld_daemon_jobs_test 1 3)
# How a plan keeps up with a draw, timed without one.
add_executable(pld-plan-times EXCLUDE_FROM_ALL tests/plan_times.cpp)
target_include_directories(pld-plan-times PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(pld-plan-times PRIVATE pld_daemon_jobs pld_exprnodes_layout pld_package_source)
target_compile_options(pld-plan-times PRIVATE -Wall -Wextra)
set_target_properties(pld-plan-times PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
pld_test(pld_daemon_jobs_gpu_test SOURCES tests/jobs_gpu_test.cpp tests/cache_jobs_gpu_test.cpp
  DEPS pld_daemon_jobs pld_ir_build pld_typeset pld_media pld_package_source pld_render_traced pld_loop_outputs LABELS gpu)
target_include_directories(pld_daemon_jobs_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests"
  "${CMAKE_SOURCE_DIR}/cpp/render/delegate/tests" "${CMAKE_CURRENT_SOURCE_DIR}/src")  # encode_seam.h
pld_test(pld_daemon_bake_job_gpu_test SOURCES tests/bake_job_gpu_test.cpp DEPS pld_daemon_jobs pld_ir_build pld_sim LABELS gpu)
target_include_directories(pld_daemon_bake_job_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
# The picture jobs on the frame loop's path: the tests of what a job leaves, whichever renderer drew it.
add_test(NAME pld_daemon_jobs_loop_test COMMAND pld_daemon_jobs_gpu_test
  "--gtest_filter=JobsGpu.AnInterrupted*:JobsGpu.ASheet*:JobsGpu.AnOutputLarger*:CacheJobsGpu.AFrameKeySeen*:CacheJobsGpu.KeysRows*")
# In a process of its own: it changes the loop's nodes (src/loop_seam.h).
add_test(NAME pld_daemon_jobs_loop_fault_test COMMAND pld_daemon_jobs_gpu_test "--gtest_filter=JobsGpu.ANodeThatThrows*")
set_tests_properties(pld_daemon_jobs_loop_test pld_daemon_jobs_loop_fault_test
  PROPERTIES LABELS gpu ENVIRONMENT "PALLADION_FRAME_PATH=loop")
# cmake/gpu_test_guard.cpp's additions to every GPU test binary (#342), checked without a GPU: a binary
# that links the guard as the gpu-labelled ones do, with the load guard's variables cleared (it is
# not a GPU program, so the machine's load limits do not apply to it).
pld_test(pld_daemon_gpu_test_guard_test SOURCES tests/gpu_test_guard_test.cpp)
target_link_libraries(pld_daemon_gpu_test_guard_test PRIVATE pld_gpu_test_guard)
set_tests_properties(pld_daemon_gpu_test_guard_test PROPERTIES ENVIRONMENT "PALLADION_LOAD_CEILING=;PALLADION_LOAD_STOP=")
if(APPLE)  # the API's checks alone: beside the shader checks they allow a kernel half its group memory, and the 2D front's take more
  set_tests_properties(pld_daemon_jobs_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=0;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()

# A contact sheet's cells against the box filter's definition: no device, no daemon.
pld_test(pld_daemon_box_filter_test SOURCES tests/box_filter_test.cpp src/box_filter.cpp)
target_include_directories(pld_daemon_box_filter_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")  # box_filter.h
# What a frame's meter becomes: an exposure.
pld_test(pld_daemon_exposure_test SOURCES tests/exposure_test.cpp DEPS pld_daemon_jobs pld_view3d_meter pld_ir_build pld_package_source)
target_include_directories(pld_daemon_exposure_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_CURRENT_SOURCE_DIR}/src")  # exposure.h
pld_test(pld_daemon_caption_test SOURCES tests/caption_test.cpp src/caption.cpp)
target_include_directories(pld_daemon_caption_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")  # caption.h

# Narration clips through K1's build stages (no daemon).
pld_test(pld_daemon_narration_test SOURCES tests/narration_test.cpp DEPS pld_ir_build pld_eval)
target_include_directories(pld_daemon_narration_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
