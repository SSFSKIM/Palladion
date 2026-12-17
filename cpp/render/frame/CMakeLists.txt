# cpp/render/frame/ — owner K6 (C1 FD2): the frame entry point (palladion/render/frame/frame.h):
# Tier 0's overlay, Tier 1's 3D pass (cpp/render/tier1) and the composite of FD10, with the table of
# view transforms. Its tests cover Tier 1 as well.

# pld-ocio-views: the build step that writes OpenColorIO's GPU code for the view transforms
# (shaders/frame/CMakeLists.txt runs it). It links the lock's shared OpenColorIO and runs only at
# build time: nothing that renders links OpenColorIO, and what the views compute reaches the
# rendering executable as generated code and tables (FD6).
find_package(OpenColorIO CONFIG REQUIRED)
add_executable(pld-ocio-views tools/pld_ocio_views.cpp)
target_compile_options(pld-ocio-views PRIVATE -Wall -Wextra)
target_link_libraries(pld-ocio-views PRIVATE OpenColorIO::OpenColorIO pld_ir)

# The committed contrast table of the AgX view is what its script writes (colour/NOTICE.md).
add_test(NAME pld_render_frame_agx_contrast
  COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/colour/make_agx_contrast.py" --check)

pld_library(pld_render_frame
  SOURCES src/frame.cpp
  DEPS pld_frame_shaders
  PUBLIC_DEPS pld_render_tier1 pld_render_tier0_gpu pld_render_tier0_overlay pld_rhi_preset pld_rhi pld_ir)

# K6's closed-form fixtures, in K4.b's registry by its OBJECT-library mechanism (closedform.h).
add_library(pld_closedform_k6 OBJECT fixtures/k6.cpp)
target_compile_options(pld_closedform_k6 PRIVATE -Wall -Wextra)
target_link_libraries(pld_closedform_k6 PUBLIC pld_closedform)

# The entry point as the closed-form runner's renderer, for the GPU tests and the gate's tool.
pld_library(pld_render_frame_testing SOURCES testing/closedform_render.cpp PUBLIC_DEPS pld_render_frame pld_closedform)
target_include_directories(pld_render_frame_testing PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/testing")
pld_test(pld_render_shared_preset_test SOURCES tests/shared_preset_test.cpp DEPS pld_render_delegate)  # K2's, with C1's leave: every registered pass resolves under "shared"

pld_test(pld_render_frame_test SOURCES tests/frame_test.cpp DEPS pld_render_frame pld_frame_shaders pld_closedform_k6 pld_closedform_s3 pld_perf_w3d pld_motion_composite pld_view3d pld_gpu_trace)
target_compile_definitions(pld_render_frame_test PRIVATE PLD_FRAME_VIEWS_DEPFILE="${CMAKE_BINARY_DIR}/shaders/frame/generated/views.d"
  PLD_OCIO_VIEWS_TOOL="$<TARGET_FILE:pld-ocio-views>" PLD_FRAME_COLOUR_DIR="${CMAKE_CURRENT_SOURCE_DIR}/colour")
add_dependencies(pld_render_frame_test pld-ocio-views)

# Every closed-form fixture and the standing checks (derived synchronisation against oracle mode,
# frames in flight, pool overflow, the float64 recomputation, entity fields kept out of colour) on
# every backend this host has, under its validation with zero errors (FD2); run by K0's gpu-smoke
# (`ctest -L gpu`). Without a device it skips, naming the backend, unless PALLADION_REQUIRE_GPU=1.
pld_test(pld_render_frame_gpu_test SOURCES tests/frame_gpu_test.cpp
  DEPS pld_render_frame_testing pld_closedform_k6 pld_closedform_s3 pld_reference_ocio pld_typeset pld_tier1_shaders pld_perf_w3d LABELS gpu)
target_compile_definitions(pld_render_frame_gpu_test PRIVATE PLD_FRAME_COLOUR_DIR="${CMAKE_CURRENT_SOURCE_DIR}/colour")
if(APPLE)
  # Metal reads its validation switches when the process starts; Vulkan on macOS is KosmicKrisp in
  # a process of its own (it runs on Metal, and under Metal's debug layer it crashes).
  set_tests_properties(pld_render_frame_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert;PLD_FRAME_GPU_BACKENDS=metal")
else()
  set_tests_properties(pld_render_frame_gpu_test PROPERTIES ENVIRONMENT "VK_ADD_LAYER_PATH=${PALLADION_ENV_VK_ADD_LAYER_PATH}")
endif()

# Without a Vulkan driver the GPU test skips, or fails under PALLADION_REQUIRE_GPU=1, naming the
# device, and never crashes (K6.d, issue #2). No GPU needed, so not labelled gpu: it runs in `unit`.
add_test(NAME pld_render_frame_gpu_test_no_device
  COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE:pld_render_frame_gpu_test> "-DFILTER=*FrameGpuTest.ProfilingIsOptIn*"
          "-DEXPECT=no vulkan device (rhi::createDevice" -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/no_device.cmake)

# pld-frame-closedform: every closed-form fixture through the frame entry point on one backend,
# judged in process, frames written for the gate's cross-host comparison (ci/jobs.d/k6.toml).
add_executable(pld-frame-closedform tools/pld_frame_closedform.cpp)
target_compile_options(pld-frame-closedform PRIVATE -Wall -Wextra)
target_link_libraries(pld-frame-closedform PRIVATE pld_render_frame_testing pld_closedform_k6 pld_closedform_s3 pld_reference)
set_target_properties(pld-frame-closedform PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
