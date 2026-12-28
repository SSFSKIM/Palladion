# Same colour configuration and generator as the frame renderer, without its RHI shader target.
get_directory_property(_views DIRECTORY "${CMAKE_SOURCE_DIR}/shaders/frame" DEFINITION _pld_views)
if(NOT _views)
  message(FATAL_ERROR "N4 needs the frame colour configuration")
endif()
foreach(v IN LISTS _views)
  list(APPEND _args --view "${v}")
endforeach()
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${_gen}")
file(RELATIVE_PATH _impl "${_gen}" "${CMAKE_CURRENT_SOURCE_DIR}/compose.slang")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/motion.in" CONTENT
  "#include \"views.slang\"\n#include \"${_impl}\"\n")
add_custom_command(
  OUTPUT "${_gen}/views.slang" "${_gen}/tables.cpp" "${_gen}/motion.slang"
  COMMAND pld-ocio-views --root "${CMAKE_SOURCE_DIR}" --slang "${_gen}/views.slang"
          --cpp "${_gen}/tables.cpp" --depfile "${_gen}/views.d" ${_args}
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_BINARY_DIR}/motion.in" "${_gen}/motion.slang"
  DEPENDS pld-ocio-views "${CMAKE_CURRENT_BINARY_DIR}/motion.in"
  DEPFILE "${_gen}/views.d" VERBATIM)
pld_gpu_shader_library(pld_motion_shaders NAMESPACE palladion::render::regions::shaders NO_CONTRACT
  SOURCES "${_gen}/motion.slang")
