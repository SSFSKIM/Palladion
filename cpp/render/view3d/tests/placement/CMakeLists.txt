set(v "${PROJECT_SOURCE_DIR}/cpp/render/view3d")
set(s "${PROJECT_SOURCE_DIR}/shaders/view3d")
set(g "${CMAKE_CURRENT_BINARY_DIR}/placement")
set(modules "")
foreach(name raw_opaque raw_build raw_granted raw_static post_build solved_opaque solved_build
             adapt_opaque adapt_build adapt_granted adapt_static split_build split_granted split_static
             sparse_build sparse_granted sparse_static
             lane_opaque lane_build lane_shallow lane_tail_32 lane_tail_128 lane_tail_512 lane_tail_4096)
  list(APPEND modules "${g}/${name}.slang")
endforeach()
file(GLOB base "${s}/*.slang" "${s}/../tier1/*.slang")
add_custom_command(OUTPUT ${modules} "${g}/producer.cpp" "${g}/fixture.cpp"
  COMMAND "${PLD_PYTHON}" -B "${s}/placement/generate.py" "${v}" "${g}"
  DEPENDS "${v}/tests/pixels.cpp" "${v}/src/view.cpp" "${s}/bind.py" ${base}
          "${s}/../common/palladion/msaa.slang" "${s}/placement/generate.py"
          "${s}/placement/probe.slang" "${s}/placement/adaptive.slang" VERBATIM)
pld_gpu_shader_library(pld_placement_shaders NAMESPACE palladion::render::view3d::probe SOURCES ${modules})
add_executable(pld-placement "${g}/producer.cpp" "${g}/fixture.cpp")
target_include_directories(pld-placement PRIVATE "${v}/tests/placement" "${v}/include" "${v}/src" "${v}/tests")
target_link_libraries(pld-placement PRIVATE pld_motion_composite pld_view3d_prepare pld_view3d_mesh
  pld_view3d_shaders pld_placement_shaders pld_view3d_control_shaders pld_motion_reference pld_gpu_testkit
  pld_gpu_trace pld_perf_w3d pld_render_frame_testing GTest::gtest_main pld_gpu_test_guard)
set_target_properties(pld-placement PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Independent numerical control, not linked into any renderer.
find_package(OpenColorIO CONFIG REQUIRED)
add_executable(pld-foil-area "${v}/tests/placement/area.cpp")
target_link_libraries(pld-foil-area PRIVATE OpenColorIO::OpenColorIO GTest::gtest_main)
set_target_properties(pld-foil-area PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
