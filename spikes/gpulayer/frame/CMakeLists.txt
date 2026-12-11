# Today's 2D path on the GPU layer (spike B): production's resolve and composite with only their binding replaced
# (port_shaders.py), the fused resolve-to-output, and the frame harness.
set(_port "${CMAKE_CURRENT_BINARY_DIR}/port")
set(_ported "${_port}/t0_common.slang" "${_port}/c2d_common.slang" "${_port}/c2d_funcs.slang" "${_port}/composite2d.slang"
            "${_port}/convert_nv12.slang" "${_port}/cvt_funcs.slang")
add_custom_command(OUTPUT ${_ported}
  COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/port_shaders.py" --root "${CMAKE_SOURCE_DIR}" --out "${_port}"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/port_shaders.py" "${CMAKE_SOURCE_DIR}/shaders/tier0/tier0_resolve_common.slang"
          "${CMAKE_SOURCE_DIR}/shaders/tier0/half.slang" "${CMAKE_SOURCE_DIR}/shaders/frame/composite_common.slang"
          "${CMAKE_SOURCE_DIR}/shaders/frame/composite_2d.slang" "${CMAKE_SOURCE_DIR}/shaders/tier1/half16.slang"
          "${CMAKE_SOURCE_DIR}/shaders/media/convert.slang"
  COMMENT "port_shaders: production's 2D shaders on the layer's binding"
  VERBATIM)

# The shaders, each in a texture-target and a buffer-target variant (PGL_TARGET_BUFFER): palladion::gpu::shaders::
# <name>_spirv() / <name>_msl().
#
# Every shader also comes with contraction pinned off (suffix _nc; pgl_shader NO_CONTRACT), for fusion's condition 4
# (design 4.12). The resolve and the fused resolve also come with a package paint (paint_hook.slang): _p1 reads the
# product of the package kernel paint_product (form (i)), _p2 is specialised over the paint's type (form (ii)).
set(_sh "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(_paint_deps "${_sh}/paint.slang" "${_sh}/paint_hook.slang")
add_library(pgl_frame_shaders STATIC)
foreach(nc "" "_nc")
  set(_ncopt "")
  if(nc)
    set(_ncopt NO_CONTRACT)
  endif()
  foreach(v 0 1)
    set(_sfx "")
    if(v)
      set(_sfx "_buf")
    endif()
    foreach(form 0 1 2)
      set(_pf "")
      if(form)
        set(_pf "_p${form}")
      endif()
      pgl_shader(pgl_frame_shaders "${_sh}/resolve.slang" NAME "resolve${_pf}${_sfx}${nc}" ${_ncopt}
                 DEFS "PGL_TARGET_BUFFER=${v}" "PGL_PAINT_FORM=${form}" INCLUDES "${_port}" "${_sh}"
                 DEPENDS ${_ported} ${_paint_deps})
      pgl_shader(pgl_frame_shaders "${_sh}/fused2d.slang" NAME "fused2d${_pf}${_sfx}${nc}" ${_ncopt}
                 DEFS "PGL_TARGET_BUFFER=${v}" "PGL_PAINT_FORM=${form}" INCLUDES "${_port}" "${_sh}"
                 DEPENDS ${_ported} ${_paint_deps})
    endforeach()
    pgl_shader(pgl_frame_shaders "${_port}/composite2d.slang" NAME "composite2d${_sfx}${nc}" ${_ncopt}
               DEFS "PGL_TARGET_BUFFER=${v}" INCLUDES "${_port}" DEPENDS ${_ported})
  endforeach()
  pgl_shader(pgl_frame_shaders "${_sh}/paint_kernel.slang" NAME "paint_product${nc}" ${_ncopt}
             INCLUDES "${_sh}" DEPENDS ${_paint_deps})
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/harness.cmake")
  include("${CMAKE_CURRENT_SOURCE_DIR}/harness.cmake")
endif()
