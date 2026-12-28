# Expression nodes in C++ (edit-preview): the Python extension `_palladion_expr`, which python/palladion/expr takes its
# node class from when this build has one. The SDK runs without it, on its own Python class, and builds the same graphs.
# A sanitized extension cannot be loaded by an uninstrumented Python.
if(NOT PALLADION_SANITIZE AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")
  find_package(Python3 REQUIRED COMPONENTS Interpreter Development.Module)
  Python3_add_library(palladion_expr MODULE WITH_SOABI src/module.cpp)
  set(_python "${CMAKE_SOURCE_DIR}/python/palladion/expr/_nodes.py")  # the same in Python: one changes with the other
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_python}")
  file(SHA256 "${_python}" _made_beside)
  target_compile_definitions(palladion_expr PRIVATE "PALLADION_MADE_BESIDE=\"${_made_beside}\"")
  target_include_directories(palladion_expr PRIVATE "${CMAKE_SOURCE_DIR}/cpp/pywire/include" "${CMAKE_SOURCE_DIR}/cpp/eval/include")  # expr_record.h, trig.h
  target_compile_options(palladion_expr PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
  set_target_properties(palladion_expr PROPERTIES
    OUTPUT_NAME _palladion_expr LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/python")
endif()
