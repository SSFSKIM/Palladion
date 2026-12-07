# tests/sanitize/ — owner K0. Under the `sanitize` preset: a test binary that grows
# the same std::vector instantiations GoogleTest grows passes, and reading past a
# vector's size inside its capacity is still reported (container-overflow
# detection stays on for our code).
if(PALLADION_SANITIZE)
  pld_test(pld_sanitize_test SOURCES container_test.cpp LABELS sanitize)
endif()
