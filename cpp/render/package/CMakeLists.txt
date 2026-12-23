# cpp/render/package/ — C12 N6: a package's own shaders as nodes of a frame's graph (the plan
# docs/doperpowers/plans/2026-12-11-p1-c12-n6-package-shaders.md, M3). They were compiled when the package was built; the
# engine registers their code over its own kinds when the package opens, by the route expression surfaces take
# (cpp/render/exprnodes), and nothing here compiles any.
pld_library(pld_render_package SOURCES src/package.cpp src/node.cpp
  PUBLIC_DEPS pld_graph pld_gpu pld_scene pld_render_context pld_render_pictures)

pld_test(pld_render_package_test SOURCES tests/package_test.cpp DEPS pld_render_package pld_eval_testing pld_motion_composite)
