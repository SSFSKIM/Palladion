# Today's 2D path on the GPU layer (spike B): production's resolve and composite with only their binding replaced
# (port_shaders.py), the fused resolve-to-output, and the frame harness.
set(_port "${CMAKE_CURRENT_BINARY_DIR}/port")
set(_ported "${_port}/t0_common.slang" "${_port}/c2d_common.slang" "${_port}/c2d_funcs.slang" "${_port}/composite2d.slang")
add_custom_command(OUTPUT ${_ported}
  COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/port_shaders.py" --root "${CMAKE_SOURCE_DIR}" --out "${_port}"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/port_shaders.py" "${CMAKE_SOURCE_DIR}/shaders/tier0/tier0_resolve_common.slang"
          "${CMAKE_SOURCE_DIR}/shaders/tier0/half.slang" "${CMAKE_SOURCE_DIR}/shaders/frame/composite_common.slang"
          "${CMAKE_SOURCE_DIR}/shaders/frame/composite_2d.slang" "${CMAKE_SOURCE_DIR}/shaders/tier1/half16.slang"
  COMMENT "port_shaders: production's 2D shaders on the layer's binding"
  VERBATIM)

# The shaders, each in a texture-target and a buffer-target variant (PGL_TARGET_BUFFER): palladion::gpu::shaders::
# <name>_spirv() / <name>_msl().
add_library(pgl_frame_shaders STATIC)
foreach(v 0 1)
  set(_sfx "")
  if(v)
    set(_sfx "_buf")
  endif()
  pgl_shader(pgl_frame_shaders "${CMAKE_CURRENT_SOURCE_DIR}/shaders/resolve.slang" NAME "resolve${_sfx}"
             DEFS "PGL_TARGET_BUFFER=${v}" INCLUDES "${_port}" DEPENDS ${_ported})
  pgl_shader(pgl_frame_shaders "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fused2d.slang" NAME "fused2d${_sfx}"
             DEFS "PGL_TARGET_BUFFER=${v}" INCLUDES "${_port}" DEPENDS ${_ported})
  pgl_shader(pgl_frame_shaders "${_port}/composite2d.slang" NAME "composite2d${_sfx}"
             DEFS "PGL_TARGET_BUFFER=${v}" INCLUDES "${_port}" DEPENDS ${_ported})
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/harness.cmake")
  include("${CMAKE_CURRENT_SOURCE_DIR}/harness.cmake")
endif()
