# cpp/graph/ — C12 N3 (plan docs/doperpowers/plans/2026-12-11-p1-c12-n3-frame-graph.md): the logical product graph
# (contract NX6's logical half: kinds, types, the checks T1 to T12, the node hash), the frame key, product key and render
# epoch (NX2), and the registry with resolution into ClassPreset (NX8). Beside cpp/rhi and cpp/render, linking neither;
# one test links pld_rhi_preset read-only as the oracle for the built-in presets (the plan's D12). cpp/graph/kernel/ is
# N6's.
set(_pld_graph_prefix_map "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")  # the repository is public

pld_library(pld_graph
  SOURCES src/types.cpp src/registry.cpp src/preset.cpp src/graph.cpp src/key.cpp src/today.cpp
          src/exec.cpp src/forms.cpp src/plan.cpp src/instance.cpp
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

# The tripwire between the two registries (D12): the built-in presets' names and settings against cpp/rhi's, and the
# present path's preset keys as cpp/rhi resolves them.
pld_graph_test(pld_graph_builtin_presets_test SOURCES tests/builtin_presets_test.cpp DEPS pld_graph pld_rhi_preset)

