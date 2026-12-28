# shaders/loop/ — owner N4's frame loop (C12; the plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md, S16,
# R10): the output kinds' kernels (outputs.slang, over output_codes.slang, their one arithmetic, with
# srgb_thresholds.slang and srgb_segments.slang, which the scripts beside them write). Every
# kernel with contraction pinned off: the kinds' bytes equal the CPU reference's exactly on every device, so no product
# or sum may be fused (cpp/render/loop/tests/output_test.cpp asserts the module's noContract mark). forms.slang's
# rounding functions are imported from shaders/graph.
pld_gpu_shader_library(pld_loop_shaders NAMESPACE palladion::render::loop::shaders NO_CONTRACT
  SOURCES outputs.slang INCLUDES "${CMAKE_SOURCE_DIR}/shaders/graph")

# Two finished pictures, or one and a colour, mixed: engine.mix, of a film's passages (loop/mix.h).
pld_gpu_shader_library(pld_loop_mix_shaders NAMESPACE palladion::render::loop::shaders NO_CONTRACT SOURCES mix.slang)

# The composite and an output kind in one pass, from a stored view or from the raster of one that is not (raster_*), over the composite's own arithmetic and view transforms
# (shaders/regions; views.slang is generated there).
get_directory_property(_pld_regions_gen DIRECTORY "${CMAKE_SOURCE_DIR}/shaders/regions" DEFINITION _gen)
if(NOT _pld_regions_gen)
  message(FATAL_ERROR "the fused output kinds need shaders/regions first")
endif()
pld_gpu_shader_library(pld_loop_fused_shaders NAMESPACE palladion::render::loop::shaders NO_CONTRACT
  SOURCES fused_bytes.slang fused_squares.slang fused_planes.slang raster_bytes.slang raster_planes.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/graph" "${_pld_regions_gen}")
add_dependencies(pld_loop_fused_shaders pld_motion_shaders)

# A trial's, by PLD_TRIAL_OUT (cpp/render/loop/src/trial_out.h): the same pass without the overlay's stored pixels, and with the
# overlay's tiles counted in the cells' place.
set(_trial "")
foreach(how no_read count flat_free)
  string(TOUPPER "TRIAL_${how}" _define)
  set(_src "${CMAKE_CURRENT_BINARY_DIR}/trial/fused_bytes_${how}.slang")
  file(CONFIGURE OUTPUT "${_src}" CONTENT "#define ${_define} 1\n#include \"${CMAKE_CURRENT_SOURCE_DIR}/fused_bytes.slang\"\n")
  list(APPEND _trial "${_src}")
endforeach()
pld_gpu_shader_library(pld_loop_trial_shaders NAMESPACE palladion::render::loop::trial NO_CONTRACT
  SOURCES ${_trial} INCLUDES "${CMAKE_SOURCE_DIR}/shaders/graph" "${_pld_regions_gen}")
add_dependencies(pld_loop_trial_shaders pld_motion_shaders)

# The output kinds' GPU tests' fixture kernels: a picture written from stream data, and the frame-local planes read back.
pld_gpu_shader_library(pld_loop_check_shaders NAMESPACE palladion::render::loop::check NO_CONTRACT SOURCES check.slang finish_check.slang)

# A record that the frames beside a frame read, and its reader, for the test of that (cpp/render/source/tests/neighbours_test.cpp).
pld_gpu_shader_library(pld_loop_neighbours_check_shaders NAMESPACE palladion::render::loop::check NO_CONTRACT SOURCES neighbours_check.slang)

# The finish (cpp/render/loop/include/palladion/render/loop/finish.h): what it spreads, its grain, the picture it makes, and
# the output kinds' kernels over that picture where they make it themselves, or compose it too (finished_*).
pld_gpu_shader_library(pld_loop_finish_shaders NAMESPACE palladion::render::loop::shaders NO_CONTRACT
  SOURCES finish_spread.slang finish_veil.slang finish_grain.slang finish_store.slang finish_outputs.slang
          finished_bytes.slang finished_squares.slang finished_planes.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/graph" "${CMAKE_SOURCE_DIR}/shaders/common" "${_pld_regions_gen}")
add_dependencies(pld_loop_finish_shaders pld_motion_shaders)

# What bloom and halation start from in a frame with 3D, from the composite's own views (cpp/render/view3d's glow.h).
pld_gpu_shader_library(pld_loop_light_shaders NAMESPACE palladion::render::loop::shaders NO_CONTRACT SOURCES finish_light.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common" "${CMAKE_SOURCE_DIR}/shaders/tier1" "${CMAKE_SOURCE_DIR}/shaders/coverage2d")

# A frame's light before a look and how far away it stands, for `--measure-exposure` (cpp/render/view3d's meter.h).
pld_gpu_shader_library(pld_loop_meter_shaders NAMESPACE palladion::render::loop::shaders NO_CONTRACT SOURCES meter.slang meter_distance.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")
