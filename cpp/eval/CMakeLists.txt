# cpp/eval/ — owner K1 (C1 FD2): ExprIR's operation table and CPU evaluators (value,
# derivative, interval, f32 bound), the plot-break helper and the build stage that
# validates expressions and binding times (FD4, FD11); scene evaluation joins at K1.d.
pld_library(pld_eval
  SOURCES src/expr_ops.cpp src/expr_graph.cpp src/expr_program.cpp src/plot.cpp src/validate.cpp
  PUBLIC_DEPS pld_ir)

# S5's 20 reference expressions and sample points, for K1's tests and K8's CPU-match test.
pld_library(pld_eval_testing SOURCES testing/reference_exprs.cpp PUBLIC_DEPS pld_eval)

pld_test(pld_eval_test
  SOURCES tests/op_table_test.cpp tests/evaluator_test.cpp tests/interval_test.cpp tests/loop_test.cpp
          tests/plot_test.cpp tests/validate_test.cpp
  DEPS pld_eval pld_eval_testing)
