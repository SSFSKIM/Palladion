# cpp/render/shadows/ — owner C5 (3D light): how much of each lamp arrives at what a view shows.
pld_library(pld_render_shadows SOURCES src/frame.cpp src/node.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_view3d_prepare DEPS pld_shadows_shaders pld_render_rays pld_view3d pld_render_context)
# A package's own frames: their shares beside many rays', and what each pass costs. Run by hand (tests/shares_main.cpp).
add_executable(pld-lamp-shares tests/shares_main.cpp)
target_include_directories(pld-lamp-shares PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
target_link_libraries(pld-lamp-shares PRIVATE pld_render_shadows pld_shadows_check_shaders pld_render_rays pld_view3d pld_exprnodes pld_motion_composite
  pld_package_source pld_gpu_trace pld_gpu_testkit GTest::gtest pld_gpu_test_guard)
set_target_properties(pld-lamp-shares PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(_checks pld_render_shadows pld_shadows_check_shaders pld_render_rays pld_view3d pld_exprnodes pld_motion_composite pld_gpu_trace pld_gpu_testkit)
pld_test(pld_render_shadows_test SOURCES tests/shadows_test.cpp DEPS ${_checks})
pld_test(pld_render_shadows_gpu_test SOURCES tests/shadows_gpu_test.cpp DEPS ${_checks} LABELS gpu)
foreach(test pld_render_shadows_test pld_render_shadows_gpu_test)
  target_include_directories(${test} PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
endforeach()
set_tests_properties(pld_render_shadows_gpu_test PROPERTIES TIMEOUT 600)
