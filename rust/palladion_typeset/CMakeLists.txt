# rust/palladion_typeset/ — owner K3 (C1 FD13, contract Y6). The crate builds as a
# static library through Cargo (pld_rust_staticlib); C++ links it through
# include/palladion_typeset.h. NATIVE_LIBS lists what `cargo rustc -- --print
# native-static-libs` reports beyond what the C++ link already brings.
if(APPLE)
  set(_native "")
else()
  set(_native pthread dl m)
endif()
pld_rust_staticlib(pld_typeset
  MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml"
  CRATE palladion_typeset
  INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/include"
  NATIVE_LIBS ${_native})

# The C interface from C++, in every build (the sanitize build runs it under ASan).
pld_test(pld_typeset_c_test SOURCES tests/link_test.cpp DEPS pld_typeset)

# The crate's own tests (tests/typeset.rs and unit tests), release build only: built
# with the library so that ctest only runs them.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  set(_cargo_env "CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/cargo")
  if(EXISTS "${PALLADION_SCCACHE}" AND NOT DEFINED ENV{PALLADION_NO_SCCACHE})
    list(APPEND _cargo_env "RUSTC_WRAPPER=${PALLADION_SCCACHE}" ${_pld_sccache_env})
  endif()
  set(_cargo_test "${PALLADION_CARGO}" test --quiet --locked --release
      --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml")
  add_custom_target(pld_typeset_rust_tests ALL
    COMMAND ${CMAKE_COMMAND} -E env ${_cargo_env} ${_cargo_test} --no-run
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "cargo test --no-run palladion_typeset"
    VERBATIM)
  add_dependencies(pld_typeset_rust_tests pld_typeset_cargo)
  # The layout scorers' bookkeeping and the holdout's draw (layout/score_manim.py,
  # layout/score_lualatex.py, layout/draw_manim.py) on synthetic references.
  add_test(NAME pld_typeset_score_manim_tests
    COMMAND python3 -m pytest -q -p no:cacheprovider "${CMAKE_CURRENT_SOURCE_DIR}/layout/test_score_manim.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/layout/test_draw_manim.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/layout/test_score_lualatex.py"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME pld_typeset_rust_tests
    COMMAND ${CMAKE_COMMAND} -E env ${_cargo_env} ${_cargo_test}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
