# N5, the 2D function on the GPU (C12). Contraction is off, so an output can
# be fused over these kernels.
pld_gpu_shader_library(pld_coverage2d_shaders NAMESPACE palladion::render::coverage2d::shaders NO_CONTRACT
  SOURCES coverage2d_compose.slang coverage2d_compose_paint.slang coverage2d_compose_paint_light.slang coverage2d_places.slang coverage2d_stack.slang coverage2d_looks.slang INCLUDES "${CMAKE_SOURCE_DIR}/shaders/regions")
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
