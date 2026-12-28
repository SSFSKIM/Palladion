# Light inside things: what a body that light wanders in keeps of it.
pld_library(pld_inside_places SOURCES src/places.cpp)
pld_test(pld_inside_places_test SOURCES tests/places_test.cpp DEPS pld_inside_places)
