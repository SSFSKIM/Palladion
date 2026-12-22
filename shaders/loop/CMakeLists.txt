# shaders/loop/ — owner N4's frame loop (C12; the plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md, S16,
# R10): the output kinds' kernels (outputs.slang, over output_codes.slang, their one arithmetic, with
# srgb_thresholds.slang, which srgb_thresholds.py writes). Every
# kernel with contraction pinned off: the kinds' bytes equal the CPU reference's exactly on every device, so no product
# or sum may be fused (cpp/render/loop/tests/output_test.cpp asserts the module's noContract mark). forms.slang's
# rounding functions are imported from shaders/graph.
pld_gpu_shader_library(pld_loop_shaders NAMESPACE palladion::render::loop::shaders NO_CONTRACT
  SOURCES outputs.slang INCLUDES "${CMAKE_SOURCE_DIR}/shaders/graph")

# The output kinds' GPU tests' fixture kernels: a picture written from stream data, and the frame-local planes read back.
pld_gpu_shader_library(pld_loop_check_shaders NAMESPACE palladion::render::loop::check NO_CONTRACT SOURCES check.slang)

# writeFinal's arithmetic as the present path has it (its pow, contraction not pinned), for the reported comparison with
# engine.out.rgba8's threshold rule: test-only, in no graph.
pld_gpu_shader_library(pld_loop_present_shaders NAMESPACE palladion::render::loop::present SOURCES present.slang)
