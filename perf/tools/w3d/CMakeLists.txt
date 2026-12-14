# perf/tools/w3d/ — owner K6 (C1 FD2): W-3d, S3's Wave-0 3D workload, regenerated as FrameSnapshots
# (palladion/perf/w3d.h), and `pld-w3d`, its timed replay through the production frame pipeline
# (FD16's rows; ci/jobs.d/k6.toml's `w3d-replay`).
pld_library(pld_perf_w3d SOURCES src/w3d.cpp DEPS pld_typeset PUBLIC_DEPS pld_ir)
pld_test(pld_perf_w3d_test SOURCES tests/w3d_test.cpp DEPS pld_perf_w3d)
# Under the backend's validation, as cpp/render/frame's GPU tests run; run by K0's gpu-smoke
# (`ctest -L gpu`).
pld_test(pld_perf_w3d_gpu_test SOURCES tests/w3d_gpu_test.cpp DEPS pld_perf_w3d pld_render_frame_testing LABELS gpu)
if(APPLE)
  set_tests_properties(pld_perf_w3d_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
else()
  set_tests_properties(pld_perf_w3d_gpu_test PROPERTIES ENVIRONMENT "VK_ADD_LAYER_PATH=${PALLADION_ENV_VK_ADD_LAYER_PATH}")
endif()

add_executable(pld-w3d tools/pld_w3d.cpp)
target_compile_options(pld-w3d PRIVATE -Wall -Wextra)
target_link_libraries(pld-w3d PRIVATE pld_perf_w3d pld_render_frame_testing pld_closedform_k6 pld_closedform_s3 pld_reference)
set_target_properties(pld-w3d PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# Without a Vulkan driver the GPU test skips, or fails under PALLADION_REQUIRE_GPU=1, naming the
# device (K6.d, issue #2); on Linux only, where its device is Vulkan's. No GPU needed: `unit` runs it.
if(NOT APPLE)
  add_test(NAME pld_perf_w3d_gpu_test_no_device
    COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE:pld_perf_w3d_gpu_test> "-DFILTER=W3dGpu.*"
            "-DEXPECT=no vulkan device (rhi::createDevice" -P ${CMAKE_SOURCE_DIR}/cpp/render/frame/tests/no_device.cmake)
endif()

add_executable(pld-upstream tools/upstream.cpp)
target_link_libraries(pld-upstream PRIVATE pld_perf_w3d pld_render_frame_testing pld_reference)
set_target_properties(pld-upstream PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Experiment only: build the CPU planner here until the N4 cut assigns the directory.
add_subdirectory("${CMAKE_SOURCE_DIR}/cpp/render/regions" "${CMAKE_BINARY_DIR}/cpp/render/regions")
# These three tests also include the renderer's private mesh header.
foreach(t pld_render_tier1 pld_render_tier1_test pld_render_tier1_half_encode pld_render_tier1_card_depth_gpu)
  target_link_libraries(${t} PRIVATE pld_regions)
endforeach()
