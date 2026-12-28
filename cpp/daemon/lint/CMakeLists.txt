# cpp/daemon/lint/ — owner C8 (C1's K9 before it): lint, a scene's settled frames, and the layout
# dump palladion.layout/1, all over the evaluated scene.
# What is asked of a finished video's frames, without the evaluator: the client asks it (cpp/daemon/cli).
pld_library(pld_daemon_alone SOURCES src/alone.cpp)
pld_library(pld_daemon_lint SOURCES src/lint.cpp src/ink.cpp src/jump.cpp src/dump.cpp src/moments.cpp src/motion.cpp src/storyboard.cpp src/claims.cpp src/solids.cpp src/through.cpp src/whose.cpp PUBLIC_DEPS pld_eval pld_ir)
pld_test(pld_daemon_lint_test SOURCES tests/lint_test.cpp tests/jump_test.cpp tests/storyboard_test.cpp tests/motion_test.cpp tests/through_test.cpp tests/alone_test.cpp DEPS pld_daemon_lint pld_daemon_alone pld_ir_build)
target_include_directories(pld_daemon_lint_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")

# G5's converter: a frame's evaluated 2D overlay as PDL for K4's exact-area reference
# (overlay_pdl.h). It links the evaluator and cpp/curve's stroker, and nothing under cpp/render/:
# what it hands the reference must not come from the code the reference judges.
pld_library(pld_daemon_overlay_pdl SOURCES src/overlay_pdl.cpp DEPS pld_curve PUBLIC_DEPS pld_ir)
add_executable(pld-overlay-pdl tools/pld_overlay_pdl.cpp)
target_compile_options(pld-overlay-pdl PRIVATE -Wall -Wextra)
target_link_libraries(pld-overlay-pdl PRIVATE pld_daemon_overlay_pdl pld_eval)
set_target_properties(pld-overlay-pdl PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# Hand-built snapshots against hand-computed PDL, read back and rendered by K4's harness.
pld_test(pld_daemon_overlay_pdl_test SOURCES tests/overlay_pdl_test.cpp DEPS pld_daemon_overlay_pdl pld_reference)
