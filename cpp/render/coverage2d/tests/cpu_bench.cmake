# Only cpu_stage.sh installs these inputs. They are ordinary sources,
# never generated outputs: neither a build nor a clean writes to them.
set(_cpux "${CMAKE_BINARY_DIR}/n5-cpux-b083dec1b")
if(EXISTS "${_cpux}/cpux/src/closed.cpp")
  find_package(blake3 CONFIG REQUIRED)
  add_library(n5-closed OBJECT EXCLUDE_FROM_ALL "${_cpux}/cpux/src/closed.cpp"
    "${_cpux}/cpux/src/flat.cpp" "${_cpux}/cpux/src/lanes.cpp")
  target_compile_definitions(n5-closed PRIVATE CPUX_NS=closed)
  target_link_libraries(n5-closed PRIVATE pld_perf_pdl)
  add_executable(pld-n5-cpu-bench EXCLUDE_FROM_ALL tests/cpu_bench.cpp
    "${_cpux}/cpux/src/cpux.cpp" "${_cpux}/cpux/src/flat.cpp"
    "${_cpux}/cpux/src/lanes.cpp" "${_cpux}/cpu/src/pool.cpp")
  target_include_directories(n5-closed PUBLIC
    "${_cpux}/cpux/include" "${_cpux}/cpu/include" "${_cpux}/g2/src" "${_cpux}/common/include")
  target_link_libraries(pld-n5-cpu-bench PRIVATE n5-closed pld_coverage2d_cpu pld_perf_pdl BLAKE3::blake3)
  set_target_properties(pld-n5-cpu-bench PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()
