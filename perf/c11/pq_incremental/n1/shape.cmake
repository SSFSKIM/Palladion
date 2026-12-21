# Private opt-in: -DCMAKE_PROJECT_Palladion_INCLUDE:FILEPATH=<absolute path to this file>
# Defer until the evaluator object and ordinary stock libraries exist.
function(pq_shape_target)
  set(n1 "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  set(source "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src/overlay.cpp")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
  file(SHA256 "${source}" sha)
  if(NOT sha STREQUAL "60fe232773bcd6bcc51b88d333c1be3b9285254f5e4b4ebb8bdc385c6e33995d")
    message(FATAL_ERROR "Review the private stroke placement seam")
  endif()

  # Keep path validation, transform composition, styles, paints, entities,
  # fill rules and painter order. The stock function stays linked for audit.
  file(READ "${source}" bridge)
  string(REPLACE "void overlay_lists(" "void shape_lists(::pqshape::Cache& cache, " bridge "${bridge}")
  string(REPLACE "curve::Path transformed(" "[[maybe_unused]] curve::Path transformed(" bridge "${bridge}")
  string(REPLACE "out.paths.push_back(
              curve::stroke_draw(*local, curve::scene_map(*d), transformed(*local, to_px), style, tolerance));"
    "cache.expand(*local, curve::scene_map(*d), to_px, style, tolerance, out, draw);" bridge "${bridge}")
  string(REPLACE "        draw.path = &out.paths.back();" "" bridge "${bridge}")
  set(out "${CMAKE_BINARY_DIR}/pq-shape-bridge.cpp")
  file(CONFIGURE OUTPUT "${out}" CONTENT "#include \"shape_cache.h\"\n@bridge@" @ONLY)

  add_executable(pq-shape EXCLUDE_FROM_ALL "${n1}/shape.cpp" "${out}" $<TARGET_OBJECTS:pq-holdout-slice>)
  target_include_directories(pq-shape PRIVATE "${n1}")
  target_compile_options(pq-shape PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
  target_link_libraries(pq-shape PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve pld_render_tier0)
  set_target_properties(pq-shape PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endfunction()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  cmake_language(DEFER CALL pq_shape_target)
endif()
