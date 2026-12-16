pld_gpu_shader_library(pld_shutter_trial_shaders NAMESPACE shutter_trial SOURCES "${CMAKE_CURRENT_LIST_DIR}/scatter.slang")
add_executable(pld-shutter-trial EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/graph.cpp")
target_compile_options(pld-shutter-trial PRIVATE -Wall -Wextra -UNDEBUG)
target_include_directories(pld-shutter-trial PRIVATE "${CMAKE_SOURCE_DIR}/runtime-580aaa8a")
target_link_libraries(pld-shutter-trial PRIVATE pld_shutter_trial_shaders pld_gpu_testkit
  pld_gpu_trace GTest::gtest_main pld_gpu_test_guard)
set_target_properties(pld-shutter-trial PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
