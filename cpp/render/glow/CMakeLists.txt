# cpp/render/glow/ — owner C5 (3D light): what gives off light lights the scene.
add_library(pld_glow_layout INTERFACE)
target_include_directories(pld_glow_layout INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(pld_glow_layout INTERFACE pld_cells_layout)
# The same cells on the processor, which the kernels are held to.
pld_library(pld_glow_testing SOURCES testing/cells.cpp PUBLIC_DEPS pld_glow_layout DEPS pld_ir)
target_include_directories(pld_glow_testing PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/testing" PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/src")
pld_test(pld_glow_test SOURCES tests/cells_test.cpp DEPS pld_glow_testing pld_ir)
