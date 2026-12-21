# Same exact stock path, transform, paint and stroke bridge. Only its
# outer step source changes: one pointer per adjacent event, with the
# common validated view and package. The ordinary bridge stays linked
# to expand the independent dense audit after sealing both frames.
function(pq_event_target)
  set(n1 "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  set(source "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src/overlay.cpp")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
  file(SHA256 "${source}" sha)
  if(NOT sha STREQUAL "60fe232773bcd6bcc51b88d333c1be3b9285254f5e4b4ebb8bdc385c6e33995d")
    message(FATAL_ERROR "Review the representative overlay iteration")
  endif()
  file(READ "${source}" bridge)
  string(REPLACE "void overlay_lists(" "void event_lists(std::span<const S::OverlayStep* const> events, "
    bridge "${bridge}")
  string(REPLACE "si < ov->steps()->size()" "si < events.size()" bridge "${bridge}")
  string(REPLACE "ov->steps()->Get(si)" "events[si]" bridge "${bridge}")
  set(out "${CMAKE_BINARY_DIR}/pq-event-bridge.cpp")
  file(CONFIGURE OUTPUT "${out}" CONTENT "#include <span>\n@bridge@" @ONLY)
  add_executable(pq-events EXCLUDE_FROM_ALL "${n1}/skip.cpp" "${out}"
    $<TARGET_OBJECTS:pq-holdout-slice>)
  target_compile_definitions(pq-events PRIVATE PQ_EARLY_EVENTS=1)
  target_include_directories(pq-events PRIVATE "${CMAKE_BINARY_DIR}")
  target_compile_options(pq-events PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
  target_link_libraries(pq-events PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve pld_render_tier0)
  set_target_properties(pq-events PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endfunction()
pq_event_target()
