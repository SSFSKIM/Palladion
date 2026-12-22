# rust/palladion_vector/ — owner C2: shape operations on curves (and SVG import, as it lands). Nothing
# links the static library yet; when the daemon needs this crate, palladion_typeset depends on it and
# exports it, so that no binary links two Rust static libraries.
if(APPLE)
  set(_native "")
else()
  set(_native pthread dl m)
endif()
pld_rust_staticlib(pld_vector
  MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml"
  CRATE palladion_vector
  INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}"
  NATIVE_LIBS ${_native}
  TESTS)
# Release only, as palladion_typeset's: built with the library, so that ctest only runs them.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  pld_rust_test(pld_vector_rust_tests MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml")
endif()
