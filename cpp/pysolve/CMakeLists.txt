# The build's timing solve inside the SDK's process (edit-preview): the Python extension `_palladion_solve`, which
# python/palladion/timeline/solve.py asks when this build has one. Without it the SDK runs `pld-ir solve`, the same code.
# It holds no canonical hash: that is flatbuffers' reflection, whose library on Linux is not built for a shared object.
# A sanitized extension cannot be loaded by an uninstrumented Python.
if(NOT PALLADION_SANITIZE AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")
  find_package(Python3 REQUIRED COMPONENTS Interpreter Development.Module)
  Python3_add_library(palladion_solve MODULE WITH_SOABI src/module.cpp)
  target_compile_options(palladion_solve PRIVATE -Wall -Wextra)
  target_link_libraries(palladion_solve PRIVATE pld_eval)
  set_target_properties(palladion_solve PROPERTIES
    OUTPUT_NAME _palladion_solve LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/python")
endif()
