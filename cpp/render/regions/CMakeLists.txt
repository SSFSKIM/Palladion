pld_library(pld_regions SOURCES src/regions.cpp PUBLIC_DEPS pld_scene)
pld_test(pld_regions_test SOURCES tests/regions_test.cpp DEPS pld_regions)
