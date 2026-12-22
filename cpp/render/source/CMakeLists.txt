# The residency interface exports the loop headers without the engine.
pld_library(pld_package_source SOURCES src/package.cpp src/setup.cpp src/meshes.cpp
  PUBLIC_DEPS pld_loop_residency pld_scene pld_render_context pld_motion_composite pld_exprnodes
  DEPS pld_overlay2d pld_coverage2d_frame pld_coverage2d_node pld_view3d_raster_outputs pld_view3d pld_loop_outputs pld_loop_fused_outputs)

pld_test(pld_package_source_test SOURCES tests/package_test.cpp
  DEPS pld_package_source pld_exprnodes pld_ir_build pld_overlay2d pld_coverage2d_frame pld_coverage2d_node pld_view3d pld_gpu_trace pld_loop_engine pld_loop_outputs pld_loop_sinks)
target_include_directories(pld_package_source_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
add_test(NAME pld_classroom_rate_report_test COMMAND "${Python3_EXECUTABLE}" -m unittest discover
  -s "${CMAKE_CURRENT_SOURCE_DIR}/tests" -p "test_*.py")

# Explicit test programs: only the legacy process links the old renderer.
find_package(Vulkan REQUIRED)  # driver_memory.cpp counts calls to it
add_executable(pld-first-3d tests/first_3d.cpp tests/driver_memory.cpp)
target_link_libraries(pld-first-3d PRIVATE pld_package_source pld_exprnodes pld_loop_engine pld_loop_outputs pld_loop_fused_outputs
  pld_loop_sinks pld_view3d pld_gpu_trace pld_motion_reference pld_loop_present_shaders Vulkan::Vulkan ${CMAKE_DL_LIBS})
add_executable(pld-source-2d tests/video_2d.cpp tests/driver_memory.cpp)
target_link_libraries(pld-source-2d PRIVATE pld_package_source pld_exprnodes pld_loop_engine pld_loop_outputs pld_loop_fused_outputs
  pld_loop_sinks pld_overlay2d pld_coverage2d_node pld_view3d Vulkan::Vulkan ${CMAKE_DL_LIBS})
# cpp/media comes later, and has an encoder for the loop on Linux only.
target_link_libraries(pld-source-2d PRIVATE $<TARGET_NAME_IF_EXISTS:pld_loop_encoder>)
target_compile_definitions(pld-source-2d PRIVATE $<$<TARGET_EXISTS:pld_loop_encoder>:PLD_LOOP_ENCODER>)
add_executable(pld-source-runs tests/runs.cpp)
target_link_libraries(pld-source-runs PRIVATE pld_package_source pld_exprnodes pld_loop_engine pld_loop_outputs pld_loop_fused_outputs
  pld_loop_sinks pld_overlay2d pld_view3d)
add_executable(pld-source-spare tests/spare_room.cpp)
target_link_libraries(pld-source-spare PRIVATE pld_package_source pld_loop_engine pld_loop_outputs
  pld_loop_sinks pld_overlay2d pld_view3d pld_perf_w3d)
add_executable(pld-source-legacy tests/legacy.cpp tests/driver_memory.cpp)
target_link_libraries(pld-source-legacy PRIVATE pld_render_delegate pld_media ${CMAKE_DL_LIBS})
# driver_memory.cpp stands in front of two loader entry points, also for a shared library's calls.
set_target_properties(pld-first-3d pld-source-2d pld-source-legacy PROPERTIES ENABLE_EXPORTS ON)
foreach(target pld-first-3d pld-source-2d pld-source-runs pld-source-spare pld-source-legacy)
  target_compile_options(${target} PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
  set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endforeach()
