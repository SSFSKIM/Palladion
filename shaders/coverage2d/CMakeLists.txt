# N5, the 2D function on the GPU (C12). Contraction is off, so an output can
# be fused over these kernels.
pld_gpu_shader_library(pld_coverage2d_shaders NAMESPACE palladion::render::coverage2d::shaders NO_CONTRACT
  SOURCES coverage2d_compose.slang coverage2d_compose_paint.slang coverage2d_compose_paint_light.slang coverage2d_places.slang coverage2d_stack.slang INCLUDES "${CMAKE_SOURCE_DIR}/shaders/regions")
# A trial's bounds of what storing the overlay's pixels takes (shaders/regions/trial_store.slang), by PLD_TRIAL_STORE.
function(pld_trial_stores out)
  set(_all "")
  foreach(name ${ARGN})
    foreach(how small none)
      string(COMPARE EQUAL "${how}" none _none)
      math(EXPR _number "1 + ${_none}")
      set(_src "${CMAKE_CURRENT_BINARY_DIR}/trial/coverage2d_${name}_${how}.slang")
      file(CONFIGURE OUTPUT "${_src}" CONTENT
        "#define TRIAL_STORE ${_number}\n#include \"${CMAKE_CURRENT_SOURCE_DIR}/coverage2d_${name}.slang\"\n")
      list(APPEND _all "${_src}")
    endforeach()
  endforeach()
  set(${out} "${_all}" PARENT_SCOPE)
endfunction()
pld_trial_stores(_trial compose_paint stack)
pld_gpu_shader_library(pld_coverage2d_trial_shaders NAMESPACE palladion::render::coverage2d::trial NO_CONTRACT
  SOURCES ${_trial} INCLUDES "${CMAKE_SOURCE_DIR}/shaders/regions")
# Test-only: the check build of the counts, and the harness's controls, each
# with one bounded fault.
set(_controls "")
foreach(fault empty_skipped complex_skipped colour_step id_shifted)
  set(_src "${CMAKE_CURRENT_BINARY_DIR}/controls/coverage2d_${fault}.slang")
  string(TOUPPER "${fault}" _define)
  file(CONFIGURE OUTPUT "${_src}" CONTENT
    "#define COVERAGE2D_FAULT_${_define} 1\n#include \"${CMAKE_CURRENT_SOURCE_DIR}/coverage2d_compose.slang\"\n")
  list(APPEND _controls "${_src}")
endforeach()
pld_gpu_shader_library(pld_coverage2d_control_shaders NAMESPACE palladion::render::coverage2d::controls NO_CONTRACT
  SOURCES coverage2d_compose_found.slang coverage2d_compose_paint_found.slang coverage2d_expand.slang ${_controls}
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/regions")

include(bin.cmake)
pld_trial_stores(_trial_front fine tile batch fine_folds tile_folds batch_folds)
pld_gpu_shader_library(pld_coverage2d_trial_front_shaders NAMESPACE palladion::render::coverage2d::trial NO_CONTRACT
  SOURCES ${_trial_front} INCLUDES "${CMAKE_SOURCE_DIR}/shaders/regions")
