# cpp/graph/ — C12 N3 (plan docs/doperpowers/plans/2026-12-11-p1-c12-n3-frame-graph.md): the logical product graph
# (contract NX6's logical half: kinds, types, the checks T1 to T12, the node hash), the frame key, product key and render
# epoch (NX2), and the registry with resolution into ClassPreset (NX8). Beside cpp/rhi and cpp/render, linking neither.
# cpp/graph/kernel/ is N6's.
set(_pld_graph_prefix_map "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")  # the repository is public

pld_library(pld_graph
  SOURCES src/types.cpp src/registry.cpp src/preset.cpp src/graph.cpp src/key.cpp src/today.cpp src/neighbours.cpp
          src/exec.cpp src/pipelines.cpp src/forms.cpp src/plan.cpp src/instance.cpp
  DEPS pld_exprnodes_layout pld_shapes_layout  # groups.h of both, which link nothing
  PUBLIC_DEPS pld_scene pld_gpu pld_ir)
target_compile_options(pld_graph PRIVATE ${_pld_graph_prefix_map})

# N3's test kinds (t.*): in no production library (the plan's D19).
add_library(pld_graph_test_kinds OBJECT tests/test_kinds.cpp)
target_link_libraries(pld_graph_test_kinds PUBLIC pld_graph)
target_compile_options(pld_graph_test_kinds PRIVATE -Wall -Wextra ${_pld_graph_prefix_map})

# N3's executable test implementations, stand-ins for today's kinds and demo graphs (tests/exec_kinds.h): for its tests
# and the tool only, over the trace device.
add_library(pld_graph_exec_kinds OBJECT tests/exec_kinds.cpp)
target_link_libraries(pld_graph_exec_kinds PUBLIC pld_graph pld_gpu_trace)
target_compile_options(pld_graph_exec_kinds PRIVATE -Wall -Wextra ${_pld_graph_prefix_map})

function(pld_graph_test name)
  pld_test(${name} ${ARGN})
  target_compile_options(${name} PRIVATE ${_pld_graph_prefix_map})
endfunction()

# The type checks, one refusing graph per rule, and insertion at stages 1, 6 and 7.
pld_graph_test(pld_graph_types_test SOURCES tests/types_test.cpp DEPS pld_graph pld_graph_test_kinds)

# Today's graph and the key: the equal classes against ir::frame_key over K4's closed-form fixtures (S3's and K6's, by
# their OBJECT libraries) and hand-built snapshots; N1's key contract run with the graph's key; goldens; identity;
# other frames.
pld_graph_test(pld_graph_key_test SOURCES tests/key_test.cpp
  DEPS pld_graph pld_graph_test_kinds pld_scene_key_contract pld_closedform_s3 pld_closedform_k6)

# Resolution by device class into ClassPreset, and the preset key.
pld_graph_test(pld_graph_preset_test SOURCES tests/preset_test.cpp DEPS pld_graph pld_graph_test_kinds)

# M2: the plan (the same cold and warm, instances as L2 says, fusion's conditions, the roots, y10.v1, the order key) and
# the instances (valid over every tuning sweep and run through the trace backend, L5's refusals, the verdict and the
# retry, stage 7, units of two frames). No device beyond the trace backend.
pld_graph_test(pld_graph_plan_test SOURCES tests/plan_test.cpp DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)
pld_graph_test(pld_graph_instance_test SOURCES tests/instance_test.cpp
  DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# A frame's light shared with the frames beside it.
pld_graph_test(pld_graph_neighbours_test SOURCES tests/neighbours_test.cpp
  DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)
# Frames of several contexts: what a node of one may read, which of equal nodes is kept, and whose data a work has.
pld_graph_test(pld_graph_context_test SOURCES tests/context_test.cpp
  DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# L8: runs of regional nodes (which chains are runs, the lagged row bands, the rectangle a record callback is handed,
# L5's rows), on the trace backend.
pld_graph_test(pld_graph_run_test SOURCES tests/run_test.cpp DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# An executable that says whether it fits a frame (Executable::fits): what is picked, taken and refused, and what a retry
# holds to.
pld_graph_test(pld_graph_fit_test SOURCES tests/fit_test.cpp DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# Recycling a shutter step's private view (Fragment::recyclable): pins for graphs that declare nothing, the declined
# reasons, the recycled order and reservation, and byte equality against the staged order on a CPU model of the passes.
pld_graph_test(pld_graph_recycle_test SOURCES tests/recycle_test.cpp DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# A component defined only where another of its form says so (Component::defined_by): the refusals, and on a CPU model
# of the passes that what is left undefined shows in no reader that tests, and in one that does not under the fill.
pld_graph_test(pld_graph_defined_test SOURCES tests/defined_test.cpp DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# A table a pass writes as it is recorded (PassTemplate::table): its rows over chunks and lists, in a fused form, a shadow
# production, a producer's unit and a retry, and what is refused.
pld_graph_test(pld_graph_table_test SOURCES tests/table_test.cpp DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# A table that is a texture with levels, and the CPU work that writes its handle as a pass opens (Fragment::late).
pld_graph_test(pld_graph_late_test SOURCES tests/late_test.cpp DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# An instance of chosen products alone (InstanceContext::only): what it makes, asks for and leaves out, and its retry.
pld_graph_test(pld_graph_only_test SOURCES tests/only_test.cpp DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# An own slot a frame has none of (Sizes::absent): each form of a work against a member that never declared the slot, what
# is refused, and a retry.
pld_graph_test(pld_graph_absent_test SOURCES tests/absent_test.cpp DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)
# A slot asked for by its name (RecordContext::use, address, handle): what it gives and what is refused.
pld_graph_test(pld_graph_slot_name_test SOURCES tests/slot_name_test.cpp DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# What lies where a slot says (Fragment::holds): who reads the slot reads that too.
pld_graph_test(pld_graph_holds_test SOURCES tests/holds_test.cpp DEPS pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# pld-graph: a graph, its plan and an instance printed; what planning costs on the CPU (the M2 report's figures). Over
# the test kinds and the stand-ins on the trace device; not a test, and in no production library.
add_executable(pld-graph tools/pld_graph.cpp)
target_compile_options(pld-graph PRIVATE -Wall -Wextra ${_pld_graph_prefix_map})
target_link_libraries(pld-graph PRIVATE pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)
set_target_properties(pld-graph PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The tool prints a graph, its plan and an instance.
add_test(NAME pld_graph_tool_test COMMAND pld-graph plan --graph 3d --steps 2 --width 64 --height 64)
set_tests_properties(pld_graph_tool_test PROPERTIES PASS_REGULAR_EXPRESSION "== instance \\(answer keep\\)")

# graph-check (M3 part 1): the test kinds with real kernels, the harness, the arms (check/CMakeLists.txt).
add_subdirectory(check)
