# cpp/render/patches/ — triangles by the picture (C12): how finely a surface given as a formula is cut for a camera, and
# the patches that a frame's description names. The card's half is shaders/exprnodes/patches.slang.
pld_library(pld_patches SOURCES src/grid.cpp PUBLIC_DEPS pld_eval pld_scene)

pld_test(pld_patches_test SOURCES tests/grid_test.cpp DEPS pld_patches pld_eval_testing)