target_sources(pld_motion_shaders PRIVATE "${_gen}/tables.cpp")
target_include_directories(pld_motion_shaders PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/frame/src")
pld_gpu_shader_library(pld_regions_check_shaders NAMESPACE palladion::render::regions::check NO_CONTRACT
  SOURCES cluster_check.slang input_check.slang)
# Each view over a list of colours.
file(RELATIVE_PATH _looks_impl "${_gen}" "${CMAKE_CURRENT_SOURCE_DIR}/looks_check.slang")
file(CONFIGURE OUTPUT "${_gen}/looks_check.slang" CONTENT
  "#include \"views.slang\"\n#include \"${_looks_impl}\"\n")
pld_gpu_shader_library(pld_looks_check_shaders NAMESPACE palladion::render::regions::looks NO_CONTRACT
  SOURCES "${_gen}/looks_check.slang" INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")
add_dependencies(pld_looks_check_shaders pld_motion_shaders)

# The folds that add several shutter steps in a pass.
file(RELATIVE_PATH _views_impl "${_gen}" "${CMAKE_CURRENT_SOURCE_DIR}/compose_views.slang")
file(CONFIGURE OUTPUT "${_gen}/motion_views.slang" CONTENT
  "#include \"views.slang\"\n#include \"${_views_impl}\"\n")
pld_gpu_shader_library(pld_motion_views_shaders NAMESPACE palladion::render::regions::shaders NO_CONTRACT
  SOURCES "${_gen}/motion_views.slang")
add_dependencies(pld_motion_views_shaders pld_motion_shaders)

# Motion blur looked up in two views (cpp/render/view3d's engine.shutter).
file(RELATIVE_PATH _shutter_impl "${_gen}" "${CMAKE_CURRENT_SOURCE_DIR}/shutter.slang")
file(RELATIVE_PATH _tiles_impl "${_gen}" "${CMAKE_CURRENT_SOURCE_DIR}/shutter_tiles.slang")
file(CONFIGURE OUTPUT "${_gen}/shutter.slang" CONTENT
  "#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_one.slang" CONTENT
  "#define ONE_LIGHT\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_shown.slang" CONTENT
  "#define NO_LIGHT\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
# The same from one view in the middle of the shutter, whose things have poses (shutter_pose.slang).
file(CONFIGURE OUTPUT "${_gen}/shutter_posed.slang" CONTENT
  "#define POSED\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_posed_one.slang" CONTENT
  "#define POSED\n#define ONE_LIGHT\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_posed_shown.slang" CONTENT
  "#define POSED\n#define NO_LIGHT\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_tiles_posed.slang" CONTENT "#define POSED\n#include \"${_tiles_impl}\"\n")
# The same over views that other nodes have made, and its part before they are lit.
file(CONFIGURE OUTPUT "${_gen}/shutter_given.slang" CONTENT
  "#define GIVEN\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_given_one.slang" CONTENT
  "#define GIVEN\n#define ONE_LIGHT\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_given_posed.slang" CONTENT
  "#define GIVEN\n#define POSED\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_given_posed_one.slang" CONTENT
  "#define GIVEN\n#define POSED\n#define ONE_LIGHT\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
# The kernels for cards where none leans.
foreach(_name shutter shutter_one shutter_shown shutter_given shutter_given_one)
  file(CONFIGURE OUTPUT "${_gen}/${_name}_upright.slang" CONTENT "#define UPRIGHT\n#include \"${_name}.slang\"\n")
endforeach()
# Their picture's kernels again, for the tiles that no overlay has anything in.
foreach(_name shutter shutter_one shutter_shown shutter_given shutter_given_one shutter_posed shutter_posed_one shutter_posed_shown shutter_given_posed shutter_given_posed_one)
  file(CONFIGURE OUTPUT "${_gen}/${_name}_bare.slang" CONTENT "#define BARE\n#include \"${_name}.slang\"\n")
endforeach()
# And the three that write an encoder's samples in place of a picture (cpp/render/view3d/src/codes_step.h).
foreach(_name shutter shutter_one shutter_shown shutter_given shutter_given_one shutter_posed shutter_posed_one shutter_posed_shown shutter_given_posed shutter_given_posed_one)
  foreach(_bits 8 10)
    file(CONFIGURE OUTPUT "${_gen}/${_name}_codes${_bits}.slang" CONTENT "#define CODES ${_bits}\n#include \"${_name}.slang\"\n")
    list(APPEND _codes "${_gen}/${_name}_codes${_bits}.slang")
  endforeach()
endforeach()
file(CONFIGURE OUTPUT "${_gen}/shutter_motion.slang" CONTENT
  "#define MOTION\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
# What solid stands at the picture's pixels at moments of the shutter (cpp/render/view3d's engine.solids); the picture's kernels for frames with something in
# their air, and those that say what the air makes of it (engine.air.over); each over two views and over one.
foreach(_views "" "_posed")
  file(CONFIGURE OUTPUT "${_gen}/shutter${_views}_solids.slang" CONTENT "#define SOLIDS\n#include \"shutter_given${_views}.slang\"\n")
  file(CONFIGURE OUTPUT "${_gen}/shutter${_views}_aired.slang" CONTENT "#define AIRED\n#include \"shutter_given${_views}.slang\"\n")
  file(CONFIGURE OUTPUT "${_gen}/shutter${_views}_aired_bare.slang" CONTENT "#define BARE\n#include \"shutter${_views}_aired.slang\"\n")
  foreach(_bits 8 10)
    file(CONFIGURE OUTPUT "${_gen}/shutter${_views}_aired_codes${_bits}.slang" CONTENT "#define CODES ${_bits}\n#include \"shutter${_views}_aired.slang\"\n")
    list(APPEND _codes "${_gen}/shutter${_views}_aired_codes${_bits}.slang")
  endforeach()
  file(CONFIGURE OUTPUT "${_gen}/shutter${_views}_air_over.slang" CONTENT "#define SOLIDS\n#define AIR_OVER\n#include \"shutter_given${_views}.slang\"\n")
endforeach()
pld_gpu_shader_library(pld_shutter_shaders NAMESPACE palladion::render::regions::shaders NO_CONTRACT
  SOURCES "${_gen}/shutter.slang" "${_gen}/shutter_one.slang" "${_gen}/shutter_shown.slang" "${_gen}/shutter_given.slang" "${_gen}/shutter_given_one.slang"
          "${_gen}/shutter_motion.slang" "${_gen}/shutter_bare.slang" "${_gen}/shutter_one_bare.slang" "${_gen}/shutter_shown_bare.slang" "${_gen}/shutter_given_bare.slang"
          "${_gen}/shutter_given_one_bare.slang" "${_gen}/shutter_upright.slang" "${_gen}/shutter_one_upright.slang" "${_gen}/shutter_shown_upright.slang"
          "${_gen}/shutter_given_upright.slang" "${_gen}/shutter_given_one_upright.slang" ${_codes} ${_threads} "${_gen}/shutter_solids.slang" "${_gen}/shutter_aired.slang" "${_gen}/shutter_aired_bare.slang"
          "${_gen}/shutter_air_over.slang" shutter_tiles.slang
          "${_gen}/shutter_posed.slang" "${_gen}/shutter_posed_one.slang" "${_gen}/shutter_posed_bare.slang" "${_gen}/shutter_posed_one_bare.slang" "${_gen}/shutter_posed_shown.slang" "${_gen}/shutter_posed_shown_bare.slang" "${_gen}/shutter_tiles_posed.slang"
          "${_gen}/shutter_given_posed.slang" "${_gen}/shutter_given_posed_one.slang" "${_gen}/shutter_given_posed_bare.slang" "${_gen}/shutter_given_posed_one_bare.slang"
          "${_gen}/shutter_posed_solids.slang" "${_gen}/shutter_posed_aired.slang" "${_gen}/shutter_posed_aired_bare.slang" "${_gen}/shutter_posed_air_over.slang"
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/package" "${CMAKE_SOURCE_DIR}/shaders/graph" "${CMAKE_SOURCE_DIR}/shaders/tier1" "${CMAKE_SOURCE_DIR}/shaders/coverage2d" "${CMAKE_SOURCE_DIR}/shaders/common")
add_dependencies(pld_shutter_shaders pld_motion_shaders)
