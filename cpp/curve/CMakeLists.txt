# cpp/curve/ — owner K5 (C1 FD2): paths, flattening and stroke expansion, which Tier 0's strip
# builder, K9 and C2 use. Compiled without contraction (root I3, cmake/Palladion.cmake): its
# segments feed strip buffers that must be bit-identical across hosts.
pld_library(pld_curve SOURCES src/path.cpp src/flatten.cpp src/stroke.cpp
  src/spline.cpp src/trim.cpp src/dash.cpp src/shape_key.cpp src/morph.cpp src/warp.cpp)
pld_test(pld_curve_test SOURCES tests/path_test.cpp tests/flatten_test.cpp tests/stroke_test.cpp
  tests/paths_test.cpp tests/parity_test.cpp tests/morph_test.cpp tests/warp_test.cpp
  tests/shape_ops_test.cpp tests/numbers_test.cpp DEPS pld_curve)
# C3 V2's goldens of the pinned Manim, and C2's boolean results.
pld_source_paths(tests/parity_test.cpp PALLADION_PARITY_GOLDENS=${CMAKE_SOURCE_DIR}/tests/parity/goldens)
pld_source_paths(tests/morph_test.cpp PALLADION_PARITY_GOLDENS=${CMAKE_SOURCE_DIR}/tests/parity/goldens)
pld_source_paths(tests/warp_test.cpp PALLADION_PARITY_GOLDENS=${CMAKE_SOURCE_DIR}/tests/parity/goldens)
pld_source_paths(tests/shape_ops_test.cpp
  PALLADION_SHAPE_RESULTS=${CMAKE_SOURCE_DIR}/rust/palladion_vector/tests/fixtures/results.tsv)
