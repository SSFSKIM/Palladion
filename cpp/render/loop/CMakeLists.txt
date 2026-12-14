# cpp/render/loop/ — C12 N4's third part (the plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md): the frame
# loop and the job scheduler. Beside the present path: nothing here includes or links cpp/rhi, cpp/render/frame,
# cpp/render/delegate or the present pld_media.
set(_pld_loop_prefix_map "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")  # the repository is public

# The scheduler core (S1): a deterministic state machine with no thread, clock or lock, and the sink interface's
# contract (sink.h).
pld_library(pld_loop SOURCES src/core.cpp)
target_compile_options(pld_loop PRIVATE ${_pld_loop_prefix_map})

# The model of the layer and the sinks the core is checked against (tests/model.h): in no production library.
add_library(pld_loop_model OBJECT tests/model.cpp)
target_link_libraries(pld_loop_model PUBLIC pld_loop)
target_compile_options(pld_loop_model PRIVATE -Wall -Wextra ${_pld_loop_prefix_map})

# The model's worlds, its named cases and its mutants (M1).
pld_test(pld_loop_model_test SOURCES tests/model_test.cpp DEPS pld_loop_model)
target_compile_options(pld_loop_model_test PRIVATE ${_pld_loop_prefix_map})
