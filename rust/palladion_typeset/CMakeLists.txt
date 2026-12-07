# rust/palladion_typeset/ — owner K3 (C1 FD2). A stub from K0: the crate builds
# as a static library through Cargo (pld_rust_staticlib) and a C++ test links it
# through its C header. NATIVE_LIBS lists what `cargo rustc -- --print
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
pld_test(pld_typeset_link_test SOURCES tests/link_test.cpp DEPS pld_typeset)
