# perf/tools/w3d/ — owner K6 (C1 FD2): W-3d, S3's Wave-0 3D workload, regenerated as FrameSnapshots
# (palladion/perf/w3d.h), and `pld-w3d`, its timed replay through the production frame pipeline
# (FD16's rows; ci/jobs.d/k6.toml's `w3d-replay`).
pld_library(pld_perf_w3d SOURCES src/w3d.cpp DEPS pld_typeset PUBLIC_DEPS pld_ir)
pld_test(pld_perf_w3d_test SOURCES tests/w3d_test.cpp DEPS pld_perf_w3d)
# Under the backend's validation, as cpp/render/frame's GPU tests run (its CMakeLists.txt says why
# shader validation inlines every call); run by K0's gpu-smoke (`ctest -L gpu`).
pld_test(pld_perf_w3d_gpu_test SOURCES tests/w3d_gpu_test.cpp DEPS pld_perf_w3d pld_render_frame_testing LABELS gpu)
if(APPLE)
  set_tests_properties(pld_perf_w3d_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_SHADER_VALIDATION_GPUOPT_FORCE_INLINE=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
else()
  set_tests_properties(pld_perf_w3d_gpu_test PROPERTIES ENVIRONMENT "VK_ADD_LAYER_PATH=${PALLADION_ENV_VK_ADD_LAYER_PATH}")
endif()

add_executable(pld-w3d tools/pld_w3d.cpp)
target_compile_options(pld-w3d PRIVATE -Wall -Wextra)
target_link_libraries(pld-w3d PRIVATE pld_perf_w3d pld_render_frame_testing pld_closedform_k6 pld_closedform_s3 pld_reference)
set_target_properties(pld-w3d PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
