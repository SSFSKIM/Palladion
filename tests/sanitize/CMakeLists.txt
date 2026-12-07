# tests/sanitize/ — owner K0. Under the `sanitize` preset: GoogleTest is compiled
# in this build (so with its sanitizer flags), a test binary that grows the same
# std::vector instantiations GoogleTest grows passes, and reading past a vector's
# size inside its capacity is still reported (container-overflow detection stays
# on for our code).
if(PALLADION_SANITIZE)
  get_target_property(_pld_gtest GTest::gtest_main ALIASED_TARGET)
  if(NOT _pld_gtest)
    message(FATAL_ERROR "sanitize: GoogleTest must be compiled in this build, not found prebuilt")
  endif()
  pld_test(pld_sanitize_test SOURCES container_test.cpp LABELS sanitize)
endif()
