# shaders/exprnodes/ — C12 N4's expression nodes (the plan 2026-12-14-p1-c12-n4-2d-nodes.md, D17): the expression
# pre-pass's interpreter and seam generated from shaders/expr as a module of the GPU layer. NO_CONTRACT, as every module
# whose numbers reach a picture (tools/shaders/CMakeLists.txt says why); the present renderer's build of the same source
# (shaders/expr) may fuse, and no test holds the two to the same bytes: each is held to the formula on the CPU.
set(_old "${CMAKE_SOURCE_DIR}/shaders/expr")
set(_sources "${_old}/expr_interp.slang" "${_old}/expr_seam.slang" "${CMAKE_CURRENT_SOURCE_DIR}/expr_folds.slang")
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_command(
  OUTPUT "${_gen}/exprnodes_fused.slang"
  COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/bind.py" "${_old}" "${_gen}"
  DEPENDS ${_sources} bind.py VERBATIM)
pld_gpu_shader_library(pld_exprnodes_shaders NAMESPACE palladion::render::exprnodes::shaders NO_CONTRACT
  SOURCES "${_gen}/exprnodes_fused.slang" patches.slang)

# The harness's negative controls (test-only; never linked by a production target): one bounded perturbation each of
# regions A, F, I and S (bind.py's --perturb).
set(_controls "")
foreach(p A F I S)
  string(TOLOWER "${p}" _l)  # a module's file stem is a lower-case C++ identifier
  set(_dir "${CMAKE_CURRENT_BINARY_DIR}/controls/${p}")
  add_custom_command(
    OUTPUT "${_dir}/exprnodes_${_l}_fused.slang"
    COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/bind.py" "${_old}" "${_dir}" --perturb ${p}
    DEPENDS ${_sources} bind.py VERBATIM)
  list(APPEND _controls "${_dir}/exprnodes_${_l}_fused.slang")
endforeach()
pld_gpu_shader_library(pld_exprnodes_control_shaders NAMESPACE palladion::render::exprnodes::controls NO_CONTRACT
  SOURCES ${_controls})
