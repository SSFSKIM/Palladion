# cpp/render/cells/ — owner C5 (3D light): many small things summed up in cells, as a tree made anew in a frame.
add_library(pld_cells_layout INTERFACE)
target_include_directories(pld_cells_layout INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
pld_library(pld_render_cells SOURCES src/cells.cpp PUBLIC_DEPS pld_graph pld_cells_layout DEPS pld_cells_shaders)
