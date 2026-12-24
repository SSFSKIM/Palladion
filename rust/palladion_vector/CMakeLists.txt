# rust/palladion_vector/ — owner C2: shape operations on curves and SVG import. A Rust
# library, which C++ links as a part of pld_typeset (Cargo.toml says why), and the tool pld-vector.
#
# Its own cargo commands and target directory: pld_rust_staticlib keeps one crate's prebuilt state in
# build/<preset>/cargo, and a second crate there would remove palladion_typeset's files.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  find_program(PALLADION_CARGO cargo HINTS "$ENV{HOME}/.cargo/bin" REQUIRED)
  set(_cargo "${CMAKE_COMMAND}" -E env "CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/cargo-vector"
    "${PALLADION_CARGO}" test --quiet --locked --release --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml")
  add_custom_target(pld_vector ALL
    COMMAND ${_cargo} --no-run
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "cargo test --no-run palladion_vector"
    VERBATIM)
  add_test(NAME pld_vector_rust_tests COMMAND ${_cargo} WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
  # An SVG through the import, the build and the CPU's drawing of its package.
  add_test(NAME pld_vector_package_test COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/package.py"
    "${CMAKE_BINARY_DIR}/cargo-vector/release/pld-vector" $<TARGET_FILE:pld-ir> $<TARGET_FILE:pld-n5-package>)
endif()
