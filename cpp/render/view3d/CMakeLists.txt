# CPU preparation, device residency and recording are separate ownership boundaries.
pld_library(pld_view3d_mesh SOURCES src/mesh.cpp PUBLIC_DEPS pld_gpu pld_ir DEPS pld_eval)
pld_test(pld_view3d_mesh_test SOURCES tests/mesh_test.cpp DEPS pld_view3d_mesh pld_gpu_trace)

pld_library(pld_view3d_prepare SOURCES src/prepare.cpp src/card.cpp ../tier1/src/slug.cpp PUBLIC_DEPS pld_scene)
target_include_directories(pld_view3d_prepare PRIVATE ../tier1/src)
pld_test(pld_view3d_prepare_test SOURCES tests/prepare_test.cpp DEPS pld_view3d_prepare pld_perf_w3d)

pld_library(pld_view3d SOURCES src/view.cpp PUBLIC_DEPS pld_motion_composite pld_view3d_prepare pld_view3d_mesh
  DEPS pld_view3d_shaders)
pld_test(pld_view3d_record_test SOURCES tests/record_test.cpp DEPS pld_view3d pld_perf_w3d pld_gpu_trace)
