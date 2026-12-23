# cpp/render/tier1/ — owner K6 (C1 FD2): Tier 1's shared path (FD10) and its output, contract Y10
# (palladion/render/tier1/tier1.h), with the transparency variants abuf_px_cs (every backend) and tile
# (Metal 4 tile memory, src/tile_mtl.mm). Its GPU tests run in cpp/render/frame/, which drives it;
# tests/ holds its CPU arithmetic test and the tile pixel-rate check.
set(_tier1_sources src/tier1.cpp src/mesh_cache.cpp src/slug.cpp)
if(APPLE)
  list(APPEND _tier1_sources src/tile_mtl.mm)
  set_source_files_properties(src/tile_mtl.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
else()
  list(APPEND _tier1_sources src/tile_none.cpp)
endif()
pld_library(pld_render_tier1 SOURCES ${_tier1_sources} DEPS pld_tier1_shaders pld_scene PUBLIC_DEPS pld_render_expr_gpu pld_rhi_preset pld_rhi pld_ir)

# Tier 1's CPU arithmetic, no device: the node pool's cap at 2^32 words (src/internal.h, most_nodes).
pld_test(pld_render_tier1_test SOURCES tests/tier1_test.cpp DEPS pld_render_tier1)

# HalfEncode: the production half encodes of Tier 1 and Tier 0 over every finite float and both
# infinities against the CPU's integer encodes (C1 FD10, Rounding), reported and not gated. Labelled
# gpu, so the gate's gpu-smoke runs it on the mini and the L4; it skips outside a gate job.
pld_test(pld_render_tier1_half_encode SOURCES tests/half_encode_test.cpp DEPS pld_render_tier1 pld_render_tier0_gpu pld_tier1_shaders LABELS gpu)

# CardDepthGpu (K6.g): the production card depth on the device, bit for bit the CPU's (src/internal.h,
# card_centre_depth), so a compiler that reorders its sums fails. Labelled gpu: gpu-smoke runs it.
pld_test(pld_render_tier1_card_depth_gpu SOURCES tests/card_depth_gpu_test.cpp DEPS pld_render_tier1 pld_tier1_shaders LABELS gpu)

# The tile variant's pixel-rate shading: nothing its per-sample fragments compute is left a call
# (shaders/tier1/tier1_tile.slang, "Inlining"). The AIR step runs where the Metal toolchain is installed;
# labelled gpu so that it runs in the gate's mac GPU job, whose PALLADION_REQUIRE_METAL_TOOLCHAIN=1
# makes a missing toolchain a failure there (ci/jobs.d/k0.toml, gpu-smoke).
if(APPLE)
  add_test(NAME pld_render_tier1_tile_pixel_rate
    COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/tile_pixel_rate.py" "${CMAKE_CURRENT_SOURCE_DIR}/src/tile_mtl.mm"
            "${CMAKE_BINARY_DIR}/shaders/tier1/pld_tier1_shaders/tier1_tile.metal" "${CMAKE_CURRENT_BINARY_DIR}/tile_pixel_rate")
  set_tests_properties(pld_render_tier1_tile_pixel_rate PROPERTIES LABELS gpu)
endif()
