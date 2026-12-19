# rust/palladion_typeset/ — owner K3 (C1 FD13, contract Y6). The crate builds as a
# static library through Cargo (pld_rust_staticlib); C++ links it through
# include/palladion_typeset.h. NATIVE_LIBS lists what `cargo rustc -- --print
# native-static-libs` reports beyond what the C++ link already brings.
if(APPLE)
  set(_native "")
else()
  set(_native pthread dl m)
endif()
# Under the thread-sanitize preset, typeset_batch runs one batch at a time, on a joined thread
# of its own, with no shared pool (Cargo.toml's `sequential`): this crate is not built with
# ThreadSanitizer, which cannot see the pool hand results back and reports them as races.
set(_features "")
if(PALLADION_THREAD_SANITIZE)
  set(_features sequential)
endif()
pld_rust_staticlib(pld_typeset
  MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml"
  CRATE palladion_typeset
  INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/include"
  NATIVE_LIBS ${_native}
  FEATURES ${_features}
  TESTS)

# The C interface from C++, in every build (the sanitize build runs it under ASan).
pld_test(pld_typeset_c_test SOURCES tests/link_test.cpp DEPS pld_typeset)

# The crate's own tests (tests/*.rs and unit tests), release build only: built with
# the library (pld_rust_staticlib's TESTS), so that ctest only runs them.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  # The layout scorers' bookkeeping and the holdout's draw (layout/score_manim.py,
  # layout/score_lualatex.py, layout/draw_manim.py) on synthetic references.
  add_test(NAME pld_typeset_score_manim_tests
    COMMAND python3 -m pytest -q -p no:cacheprovider "${CMAKE_CURRENT_SOURCE_DIR}/layout/test_score_manim.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/layout/test_draw_manim.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/layout/test_score_lualatex.py"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
  pld_rust_test(pld_typeset_rust_tests MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml")
endif()
