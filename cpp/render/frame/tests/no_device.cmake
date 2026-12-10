# A GPU test binary run where the Vulkan loader finds no driver (issue #2: the backend's error hook
# recorded a failure before SetUp's skip, so the body ran on a null device and crashed). Run with
# -DBIN=<test binary> -DFILTER=<gtest filter> -DEXPECT=<text naming the device>. Without
# PALLADION_REQUIRE_GPU the tests skip, naming the device, and the binary exits 0; with it set to 1
# they fail by name and it exits 1 (gtest's failure, not a signal) with nothing skipped.
foreach(require IN ITEMS 0 1)
  if(require)
    set(req PALLADION_REQUIRE_GPU=1)
  else()
    set(req --unset=PALLADION_REQUIRE_GPU)
  endif()
  execute_process(
    # The GPU tests' load guard (cmake/gpu_test_guard.cpp) is off: no GPU work runs here, and a busy
    # machine would otherwise refuse the binary before it reaches device creation.
    COMMAND "${CMAKE_COMMAND}" -E env --unset=VK_ADD_DRIVER_FILES --unset=PALLADION_LOAD_CEILING --unset=PALLADION_LOAD_STOP
            ${req} VK_DRIVER_FILES=/nonexistent/none.json
            VK_ICD_FILENAMES=/nonexistent/none.json PLD_FRAME_GPU_BACKENDS=vulkan "${BIN}" "--gtest_filter=${FILTER}"
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
  set(all "${out}${err}")
  if(NOT rc STREQUAL "${require}")
    message(FATAL_ERROR "PALLADION_REQUIRE_GPU=${require}: expected exit ${require} without a Vulkan driver, got '${rc}'\n${all}")
  endif()
  string(FIND "${all}" "${EXPECT}" named)
  string(FIND "${all}" "[  SKIPPED ]" skipped)
  string(FIND "${all}" "[  PASSED  ] 0 tests" none_passed)
  if(named EQUAL -1)
    message(FATAL_ERROR "PALLADION_REQUIRE_GPU=${require}: the output does not name the device looked for ('${EXPECT}')\n${all}")
  endif()
  if(require AND NOT skipped EQUAL -1)
    message(FATAL_ERROR "PALLADION_REQUIRE_GPU=1: a test skipped without a device\n${all}")
  endif()
  if(NOT require AND (skipped EQUAL -1 OR none_passed EQUAL -1))
    message(FATAL_ERROR "without PALLADION_REQUIRE_GPU: expected every test skipped and none passed\n${all}")
  endif()
endforeach()
