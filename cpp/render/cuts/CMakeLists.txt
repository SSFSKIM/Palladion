# The faces that a cutter leaves in solids, as triangles; the CPU's alone.
pld_library(pld_cuts SOURCES src/faces.cpp src/mosaic.cpp src/in_frame.cpp DEPS pld_eval_depth PUBLIC_DEPS pld_ir pld_scene)
pld_test(pld_cuts_test SOURCES tests/faces_test.cpp tests/mosaic_test.cpp DEPS pld_cuts)
