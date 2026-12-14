# CPU preparation, device residency and recording are separate ownership boundaries.
pld_library(pld_view3d_mesh SOURCES src/mesh.cpp PUBLIC_DEPS pld_gpu pld_ir DEPS pld_eval)
pld_test(pld_view3d_mesh_test SOURCES tests/mesh_test.cpp DEPS pld_view3d_mesh pld_gpu_trace)
