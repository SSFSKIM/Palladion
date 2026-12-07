# cpp/render/tier0/ — owner K5 (C1 FD2): Tier 0, the 2D overlay rasterizer of FD9. The sample
# pattern, the strip builder and the CPU mirror of the resolve (pld_render_tier0); a snapshot's
# overlay section as display lists (pld_render_tier0_overlay); the GPU resolve through the RHI,
# which writes Y5 (pld_render_tier0_gpu).
# Compiled without contraction (root I3): strip buffers are compared bit for bit across hosts.
pld_library(pld_render_tier0
  SOURCES src/pattern.cpp src/thread_pool.cpp src/coverage.cpp src/strips.cpp src/resolve.cpp
  PUBLIC_DEPS pld_curve)
pld_library(pld_render_tier0_overlay SOURCES src/overlay.cpp PUBLIC_DEPS pld_render_tier0 pld_ir)
pld_library(pld_render_tier0_gpu SOURCES src/gpu_resolve.cpp DEPS pld_tier0_shaders PUBLIC_DEPS pld_render_tier0 pld_rhi)
pld_test(pld_render_tier0_test
  SOURCES tests/pattern_test.cpp tests/strips_test.cpp tests/determinism_test.cpp tests/thread_pool_test.cpp
          tests/overlay_test.cpp tests/y5_contract_test.cpp tests/fragments_test.cpp
  DEPS pld_render_tier0_overlay pld_render_tier0_gpu)

# The GPU resolve against the CPU mirror on every backend this host has, under the backend's
# validation with zero errors (FD2), run by K0's gpu-smoke (`ctest -L gpu`). Without a device it
# skips, unless PALLADION_REQUIRE_GPU=1.
pld_test(pld_render_tier0_gpu_test SOURCES tests/gpu_resolve_test.cpp DEPS pld_render_tier0_gpu pld_render_tier0_overlay LABELS gpu)
if(APPLE)
  # Metal reads its validation switches when the process starts. Vulkan on macOS is KosmicKrisp,
  # the pre-flight driver, in a process of its own: it runs on Metal, and under Metal's debug layer
  # it crashes.
  set_tests_properties(pld_render_tier0_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert;PLD_TIER0_GPU_BACKENDS=metal")
  add_test(NAME pld_render_tier0_gpu_test_kosmickrisp COMMAND pld_render_tier0_gpu_test)
  set_tests_properties(pld_render_tier0_gpu_test_kosmickrisp PROPERTIES LABELS gpu ENVIRONMENT
    "VK_DRIVER_FILES=${PALLADION_ENV_PALLADION_KOSMICKRISP_ICD};VK_ADD_LAYER_PATH=${PALLADION_ENV_VK_ADD_LAYER_PATH};PLD_TIER0_GPU_BACKENDS=vulkan")
else()
  set_tests_properties(pld_render_tier0_gpu_test PROPERTIES ENVIRONMENT "VK_ADD_LAYER_PATH=${PALLADION_ENV_VK_ADD_LAYER_PATH}")
endif()
