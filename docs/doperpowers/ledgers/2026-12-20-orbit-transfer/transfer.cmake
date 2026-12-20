# Include once after the private e4960e866 pld-view3d-pixels target.
# The 81efdcad7 bundle target is NOT needed and is not changed.
function(orbit_transfer_target)
  set(here "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  set(tests "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
  set(tu "${CMAKE_CURRENT_BINARY_DIR}/transfer.generated.cpp")
  add_custom_command(OUTPUT "${tu}"
    COMMAND "${PLD_PYTHON}" -I "${here}/build.py" "${tests}" "${tu}"
    DEPENDS "${here}/build.py" "${here}/graph.inc" "${here}/native.inc"
            "${here}/window.inc" "${here}/window_check.inc" "${tests}/../src/view.cpp"
            "${here}/orbit_transfer.slang" "${CMAKE_SOURCE_DIR}/shaders/view3d/control.slang"
            "${here}/../2026-12-20-orbit-bundle.py" "${here}/../2026-12-20-orbit-bundle.inc"
            "${here}/../2026-12-20-orbit-label.cpp" "${tests}/pixels.cpp" "${tests}/orbit4.h"
    VERBATIM)
  pld_gpu_shader_library(pld_orbit_transfer
    NAMESPACE palladion::render::view3d::transfer_shader SOURCES "${here}/orbit_transfer.slang")
  set_target_properties(pld_orbit_transfer PROPERTIES EXCLUDE_FROM_ALL TRUE)
  add_executable(pld-orbit-transfer EXCLUDE_FROM_ALL "${tu}")
  target_include_directories(pld-orbit-transfer PRIVATE "${tests}" "${here}")
  get_target_property(links pld-view3d-pixels LINK_LIBRARIES)
  target_link_libraries(pld-orbit-transfer PRIVATE ${links} pld_orbit_transfer)
  if(PLD_ORBIT_WINDOW)
    set(dir "${CMAKE_CURRENT_BINARY_DIR}/orbit_window_kernels")
    set(root "${CMAKE_SOURCE_DIR}/shaders")
    set(modules "")
    foreach(name requested_build requested_card_build requested_build_metal requested_card_build_metal
                 shallow tail_32 tail_128 tail_512 tail_4096)
      list(APPEND modules "${dir}/view_${name}.slang")
    endforeach()
    file(GLOB sources "${root}/tier1/*.slang" "${root}/view3d/*.slang")
    add_custom_command(OUTPUT ${modules}
      COMMAND "${PLD_PYTHON}" -I "${here}/window.py" "${root}" "${dir}"
      DEPENDS "${here}/window.py" "${root}/view3d/bind.py"
              "${root}/common/palladion/msaa.slang" ${sources}
      VERBATIM)
    pld_gpu_shader_library(pld_orbit_window
      NAMESPACE palladion::render::view3d::window_shader SOURCES ${modules})
    set_target_properties(pld_orbit_window PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_compile_definitions(pld-orbit-transfer PRIVATE PLD_ORBIT_WINDOW=1)
    target_link_libraries(pld-orbit-transfer PRIVATE pld_orbit_window)
  endif()
  if(PLD_ORBIT_GATHER)
    pld_shader_library(pld_orbit_donor
      NAMESPACE palladion::render::view3d::donor_shader SOURCES "${here}/orbit_donor.slang")
    set_target_properties(pld_orbit_donor PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_compile_definitions(pld-orbit-transfer PRIVATE PLD_ORBIT_GATHER=1)
    target_link_libraries(pld-orbit-transfer PRIVATE pld_orbit_donor)
  endif()
  set_target_properties(pld-orbit-transfer PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endfunction()
orbit_transfer_target()
