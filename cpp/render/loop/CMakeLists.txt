# cpp/render/loop/ — C12 N4's third part (the plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md): the frame
# loop and the job scheduler. Beside the present path: nothing here includes or links cpp/rhi, cpp/render/frame,
# cpp/render/delegate or the present pld_media.

# The resident store's client interface (the plan's "Residency and opened packages"): a header only, so that a producer
# (view3d's mesh residency) includes it without linking the loop. It links only the layer, the graph and the IR.
add_library(pld_loop_residency INTERFACE)
target_include_directories(pld_loop_residency INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(pld_loop_residency INTERFACE pld_gpu pld_graph pld_ir)
pld_test(pld_loop_residency_test SOURCES tests/residency_test.cpp DEPS pld_loop_residency)
