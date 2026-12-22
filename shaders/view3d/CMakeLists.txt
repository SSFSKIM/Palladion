# Keep one copy of the arithmetic until the legacy Tier 1 path retires. Rebuild
# the N2 bindings if any of the source modules change.
set(_old "${CMAKE_CURRENT_SOURCE_DIR}/../tier1")
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/kernels")
set(_modules "")
set(_sources "")
foreach(name opaque build card_build build_metal card_build_metal resolve
             count_build count_card_build count_build_metal count_card_build_metal shallow
             requested_build requested_card_build requested_build_metal requested_card_build_metal
             tail_32 tail_128 tail_512 tail_4096 tail_parallel32 coded
             glass_build glass_card_build glass_build_metal glass_card_build_metal glass_shallow
             glass_tail_32 glass_tail_128 glass_tail_512 glass_tail_4096 glass_tail_parallel32)
  list(APPEND _modules "${_gen}/view_${name}.slang")
endforeach()
foreach(name opaque build card_build resolve card card_map depth list scene geometry abuf)
  list(APPEND _sources "${_old}/tier1_${name}.slang")
endforeach()
list(APPEND _sources "${_old}/half16.slang" "${_old}/../common/palladion/msaa.slang")
# Contraction off: a form that reads the raster in this module's place (view3d/raster_outputs.h) gives the same bits.
set(_exact "${_gen}/view_opaque_resolve.slang" "${_gen}/view_ids.slang" "${_gen}/view_shade.slang")
set(_poison "${_gen}/view_poison.slang")
add_custom_command(OUTPUT ${_modules} ${_exact} "${_poison}"
  COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/bind.py" "${_old}" "${_gen}"
  DEPENDS ${_sources} bind.py raster.slang resolve.slang tail.slang tail_order.slang tail_fours.slang fours_order.slang pixels.slang lists.slang samples.slang resolve_pixel.slang
          tail_route.slang request_count.slang tail_enqueue.slang resolve_store.slang resolve_glass.slang ids.slang draw_code.slang VERBATIM)
# Match the production compiler's contraction policy; no graph fusion of these modules but the opaque raster, which a
# form may run as it is (graph::FusedForm).
pld_gpu_shader_library(pld_view3d_shaders NAMESPACE palladion::render::view3d::shaders SOURCES ${_modules} tail_args.slang)
pld_gpu_shader_library(pld_view3d_exact_shaders NAMESPACE palladion::render::view3d::shaders NO_CONTRACT SOURCES ${_exact} table.slang)

pld_gpu_shader_library(pld_view3d_control_shaders NAMESPACE palladion::render::view3d::check
  SOURCES control.slang "${_poison}")
