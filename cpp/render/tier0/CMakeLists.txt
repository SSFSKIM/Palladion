# cpp/render/tier0/ — owner K5 (C1 FD2): Tier 0, the 2D overlay rasterizer of FD9. The sample
# pattern, the strip builder and the CPU mirror of the resolve; the GPU resolve joins in M2.
# Compiled without contraction (root I3): strip buffers are compared bit for bit across hosts.
pld_library(pld_render_tier0
  SOURCES src/pattern.cpp src/thread_pool.cpp src/coverage.cpp src/strips.cpp src/resolve.cpp
  PUBLIC_DEPS pld_curve)
pld_test(pld_render_tier0_test
  SOURCES tests/pattern_test.cpp tests/strips_test.cpp tests/determinism_test.cpp tests/thread_pool_test.cpp
  DEPS pld_render_tier0)
