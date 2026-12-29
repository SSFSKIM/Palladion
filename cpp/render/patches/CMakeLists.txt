# cpp/render/patches/ — triangles by the picture (C12): how finely a surface given as a formula is cut for a camera, and
# the patches that a frame's description names. The card's half is shaders/exprnodes/patches.slang.
pld_library(pld_patches SOURCES src/chooser.cpp src/grid.cpp PUBLIC_DEPS pld_eval pld_scene)

pld_test(pld_patches_test SOURCES tests/chooser_test.cpp tests/grid_test.cpp tests/held_test.cpp DEPS pld_patches pld_eval_testing pld_ir_build)
target_include_directories(pld_patches_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/src" "${CMAKE_SOURCE_DIR}/cpp/eval/tests")  # its scenes' kit
# What the card makes of them (engine.expr_patches, cpp/render/exprnodes) against the same on the processor.
pld_test(pld_patches_gpu_test SOURCES tests/patches_gpu_test.cpp
  DEPS pld_patches pld_eval_testing pld_exprnodes pld_exprnodes_shaders pld_motion_composite pld_gpu_testkit LABELS gpu)
target_include_directories(pld_patches_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render")
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_patches_gpu_test PROPERTIES ENVIRONMENT "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
