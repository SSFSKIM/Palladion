# shaders/formula/: a formula's arithmetic in binary32, one text for the processor and for kernels (C12 N1). C++ takes it
# by linking pld_formula; a kernel by naming this directory in its library's INCLUDES, with
# AS_WRITTEN: its error terms are differences that an optimizer would take for 0.
add_library(pld_formula INTERFACE)
target_include_directories(pld_formula INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")

# Test-only: every function at a kernel's hands, and what each costs (cpp/gpu/tests/formula_gpu_test.cpp).
pld_gpu_shader_library(pld_formula_check_shaders NAMESPACE palladion::formula::check AS_WRITTEN SOURCES formula_check.slang INCLUDES .)
