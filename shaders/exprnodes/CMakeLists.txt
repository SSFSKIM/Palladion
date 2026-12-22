# shaders/exprnodes/ — C12 N4's expression nodes (the plan 2026-12-14-p1-c12-n4-2d-nodes.md, D17): the expression
# pre-pass's interpreter and seam generated from shaders/expr (the untouched oracle) as modules of the GPU layer: the
# fused module (one dispatch a chunk, production), and the separate form's interpreter and seam (the comparison arm),
# compiled as today's are: without NO_CONTRACT, since identity with today's Prepass needs today's contraction.
set(_old "${CMAKE_SOURCE_DIR}/shaders/expr")
set(_sources "${_old}/expr_interp.slang" "${_old}/expr_seam.slang")
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_command(
  OUTPUT "${_gen}/exprnodes_interp.slang" "${_gen}/exprnodes_seam.slang" "${_gen}/exprnodes_fused.slang"
  COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/bind.py" "${_old}" "${_gen}"
  DEPENDS ${_sources} bind.py VERBATIM)
pld_gpu_shader_library(pld_exprnodes_shaders NAMESPACE palladion::render::exprnodes::shaders
  SOURCES "${_gen}/exprnodes_interp.slang" "${_gen}/exprnodes_seam.slang" "${_gen}/exprnodes_fused.slang")

# The harness's negative controls (test-only; never linked by a production target): one bounded perturbation each of
# regions A, F, I and S (bind.py's --perturb).
set(_controls "")
foreach(p A F I S)
  string(TOLOWER "${p}" _l)  # a module's file stem is a lower-case C++ identifier
  set(_dir "${CMAKE_CURRENT_BINARY_DIR}/controls/${p}")
  add_custom_command(
    OUTPUT "${_dir}/exprnodes_${_l}_interp.slang" "${_dir}/exprnodes_${_l}_seam.slang" "${_dir}/exprnodes_${_l}_fused.slang"
    COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/bind.py" "${_old}" "${_dir}" --perturb ${p}
    DEPENDS ${_sources} bind.py VERBATIM)
  list(APPEND _controls "${_dir}/exprnodes_${_l}_interp.slang" "${_dir}/exprnodes_${_l}_seam.slang"
       "${_dir}/exprnodes_${_l}_fused.slang")
endforeach()
pld_gpu_shader_library(pld_exprnodes_control_shaders NAMESPACE palladion::render::exprnodes::controls
  SOURCES ${_controls})
