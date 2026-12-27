# cpp/render/expr/ — owner K8 (C1 FD2, FD11, contract Y7): ExprIR on the GPU. The
# lowering table and analysis, the tape compiler, the SPIR-V and MSL kernel emitters
# (pld_render_expr_core, CPU only, no RHI), the kernels' bindings as the RHI declares
# them (pld_render_expr, which adds the RHI), and the compute pre-pass that runs either
# evaluator through the RHI (pld_render_expr_gpu).
pld_library(pld_render_expr_core
  SOURCES src/lowering.cpp src/order.cpp src/digits.cpp src/columns.cpp src/tape.cpp src/tape_cpu.cpp src/codegen.cpp src/emit_msl.cpp src/emit_slang.cpp src/emit_spirv.cpp
  PUBLIC_DEPS pld_eval)
# The walker's interface (src/codegen.h), for targets that write a kernel through it.
target_include_directories(pld_render_expr_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

pld_library(pld_render_expr SOURCES src/kernel_bindings.cpp PUBLIC_DEPS pld_render_expr_core pld_rhi)

pld_library(pld_render_expr_gpu SOURCES src/prepass.cpp PUBLIC_DEPS pld_render_expr DEPS pld_shaders_expr)

# S5's registered tolerance on K1's evaluators, for the CPU and GPU tests.
pld_library(pld_render_expr_testing SOURCES testing/check.cpp PUBLIC_DEPS pld_render_expr pld_eval_testing)
target_include_directories(pld_render_expr_testing PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/testing")

pld_test(pld_render_expr_test
  SOURCES tests/lowering_test.cpp tests/tape_test.cpp tests/emit_test.cpp
  DEPS pld_render_expr_testing)
# The emitted SPIR-V is validated with the SDK's spirv-val (PLD_SPIRV_VAL, tools/shaders).
target_compile_definitions(pld_render_expr_test PRIVATE "PLD_SPIRV_VAL=\"${PLD_SPIRV_VAL}\"")

# The GPU tests: both evaluators on this host's backends under validation. Run by
# the expr-gpu job (ci/jobs.d/k8.toml) through tests/run_gpu.sh, one process per
# backend; not a ctest, since it needs a GPU and its validation environment.
add_executable(pld_render_expr_gpu_test tests/gpu_test.cpp)
target_compile_options(pld_render_expr_gpu_test PRIVATE -Wall -Wextra)
target_link_libraries(pld_render_expr_gpu_test PRIVATE pld_render_expr_gpu pld_render_expr_testing GTest::gtest)
target_link_libraries(pld_render_expr_gpu_test PRIVATE pld_gpu_test_guard)  # load guard, crash report, end without exit handlers (#342)
pld_shader_library(pld_render_expr_test_shaders NAMESPACE palladion::render::expr::test_shaders
  SOURCES tests/expr_draw.slang)
target_link_libraries(pld_render_expr_gpu_test PRIVATE pld_render_expr_test_shaders)

# The evaluator from the preset, and its place in the preset key (no GPU).
pld_test(pld_render_expr_preset_test SOURCES tests/preset_test.cpp DEPS pld_render_expr_gpu pld_rhi_preset)

# FD16's measurements (edit latency, frame cost per 2^20 samples), run by tools/run_bench.sh.
add_executable(pld-expr-bench tools/pld_expr_bench.cpp)
target_compile_options(pld-expr-bench PRIVATE -Wall -Wextra)
target_link_libraries(pld-expr-bench PRIVATE pld_render_expr_gpu pld_eval_testing)
