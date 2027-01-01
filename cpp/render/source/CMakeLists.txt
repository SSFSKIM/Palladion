# The residency interface exports the loop headers without the engine.
pld_library(pld_package_source SOURCES src/package.cpp src/setup.cpp src/film.cpp src/sums.cpp src/views.cpp
  PUBLIC_DEPS pld_loop_residency pld_scene pld_render_context pld_motion_composite pld_exprnodes pld_render_package pld_rows pld_shapes pld_media_chunks
  DEPS pld_media_pictures pld_cuts pld_patches pld_world2d pld_overlay2d pld_coverage2d_frame pld_coverage2d_node pld_view3d_raster_outputs pld_view3d_plain pld_view3d pld_render_map pld_render_materials pld_render_rays pld_render_shadows pld_render_sky pld_render_traced pld_render_clear pld_loop_outputs pld_loop_fused_outputs pld_loop_mix pld_loop_finish pld_view3d_glow pld_view3d_meter pld_view3d_layers)

pld_test(pld_package_source_test SOURCES tests/package_test.cpp
  DEPS pld_package_source pld_exprnodes pld_ir_build pld_overlay2d pld_coverage2d_frame pld_coverage2d_node pld_view3d pld_render_shadows pld_render_sky pld_gpu_trace pld_loop_engine pld_loop_outputs pld_loop_sinks pld_loop_finish pld_view3d_glow pld_view3d_meter pld_view3d_plain pld_daemon_build)
