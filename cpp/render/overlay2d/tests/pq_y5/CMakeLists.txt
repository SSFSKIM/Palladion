pld_gpu_shader_library(pld_pq_y5_shader NAMESPACE palladion::pq::kernels
  SOURCES "${CMAKE_CURRENT_LIST_DIR}/gather.slang")
add_executable(pld-pq-y5 "${CMAKE_CURRENT_LIST_DIR}/tests.cpp" "${CMAKE_CURRENT_LIST_DIR}/runner.cpp")
target_compile_options(pld-pq-y5 PRIVATE -Wall -Wextra -ffp-contract=off)
target_link_libraries(pld-pq-y5 PRIVATE pld_overlay2d pld_overlay2d_shaders pld_pq_y5_shader
  pld_gpu_trace pld_gpu_testkit pld_perf_pdl pld_gpu_test_guard GTest::gtest_main)
set_target_properties(pld-pq-y5 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
