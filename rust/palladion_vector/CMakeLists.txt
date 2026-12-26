# rust/palladion_vector/ — owner C2: shape operations on curves and SVG import. A Rust
# library, which C++ links as a part of pld_typeset (Cargo.toml says why), and the tool pld-vector.
#
# Its own target directory: the store of built crates (cmake/rust_prebuilt.py) keeps one crate's state in a target
# directory, and a second crate in build/<preset>/cargo would remove palladion_typeset's files. inputs/ links to what
# the crate reads from outside its directory, for the store's key.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  find_program(PALLADION_CARGO cargo HINTS "$ENV{HOME}/.cargo/bin" REQUIRED)
  set(_env "")
  if(EXISTS "${PALLADION_SCCACHE}" AND NOT DEFINED ENV{PALLADION_NO_SCCACHE})
    set(_env "RUSTC_WRAPPER=${PALLADION_SCCACHE}" ${_pld_sccache_env})
  endif()
  set(_prebuilt "${CMAKE_COMMAND}" -E env ${_env} "${Python3_EXECUTABLE}" "${PALLADION_RUST_PREBUILT}")
  set(_where --crate-dir "${CMAKE_CURRENT_SOURCE_DIR}" --target-dir "${CMAKE_BINARY_DIR}/cargo-vector")
  set(_cargo --quiet --locked --release --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml")
  set(_crate ${_where} --crate-name palladion_vector --profile release --tests -- "${PALLADION_CARGO}" build ${_cargo})
  add_custom_target(pld_vector ALL
    COMMAND ${_prebuilt} build ${_crate}
    COMMAND ${_prebuilt} build-tests ${_crate}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "cargo build and test --no-run palladion_vector"
    VERBATIM)
  add_test(NAME pld_vector_rust_tests
    COMMAND ${_prebuilt} test ${_where} -- "${PALLADION_CARGO}" test ${_cargo}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
  # An SVG through the import, the build and the CPU's drawing of its package.
  add_test(NAME pld_vector_package_test COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/package.py"
    "${CMAKE_BINARY_DIR}/cargo-vector/release/pld-vector" $<TARGET_FILE:pld-ir> $<TARGET_FILE:pld-n5-package>)
endif()
