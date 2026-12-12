# The layer's CPU tests: no device, no `gpu` label (they run in `unit` and `unit-sanitize`).
set(_t "${CMAKE_CURRENT_SOURCE_DIR}")

pld_test(pld_gpu_pass_graph_test SOURCES pass_graph_test.cpp DEPS pld_gpu)
target_compile_options(pld_gpu_pass_graph_test PRIVATE ${_pld_gpu_prefix_map})

pld_test(pld_gpu_derive_test SOURCES derive_test.cpp DEPS pld_gpu)
target_compile_options(pld_gpu_derive_test PRIVATE ${_pld_gpu_prefix_map})

pld_test(pld_gpu_core_test SOURCES core_test.cpp DEPS pld_gpu_trace)
target_compile_options(pld_gpu_core_test PRIVATE ${_pld_gpu_prefix_map})

# The symbolic checker: a model of what each API's dependencies mean (sync_model.*, ported from cpp/rhi's, not linked),
# judging what each lowering records over seeded random scenarios.
pld_test(pld_gpu_symcheck_test SOURCES symcheck_test.cpp sync_model.cpp DEPS pld_gpu_trace)
target_compile_options(pld_gpu_symcheck_test PRIVATE ${_pld_gpu_prefix_map})
