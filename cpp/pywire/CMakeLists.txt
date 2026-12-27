# The compiled writer of a scene's wire (edit-preview): the Python extension `_palladion_wire`, which
# python/palladion/ir/builder.py loads from this build when it was built for the schema_fb.py beside it. The SDK
# runs without it, on flatbuffers' own Python writer, and writes the same bytes.
pld_library(pld_pywire SOURCES src/builder.cpp src/normals.cpp src/outlines.cpp src/smooth.cpp)
pld_test(pld_pywire_test SOURCES tests/builder_test.cpp tests/outlines_test.cpp tests/smooth_test.cpp DEPS pld_pywire)

# A sanitized extension cannot be loaded by an uninstrumented Python: there the core's own test covers it.
if(NOT PALLADION_SANITIZE AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")
  find_package(Python3 REQUIRED COMPONENTS Interpreter Development.Module)
  set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
  set(_schema_py "${CMAKE_SOURCE_DIR}/python/palladion/ir/schema_fb.py")
  file(MAKE_DIRECTORY "${_gen}")
  add_custom_command(
    OUTPUT "${_gen}/fields.inc"
    COMMAND "${PALLADION_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/fields.py" "${_schema_py}" "${_gen}/fields.inc"
    DEPENDS "${_schema_py}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/fields.py"
    COMMENT "wire writer: field table"
    VERBATIM)
  Python3_add_library(palladion_wire MODULE WITH_SOABI src/module.cpp "${_gen}/fields.inc")
  target_include_directories(palladion_wire PRIVATE "${_gen}")
  target_compile_options(palladion_wire PRIVATE -Wall -Wextra)
  target_link_libraries(palladion_wire PRIVATE pld_pywire pld_eval_depth)
  set_target_properties(palladion_wire PROPERTIES
    OUTPUT_NAME _palladion_wire LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/python")
endif()
