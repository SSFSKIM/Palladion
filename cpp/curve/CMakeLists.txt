# cpp/curve/ — owner K5 (C1 FD2): paths, flattening and stroke expansion, which Tier 0's strip
# builder, K9 and C2 use. Compiled without contraction (root I3, cmake/Palladion.cmake): its
# segments feed strip buffers that must be bit-identical across hosts.
pld_library(pld_curve SOURCES src/path.cpp src/flatten.cpp src/stroke.cpp)
pld_test(pld_curve_test SOURCES tests/path_test.cpp tests/flatten_test.cpp tests/stroke_test.cpp DEPS pld_curve)
