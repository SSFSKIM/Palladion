# The residency interface exports the loop headers without the engine.
pld_library(pld_package_source SOURCES src/package.cpp
  PUBLIC_DEPS pld_loop_residency pld_scene pld_render_context
  DEPS pld_motion_composite pld_view3d)

pld_test(pld_package_source_test SOURCES tests/package_test.cpp
  DEPS pld_package_source pld_ir_build pld_view3d pld_gpu_trace pld_loop_outputs)
target_include_directories(pld_package_source_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
add_test(NAME pld_classroom_rate_report_test COMMAND "${Python3_EXECUTABLE}" -m unittest discover
  -s "${CMAKE_CURRENT_SOURCE_DIR}/tests" -p test_rate.py)

# Explicit test programs: only the legacy process links the old renderer.
add_executable(pld-first-3d tests/first_3d.cpp)
target_link_libraries(pld-first-3d PRIVATE pld_package_source pld_loop_engine pld_loop_outputs
  pld_loop_sinks pld_view3d pld_gpu_trace pld_motion_reference pld_loop_present_shaders)
add_executable(pld-source-legacy tests/legacy.cpp tests/driver_memory.cpp)
target_link_libraries(pld-source-legacy PRIVATE pld_render_delegate pld_media ${CMAKE_DL_LIBS})
# driver_memory.cpp stands in front of two loader entry points, also for a shared library's calls.
set_target_properties(pld-source-legacy PROPERTIES ENABLE_EXPORTS ON)
foreach(target pld-first-3d pld-source-legacy)
  target_compile_options(${target} PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
  set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endforeach()
