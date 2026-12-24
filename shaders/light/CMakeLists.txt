# lamps.slang is a file to include: its users compile it into kernels of their own. Built here are the checks alone,
# with contraction as a 3D kernel has it and without. today.slang is tier1_geometry.slang over a scene held in the
# kernel, so that a lamp can be compared with addLight itself.
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/today")
set(_tier1 "${CMAKE_CURRENT_SOURCE_DIR}/../tier1")
file(READ "${_tier1}/tier1_scene.slang" _scene)
set(_bound "struct SceneParams {\n    ConstantBuffer<StepUniforms> step;\n    StructuredBuffer<DrawRec> draws;\n};\nParameterBlock<SceneParams> gScene;")
string(FIND "${_scene}" "${_bound}" _at)
if(_at EQUAL -1)
  message(FATAL_ERROR "shaders/light: tier1_scene.slang binds its scene in another way; today.slang needs its new text")
endif()
string(REPLACE "${_bound}" "struct SceneParams {\n    StepUniforms step;\n    DrawRec draws[1];\n};\nstatic SceneParams gScene;" _scene "${_scene}")
string(REPLACE "#include \"palladion/msaa.slang\"\n" "" _scene "${_scene}")
file(READ "${_tier1}/half16.slang" _half)
file(READ "${_tier1}/tier1_geometry.slang" _geometry)
file(CONFIGURE OUTPUT "${_gen}/tier1_scene.slang" CONTENT "${_scene}" @ONLY)
file(CONFIGURE OUTPUT "${_gen}/half16.slang" CONTENT "${_half}" @ONLY)
file(CONFIGURE OUTPUT "${_gen}/today.slang" CONTENT "${_geometry}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${_tier1}/tier1_scene.slang" "${_tier1}/half16.slang" "${_tier1}/tier1_geometry.slang")

pld_gpu_shader_library(pld_light_check_shaders NAMESPACE palladion::render::light::check
  SOURCES lamps_check.slang INCLUDES "${_gen}" "${CMAKE_SOURCE_DIR}/shaders/common")
pld_gpu_shader_library(pld_light_check_exact_shaders NAMESPACE palladion::render::light::check_exact NO_CONTRACT
  SOURCES lamps_check.slang INCLUDES "${_gen}" "${CMAKE_SOURCE_DIR}/shaders/common")
