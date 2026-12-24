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

# The folds that add several shutter steps in a pass.
file(RELATIVE_PATH _views_impl "${_gen}" "${CMAKE_CURRENT_SOURCE_DIR}/compose_views.slang")
file(CONFIGURE OUTPUT "${_gen}/motion_views.slang" CONTENT
  "#include \"views.slang\"\n#include \"${_views_impl}\"\n")
pld_gpu_shader_library(pld_motion_views_shaders NAMESPACE palladion::render::regions::shaders NO_CONTRACT
  SOURCES "${_gen}/motion_views.slang")
add_dependencies(pld_motion_views_shaders pld_motion_shaders)

# Test only: isolate the production contraction pin from all other changes to
# the composite. Same generated source, default contraction as in the RHI path.
pld_gpu_shader_library(pld_motion_reference_shaders NAMESPACE palladion::render::regions::reference
  SOURCES "${_gen}/motion.slang")

# Motion blur looked up in two views (cpp/render/view3d's engine.shutter).
file(RELATIVE_PATH _shutter_impl "${_gen}" "${CMAKE_CURRENT_SOURCE_DIR}/shutter.slang")
file(CONFIGURE OUTPUT "${_gen}/shutter.slang" CONTENT
  "#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_one.slang" CONTENT
  "#define ONE_LIGHT\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
# The same over views that other nodes have made, and its part before they are lit.
file(CONFIGURE OUTPUT "${_gen}/shutter_given.slang" CONTENT
  "#define GIVEN\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_given_one.slang" CONTENT
  "#define GIVEN\n#define ONE_LIGHT\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_motion.slang" CONTENT
  "#define MOTION\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(RELATIVE_PATH _fold_impl "${_gen}" "${CMAKE_CURRENT_SOURCE_DIR}/shutter_fold.slang")
file(CONFIGURE OUTPUT "${_gen}/shutter_fold.slang" CONTENT
  "#include \"views.slang\"\n#include \"${_fold_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_bare.slang" CONTENT
  "#define BARE\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
file(CONFIGURE OUTPUT "${_gen}/shutter_one_bare.slang" CONTENT
  "#define BARE\n#define ONE_LIGHT\n#include \"views.slang\"\n#include \"${_shutter_impl}\"\n")
foreach(_stage picture light look)
  string(TOUPPER "${_stage}" _of)
  file(CONFIGURE OUTPUT "${_gen}/shutter_fold_${_stage}.slang" CONTENT
    "#define FOLD_STAGE ${_of}\n#include \"views.slang\"\n#include \"${_fold_impl}\"\n")
endforeach()
pld_gpu_shader_library(pld_shutter_shaders NAMESPACE palladion::render::regions::shaders NO_CONTRACT
  SOURCES "${_gen}/shutter.slang" "${_gen}/shutter_one.slang" "${_gen}/shutter_given.slang" "${_gen}/shutter_given_one.slang"
          "${_gen}/shutter_motion.slang" "${_gen}/shutter_fold.slang" "${_gen}/shutter_bare.slang" "${_gen}/shutter_one_bare.slang"
          "${_gen}/shutter_fold_picture.slang" "${_gen}/shutter_fold_light.slang" "${_gen}/shutter_fold_look.slang"
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/graph" "${CMAKE_SOURCE_DIR}/shaders/common" "${CMAKE_SOURCE_DIR}/shaders/tier1")
add_dependencies(pld_shutter_shaders pld_motion_shaders)
