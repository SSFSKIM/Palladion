# cpp/render/strands/ — hair, fur, grass and fibres: a body of strands, its light and its picture (C12; package.fbs Lines.strand).
pld_library(pld_strands SOURCES src/body.cpp DEPS pld_strands_shaders pld_rows PUBLIC_DEPS pld_scene pld_graph pld_gpu pld_render_context)
# Lit, picked and laid for a frame, beside the lines of a 3D view.
pld_library(pld_strands_frame SOURCES src/frame.cpp src/tiles.cpp src/shade.cpp src/around.cpp PUBLIC_DEPS pld_strands pld_view3d pld_light DEPS pld_strands_shaders pld_rows pld_render_rays)

# A body's product against its strands on the processor.
set(_made pld_strands pld_rows pld_ir_build pld_eval_testing pld_motion_composite pld_loop_residency pld_gpu_testkit)
pld_test(pld_strands_body_gpu_test SOURCES tests/body_gpu_test.cpp DEPS ${_made} LABELS gpu)
# A file's strands, and what each pass of their body takes. Run by hand (tests/body_main.cpp).
add_executable(pld-strands-body tests/body_main.cpp)
target_link_libraries(pld-strands-body PRIVATE ${_made} GTest::gtest pld_gpu_test_guard)
set_target_properties(pld-strands-body PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
foreach(test pld_strands_body_gpu_test pld-strands-body)
  target_include_directories(${test} PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
endforeach()
