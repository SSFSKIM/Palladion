# Include once after pld-view3d-pixels at e4960e866 in a private comparison build.
# An independent, opt-in target; no test is attached to the ordinary suite.
function(orbit_bundle_target)
  set(here "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  set(base "${here}/2026-12-20-orbit-bundle")
  set(tests "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
  set(tu "${CMAKE_CURRENT_BINARY_DIR}/orbit_bundle.generated.cpp")
  add_custom_command(OUTPUT "${tu}"
    COMMAND "${PLD_PYTHON}" -I "${base}.py" "${tests}" "${tu}"
    DEPENDS "${base}.py" "${base}.inc" "${here}/2026-12-20-orbit-label.cpp"
            "${tests}/pixels.cpp" "${tests}/orbit4.h" VERBATIM)
  add_executable(pld-orbit-bundle EXCLUDE_FROM_ALL "${tu}")
  target_include_directories(pld-orbit-bundle PRIVATE "${tests}")
  get_target_property(links pld-view3d-pixels LINK_LIBRARIES)
  target_link_libraries(pld-orbit-bundle PRIVATE ${links})
  set_target_properties(pld-orbit-bundle PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endfunction()
orbit_bundle_target()
