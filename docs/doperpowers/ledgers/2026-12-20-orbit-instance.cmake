# Test executable only. Include after pld-view3d-pixels in a private 60a36a37b comparison.
if(CMAKE_SCRIPT_MODE_FILE)
  # Only the private output of bind.py, never the engine kernels.
  if(NOT ORBIT_DIR MATCHES "/orbit_instance_kernels$")
    message(FATAL_ERROR "expected the isolated orbit shader directory")
  endif()
  file(READ "${ORBIT_DIR}/tier1_geometry.slang" code)
  function(orbit_once before after)
    string(FIND "${code}" "${before}" first)
    string(FIND "${code}" "${before}" last REVERSE)
    if(first LESS 0 OR NOT first EQUAL last)
      message(FATAL_ERROR "expected one binding: ${before}")
    endif()
    string(REPLACE "${before}" "${after}" out "${code}")
    set(code "${out}" PARENT_SCOPE)
  endfunction()
  orbit_once("VSOut vsMesh(uint vid : SV_VertexID)"
             "VSOut vsMesh(uint vid : SV_VertexID, uint row : SV_VulkanInstanceID)")
  orbit_once("gScene.indices[vid]" "gScene.indices[vid + 3072u * row]")
  file(WRITE "${ORBIT_DIR}/tier1_geometry.slang" "${code}")
  return()
endif()

function(orbit_instance_library)
  set(out "${CMAKE_CURRENT_BINARY_DIR}/orbit_instance_kernels")
  set(root "${CMAKE_SOURCE_DIR}/shaders")
  set(modules "")
  foreach(name count_build count_build_metal requested_build requested_build_metal)
    list(APPEND modules "${out}/view_${name}.slang")
  endforeach()
  # bind.py reads the same tier1 and view3d inputs as the engine target.
  file(GLOB inputs "${root}/tier1/*.slang" "${root}/view3d/*.slang")
  add_custom_command(OUTPUT ${modules}
    BYPRODUCTS "${out}/tier1_geometry.slang"
    COMMAND "${PLD_PYTHON}" "${root}/view3d/bind.py" "${root}/tier1" "${out}"
    COMMAND "${CMAKE_COMMAND}" "-DORBIT_DIR=${out}" -P "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
    DEPENDS "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" "${root}/view3d/bind.py"
            "${root}/common/palladion/msaa.slang" ${inputs}
    VERBATIM)
  pld_gpu_shader_library(pld_orbit_instance_shaders
    NAMESPACE palladion::render::view3d::orbit::rowvs SOURCES ${modules})
  target_link_libraries(pld-view3d-pixels PRIVATE pld_orbit_instance_shaders)
  target_include_directories(pld-view3d-pixels PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
endfunction()
orbit_instance_library()
