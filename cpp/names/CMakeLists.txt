# cpp/names/ — owner C3-names-in-space: names on things in space (docs/doperpowers/specs/2026-12-25-names-in-space.md):
# whether a place is hidden by a solid, and where each name of a shot stands, planned over the whole of it. It knows
# nothing of packages; cpp/eval's names bake asks it.
pld_library(pld_names SOURCES src/solids.cpp src/plan.cpp src/margins.cpp src/beside.cpp)
pld_test(pld_names_test SOURCES tests/solids_test.cpp tests/plan_test.cpp DEPS pld_names)
