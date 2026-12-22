# cpp/render/delegate/ — owner K9 (C1 FD2, FD6): the render delegate. PackageFrames evaluates a
# built package into FrameSnapshots; RenderDelegate renders a snapshot through K6's frame entry
# point reading only the snapshot, the resolved preset, resources by hash and the device. The frame
# cache by render key (frame_cache.h) is zstd, linked statically (deps.d/k9.lock).
find_package(zstd CONFIG REQUIRED)
pld_library(pld_render_delegate
  SOURCES src/delegate.cpp src/frame_cache.cpp src/frame_bound.cpp
  PUBLIC_DEPS pld_render_frame pld_eval pld_ir pld_rhi_preset pld_rhi
  DEPS zstd::libzstd_static)

pld_test(pld_render_delegate_test SOURCES tests/delegate_test.cpp tests/frame_cache_test.cpp tests/frame_bound_test.cpp
  DEPS pld_render_delegate pld_ir_build zstd::libzstd_static)
target_include_directories(pld_render_delegate_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")

# The delegate on every backend this host has, under its validation: a package built from a
# composed scene rendered twice (replay identity), a hold rendered once, derived synchronisation
# against oracle mode, 1, 2 and 3 frames in flight. Run by K0's gpu-smoke (ctest -L gpu).
# Its Tier-1 half (tier1_gpu_test): K9.b's Tier-1 elements built by the daemon's build
# (pld_daemon_build, for their text), each expression evaluator by preset, both transparency
# variants, entity ids under a scrambled node order.
pld_test(pld_render_delegate_gpu_test SOURCES tests/delegate_gpu_test.cpp tests/tier1_gpu_test.cpp tests/cache_gpu_test.cpp
  DEPS pld_render_delegate pld_ir_build pld_daemon_build pld_typeset LABELS gpu)
target_include_directories(pld_render_delegate_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
if(APPLE)
  set_tests_properties(pld_render_delegate_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert;PLD_DELEGATE_GPU_BACKENDS=metal")
else()
  set_tests_properties(pld_render_delegate_gpu_test PROPERTIES ENVIRONMENT "VK_ADD_LAYER_PATH=${PALLADION_ENV_VK_ADD_LAYER_PATH}")
endif()
