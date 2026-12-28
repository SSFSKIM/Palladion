# cpp/render/sheets/ — owner C12: the light that keeps its way through thin sheets, by rays through them.
pld_library(pld_render_sheets SOURCES src/sheets.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_ir pld_render_rays DEPS pld_view3d pld_render_met pld_sheets_shaders pld_light pld_render_context pld_exprnodes pld_rows)
# What is known of light through sheets, a few rays beside many, and beside all the light by paths.
pld_test(pld_render_sheets_gpu_test SOURCES tests/sheets_gpu_test.cpp ../clear/tests/also.cpp
  DEPS pld_render_clear pld_render_sheets pld_render_sky pld_render_shadows pld_render_traced pld_sky_check_shaders pld_clear_check_shaders pld_package_source pld_loop_engine pld_loop_outputs pld_loop_fused_outputs
  pld_loop_sinks pld_view3d_raster_outputs pld_view3d pld_ir_build pld_eval pld_gpu_testkit LABELS gpu)
target_include_directories(pld_render_sheets_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
set_tests_properties(pld_render_sheets_gpu_test PROPERTIES TIMEOUT 600)
