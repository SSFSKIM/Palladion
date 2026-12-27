# X1/X2. The reference raster and tests borrow Tier 0's CPU display-list
# adapter, pattern, fixed arithmetic and worker pool. No RHI or GPU target.
pld_library(pld_coverage2d
  SOURCES src/oracle.cpp src/paint.cpp src/paint_tiles.cpp src/rest.cpp src/form_read.cpp src/edge_read.cpp src/image.cpp src/record.cpp src/groups.cpp src/transfer.cpp src/encode.cpp src/layer_read.cpp src/moving.cpp
  PUBLIC_DEPS pld_render_tier0 pld_scene)
pld_test(pld_coverage2d_test
  SOURCES tests/oracle_test.cpp tests/paint_test.cpp tests/groups_test.cpp tests/transfer_test.cpp tests/encode_test.cpp tests/moving_test.cpp
  DEPS pld_coverage2d)
find_package(blake3 CONFIG REQUIRED)
add_executable(pld-n5-oracle tests/render.cpp)
target_link_libraries(pld-n5-oracle PRIVATE pld_coverage2d pld_perf_pdl BLAKE3::blake3)
set_target_properties(pld-n5-oracle PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
include(cpu.cmake)
include(bin.cmake)
