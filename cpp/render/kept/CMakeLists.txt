# cpp/render/kept/ — owner C12 (3D picture): light read from key instants (docs/doperpowers/ledgers/2026-12-26-3d-picture-study-16-lit-films.md).
pld_library(pld_render_kept SOURCES src/there.cpp src/node.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_view3d DEPS pld_kept_shaders pld_render_sky pld_rows pld_render_context)
# A package's frames with it or without, their pictures and what each pass costs. Run by hand (tests/film_main.cpp).
add_executable(pld-lit-film tests/film_main.cpp)
target_include_directories(pld-lit-film PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
target_link_libraries(pld-lit-film PRIVATE pld_render_kept pld_render_sky pld_render_shadows pld_sky_check_shaders pld_package_source pld_loop_engine pld_loop_outputs pld_loop_fused_outputs pld_loop_sinks
  pld_view3d_raster_outputs pld_view3d pld_loop_output_reference pld_loop_check_shaders pld_motion_composite pld_exprnodes pld_gpu_trace pld_gpu_testkit GTest::gtest pld_gpu_test_guard)
set_target_properties(pld-lit-film PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
