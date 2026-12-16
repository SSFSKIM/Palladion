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
# The model explores every world to its unit bound (a million transitions each): under ASan that took 1674 s on
# palladion-cpu at b8916f4ca, close to the sanitize build's 1800 s default, and the ring worlds since add three more.
if(PALLADION_SANITIZE)
  set_tests_properties(pld_loop_model_test PROPERTIES TIMEOUT 3600)
endif()
target_compile_options(pld_loop_model_test PRIVATE ${_pld_loop_prefix_map})

# The production driver (engine.h): the core on threads against the layer and N3's instances.
find_package(Threads REQUIRED)
pld_library(pld_loop_engine SOURCES src/engine.cpp PUBLIC_DEPS pld_loop pld_graph pld_gpu Threads::Threads)
target_compile_options(pld_loop_engine PRIVATE ${_pld_loop_prefix_map})

# The same core end to end on the trace device with N3's stand-in kinds (M1's trace-device runs): the concurrency tests
# the thread-sanitize job runs.
pld_test(pld_loop_trace_test SOURCES tests/trace_test.cpp
  DEPS pld_loop_engine pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)
target_include_directories(pld_loop_trace_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/graph/tests")
target_compile_options(pld_loop_trace_test PRIVATE ${_pld_loop_prefix_map})
set_tests_properties(pld_loop_trace_test PROPERTIES TIMEOUT 300)

# The resident store's client interface (the plan's "Residency and opened packages"): a header only, so that a producer
# (view3d's mesh residency) includes it without linking the loop. It links only the layer, the graph and the IR.
add_library(pld_loop_residency INTERFACE)
target_include_directories(pld_loop_residency INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(pld_loop_residency INTERFACE pld_gpu pld_graph pld_ir)
pld_test(pld_loop_residency_test SOURCES tests/residency_test.cpp DEPS pld_loop_residency)