target_include_directories(pld_package_source_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
pld_test_memory(pld_package_source_test 2 3)
pld_test(pld_sums_source_test SOURCES tests/sums_test.cpp DEPS pld_package_source pld_render_traced pld_loop_engine)
pld_test(pld_film_source_test SOURCES tests/film_test.cpp
  DEPS pld_package_source pld_exprnodes pld_ir_build pld_overlay2d pld_coverage2d_frame pld_coverage2d_node pld_gpu_trace pld_loop_engine pld_loop_mix pld_loop_sinks pld_daemon_build)
target_include_directories(pld_film_source_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
pld_test_memory(pld_film_source_test 1 3)
# Their scenes are built as an author's are, and drawn on lavapipe or a Linux GPU.
pld_test(pld_materials_gpu_test SOURCES tests/materials_test.cpp tests/material_tiles_test.cpp tests/paints_test.cpp
  DEPS pld_package_source pld_exprnodes pld_ir_build pld_eval_testing pld_gpu_testkit pld_loop_engine pld_loop_sinks pld_daemon_build pld_shaderc
    pld_view3d pld_render_materials pld_render_package pld_render_rays pld_render_shadows pld_rows
  LABELS gpu)
target_include_directories(pld_materials_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_SOURCE_DIR}/cpp/render/shapes/tests" "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests"
  "${CMAKE_SOURCE_DIR}/cpp/daemon/jobs/src")
pld_test(pld_lines_gpu_test SOURCES tests/lines_test.cpp
  DEPS pld_package_source pld_view3d pld_exprnodes pld_ir_build pld_eval_testing pld_gpu_testkit pld_loop_engine pld_loop_sinks pld_daemon_build
  LABELS gpu)
target_include_directories(pld_lines_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
pld_test(pld_lines_glow_gpu_test SOURCES tests/lines_glow_test.cpp
  DEPS pld_package_source pld_view3d pld_exprnodes pld_ir_build pld_eval_testing pld_gpu_testkit pld_loop_engine pld_loop_sinks pld_daemon_build
  LABELS gpu)
target_include_directories(pld_lines_glow_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_lines_gpu_test pld_lines_glow_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
  # The API's checks alone: beside the shader checks they allow a kernel half its group memory, and coverage_few takes more.
  set_tests_properties(pld_materials_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=0;MTL_DEBUG_LAYER_ERROR_MODE=assert;PALLADION_GPU_API_VALIDATION_ONLY=1")
endif()
pld_test(pld_views_gpu_test SOURCES tests/views_test.cpp
  DEPS pld_package_source pld_ir_build pld_eval_testing pld_coverage2d_frame pld_view3d pld_gpu_testkit pld_loop_engine pld_loop_sinks
  LABELS gpu)
target_include_directories(pld_views_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" src)  # src: where views are placed
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_views_gpu_test PROPERTIES ENVIRONMENT  # the API's checks alone: view3d/CMakeLists.txt, of its cards
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=0;MTL_DEBUG_LAYER_ERROR_MODE=assert;PALLADION_GPU_API_VALIDATION_ONLY=1")
endif()
# Every pipeline of a daemon's registries, made and not drawn with. Where the driver has kept none of them that takes minutes.
pld_test(pld_source_forms_gpu_test SOURCES tests/forms_gpu_test.cpp
  DEPS pld_package_source pld_exprnodes pld_coverage2d_node pld_gpu_testkit
  LABELS gpu)
set_tests_properties(pld_source_forms_gpu_test PROPERTIES TIMEOUT 5400)
if(APPLE)
  set_tests_properties(pld_source_forms_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
if(APPLE)  # a Mac's plain light
  pld_test(pld_source_plain_gpu_test SOURCES tests/plain_gpu_test.cpp
    DEPS pld_package_source pld_view3d_plain pld_render_materials pld_ir_build pld_gpu_testkit pld_loop_engine pld_loop_sinks
    LABELS gpu)
  target_link_libraries(pld_source_plain_gpu_test PRIVATE "-framework CoreVideo" "-framework IOSurface" "-framework CoreFoundation")
  target_include_directories(pld_source_plain_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
  # The API's checks alone beside the full light, whose shadows' kernels have no room for the shaders'; and plain light alone with both.
  set_tests_properties(pld_source_plain_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=0;MTL_DEBUG_LAYER_ERROR_MODE=assert;PALLADION_GPU_API_VALIDATION_ONLY=1")
  add_test(NAME pld_source_plain_checked_gpu_test COMMAND pld_source_plain_gpu_test "--gtest_filter=PlainGpu.AFrameOfManyTriangles*" --gtest_fail_if_no_test_selected)
  set_tests_properties(pld_source_plain_checked_gpu_test PROPERTIES LABELS gpu ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
# Frames that share their light with those beside them.
pld_test(pld_source_neighbours_gpu_test SOURCES tests/neighbours_test.cpp
  DEPS pld_package_source pld_exprnodes pld_ir_build pld_gpu_testkit pld_loop_engine pld_loop_mix pld_loop_sinks pld_loop_neighbours_check_shaders pld_view3d pld_overlay2d pld_coverage2d_node
  LABELS gpu)
target_include_directories(pld_source_neighbours_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
if(APPLE)
  set_tests_properties(pld_source_neighbours_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
add_test(NAME pld_classroom_rate_report_test COMMAND "${Python3_EXECUTABLE}" -m unittest discover
  -s "${CMAKE_CURRENT_SOURCE_DIR}/tests" -p "test_*.py")

# Explicit test programs: only pld-source-legacy links the old renderer, and only for its time (tests/legacy.cpp).
find_package(Vulkan REQUIRED)  # driver_memory.cpp counts calls to it
add_executable(pld-first-3d tests/first_3d.cpp tests/driver_memory.cpp)
target_link_libraries(pld-first-3d PRIVATE pld_package_source pld_loop_finish pld_view3d_glow pld_view3d_raster_outputs pld_view3d_plain pld_exprnodes pld_loop_engine pld_loop_outputs pld_loop_fused_outputs
  pld_loop_sinks pld_render_materials pld_view3d pld_gpu_trace Vulkan::Vulkan ${CMAKE_DL_LIBS})
if(APPLE)  # the surfaces of tests/loop_rate.h
  target_link_libraries(pld-first-3d PRIVATE "-framework CoreVideo" "-framework IOSurface" "-framework CoreFoundation")
endif()
add_executable(pld-source-2d tests/video_2d.cpp tests/driver_memory.cpp)
target_link_libraries(pld-source-2d PRIVATE pld_package_source pld_media_pictures pld_loop_finish pld_exprnodes pld_loop_engine pld_loop_outputs pld_loop_fused_outputs
  pld_loop_sinks pld_overlay2d pld_coverage2d_node pld_view3d Vulkan::Vulkan ${CMAKE_DL_LIBS})
# cpp/media comes later, and has an encoder for the loop only where the host's SDK has one.
target_link_libraries(pld-source-2d PRIVATE $<TARGET_NAME_IF_EXISTS:pld_loop_encoder>)
target_compile_definitions(pld-source-2d PRIVATE $<$<TARGET_EXISTS:pld_loop_encoder>:PLD_LOOP_ENCODER>)
add_executable(pld-source-runs tests/runs.cpp)
target_link_libraries(pld-source-runs PRIVATE pld_package_source pld_exprnodes pld_loop_engine pld_loop_outputs pld_loop_fused_outputs
  pld_loop_sinks pld_overlay2d pld_coverage2d_node pld_view3d)
add_executable(pld-source-fade tests/fade.cpp)
target_link_libraries(pld-source-fade PRIVATE pld_package_source pld_exprnodes pld_loop_engine pld_loop_sinks)
# The closed-form fixtures through the loop (ci/jobs.d/c4.toml). It links nothing of the old renderer: from cpp/render/frame
# come K6's fixtures and the build's table of view transforms.
add_executable(pld-loop-closedform tests/closedform.cpp)
target_link_libraries(pld-loop-closedform PRIVATE pld_package_source pld_view3d pld_exprnodes pld_coverage2d_node pld_loop_engine pld_loop_sinks
  pld_closedform_s3 pld_closedform_k6 pld_closedform_c9 pld_closedform_c4 pld_reference_ocio pld_frame_shaders)
target_include_directories(pld-loop-closedform PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/frame/src")
add_executable(pld-source-warm tests/warm.cpp)
target_link_libraries(pld-source-warm PRIVATE pld_package_source)
add_executable(pld-source-pipelines tests/pipelines.cpp)
target_link_libraries(pld-source-pipelines PRIVATE pld_package_source)
# A bundle identifier of its own gives it a folder of its own in Apple's shader cache, which can be emptied without
# touching another program's (tests/warm.cpp). Signed again, since the linker's signature binds no plist.
if(APPLE)
  set(_pld_warm_plist "${CMAKE_CURRENT_BINARY_DIR}/pld-source-warm.plist")
  file(WRITE "${_pld_warm_plist}" [=[<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleIdentifier</key>
  <string>org.palladion.source-warm</string>
  <key>CFBundleName</key>
  <string>pld-source-warm</string>
  <key>CFBundleInfoDictionaryVersion</key>
  <string>6.0</string>
</dict>
</plist>
]=])
  target_link_options(pld-source-warm PRIVATE "LINKER:-sectcreate,__TEXT,__info_plist,${_pld_warm_plist}")
  set_target_properties(pld-source-warm PROPERTIES LINK_DEPENDS "${_pld_warm_plist}")
  add_custom_command(TARGET pld-source-warm POST_BUILD
    COMMAND codesign --force --sign - --identifier org.palladion.source-warm "$<TARGET_FILE:pld-source-warm>" VERBATIM)
endif()
add_executable(pld-source-spare tests/spare_room.cpp)
target_link_libraries(pld-source-spare PRIVATE pld_package_source pld_loop_engine pld_loop_outputs
  pld_loop_sinks pld_overlay2d pld_view3d pld_perf_w3d)
add_executable(pld-source-cut tests/cut.cpp)
target_link_libraries(pld-source-cut PRIVATE pld_package_source pld_loop_engine pld_loop_outputs pld_loop_sinks pld_ir_build pld_coverage2d_cpu)
add_executable(pld-source-legacy tests/legacy.cpp tests/driver_memory.cpp)
target_link_libraries(pld-source-legacy PRIVATE pld_render_delegate pld_media ${CMAKE_DL_LIBS})
# driver_memory.cpp stands in front of two loader entry points, also for a shared library's calls.
set_target_properties(pld-first-3d pld-source-2d pld-source-legacy PROPERTIES ENABLE_EXPORTS ON)
foreach(target pld-first-3d pld-source-2d pld-source-runs pld-source-fade pld-source-spare pld-source-cut pld-source-warm pld-source-pipelines pld-source-legacy pld-loop-closedform)
  target_compile_options(${target} PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
  set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endforeach()
# What the frame loop records for scenes that mix the engine's things, on the GPU layer's trace devices (tests/mixes/check.py).
add_executable(pld-mixes EXCLUDE_FROM_ALL tests/mixes/mixes.cpp)
target_link_libraries(pld-mixes PRIVATE pld_package_source pld_exprnodes pld_loop_engine pld_loop_outputs pld_loop_fused_outputs pld_loop_sinks
  pld_coverage2d_node pld_view3d pld_gpu_trace pld_daemon_build)
target_compile_options(pld-mixes PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
set_target_properties(pld-mixes PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# Once more with no GPU, for what the layer refuses to push.
pld_pushes_test(pld_materials)
pld_pushes_test(pld_lines)
