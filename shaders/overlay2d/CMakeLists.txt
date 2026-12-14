# shaders/overlay2d/ — C12 N4's 2D nodes (the plan 2026-12-14-p1-c12-n4-2d-nodes.md, D5): Tier 0's resolve
# generated from shaders/tier0 (the untouched oracle) as two modules of the GPU layer. Compiled WITHOUT
# NO_CONTRACT, exactly as today's are: identity with today's Y5 needs today's contraction, so these modules lack
# the noContract mark and no fused form can be registered over them (D14).
set(_old "${CMAKE_SOURCE_DIR}/shaders/tier0")
set(_sources "${_old}/tier0_resolve_common.slang" "${_old}/tier0_resolve.slang" "${_old}/tier0_resolve_entity.slang"
             "${_old}/half.slang")
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_command(
  OUTPUT "${_gen}/overlay2d_resolve.slang" "${_gen}/overlay2d_resolve_ids.slang" "${_gen}/overlay2d_common.slang"
         "${_gen}/half.slang"
  COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/bind.py" "${_old}" "${_gen}"
  DEPENDS ${_sources} bind.py VERBATIM)
pld_gpu_shader_library(pld_overlay2d_shaders NAMESPACE palladion::render::overlay2d::shaders
  SOURCES "${_gen}/overlay2d_resolve.slang" "${_gen}/overlay2d_resolve_ids.slang")

# The harness's negative controls (test-only; never linked by a production target): one bounded perturbation each.
set(_controls "")
foreach(p colour bs ids ids0)
  set(_dir "${CMAKE_CURRENT_BINARY_DIR}/controls/${p}")
  add_custom_command(
    OUTPUT "${_dir}/overlay2d_${p}_resolve.slang" "${_dir}/overlay2d_${p}_resolve_ids.slang"
    COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/bind.py" "${_old}" "${_dir}" --perturb ${p}
    DEPENDS ${_sources} bind.py VERBATIM)
  list(APPEND _controls "${_dir}/overlay2d_${p}_resolve.slang" "${_dir}/overlay2d_${p}_resolve_ids.slang")
endforeach()
# ids0 stores no zero id, which only the poison test's ordered prefill of the ids texture (overlay2d_prefill_ids)
# can show. overlay2d_frame_encode is the frame-level harness's engine.encode fixture (codes and display-linear words).
pld_gpu_shader_library(pld_overlay2d_control_shaders NAMESPACE palladion::render::overlay2d::controls
  SOURCES ${_controls} "${CMAKE_CURRENT_SOURCE_DIR}/overlay2d_prefill_ids.slang"
          "${CMAKE_CURRENT_SOURCE_DIR}/overlay2d_frame_encode.slang")
