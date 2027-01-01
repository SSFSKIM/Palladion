# Keep one copy of the arithmetic until the legacy Tier 1 path retires. Rebuild
# the N2 bindings if any of the source modules change.
set(_old "${CMAKE_CURRENT_SOURCE_DIR}/../tier1")
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/kernels")
set(_modules "")
set(_sources "")
foreach(name opaque opaque_lamps build_metal card_build_metal resolve
             count_build_metal count_card_build_metal shallow
             requested_build_metal requested_card_build_metal
             tail_32 tail_128 tail_512 tail_4096 tail_parallel32 tail_parallel128 coded motion moved under open shape shape_copies
             glass_see glass_cards glass_lists glass_tail_32 glass_tail_128 glass_tail_512 glass_tail_4096
             given_lists given_tail_32 given_tail_128 given_tail_512 given_tail_4096
             given_lists_air given_tail_32_air given_tail_128_air given_tail_512_air given_tail_4096_air
             see cards ids ids_under ids_over shaded_lists shaded_tail_32 shaded_tail_128 shaded_tail_512 shaded_tail_4096 shaded_tail_parallel32 shaded_tail_parallel128
             lit lit_suns lit_around lit_around_suns opaque_lit opaque_lit_suns opaque_lit_around opaque_lit_around_suns
             lit_left lit_left_around lit_materials opaque_lit_materials lit_materials_around opaque_lit_materials_around lit_left_materials lit_left_materials_around lit_see lit_materials_see lit_cards lit_sheets shade_cards card_ids tile_draw tile_draw_lamps tile_fold lit_see_metal lit_cards_metal see_metal cards_metal shade_cards_metal
             see_air cards_air shade_air shade_cards_air lit_air opaque_lit_air lit_around_air opaque_lit_around_air lit_materials_air opaque_lit_materials_air lit_materials_around_air opaque_lit_materials_around_air lit_see_air lit_materials_see_air lit_cards_air lit_sheets_air lit_see_metal_air lit_cards_metal_air shade_cards_metal_air
             shaded_lists_air shaded_tail_32_air shaded_tail_128_air shaded_tail_512_air shaded_tail_4096_air shaded_tail_parallel32_air shaded_tail_parallel128_air)
  list(APPEND _modules "${_gen}/view_${name}.slang")
endforeach()
# What cleans the edges of a sharp picture: apart, for these read the looks (finished.slang), as the composite does.
set(_edges "")
foreach(name pick name many areas store)
  list(APPEND _edges "${_gen}/edges_${name}.slang")
endforeach()
# bind.py's SHADES, but for the two that are exact.
foreach(name opaque opaque_lamps coded under see glass_see tile_draw tile_draw_lamps shade_cards shaded_lists
             lit lit_suns lit_around lit_around_suns opaque_lit opaque_lit_suns opaque_lit_around opaque_lit_around_suns
             lit_left lit_left_around lit_materials opaque_lit_materials lit_materials_around opaque_lit_materials_around lit_left_materials lit_left_materials_around lit_see lit_materials_see lit_see_metal see_metal shade_cards_metal
             count_build_metal requested_build_metal see_air shade_air shade_cards_air shade_cards_metal_air
             lit_air opaque_lit_air lit_around_air opaque_lit_around_air lit_materials_air opaque_lit_materials_air lit_materials_around_air opaque_lit_materials_around_air lit_see_air lit_materials_see_air lit_see_metal_air
             shaded_tail_32 shaded_tail_128 shaded_tail_512 shaded_tail_4096 shaded_tail_parallel32 shaded_tail_parallel128)
  list(APPEND _modules "${_gen}/view_${name}_images.slang")
endforeach()
set(_layered "")
foreach(name lit_around opaque_lit_around lit_left_around lit_materials_around opaque_lit_materials_around lit_left_materials_around lit_see
             lit_around_air opaque_lit_around_air lit_materials_around_air opaque_lit_materials_around_air lit_see_air)  # bind.py's LAYERED
  list(APPEND _layered "${_gen}/view_${name}_layers.slang")
endforeach()
list(APPEND _modules "${_gen}/find_surfaces.slang" "${_gen}/sheet_places.slang" "${_gen}/sheet_moments.slang" "${_gen}/sheet_light.slang" "${_gen}/sort_cards.slang" "${_gen}/card_moments.slang" "${_gen}/find_materials.slang" "${_gen}/find_painted.slang" "${_gen}/find_through.slang" "${_gen}/gather_painted.slang" "${_gen}/gather_through.slang" "${_gen}/bends.slang" "${_gen}/merge_places.slang" "${_gen}/merge_through.slang" "${_gen}/worn_through.slang" "${_gen}/asked_groups.slang")
set(_mirror "")
foreach(name mirror_layers mirror_glass_layers mirror_materials_layers mirror_materials_glass_layers)
  list(APPEND _layered_mirror "${_gen}/${name}.slang")
endforeach()
foreach(name mirror mirror_images mirror_glass mirror_glass_images mirror_materials mirror_materials_images mirror_materials_glass mirror_materials_glass_images)
  list(APPEND _mirror "${_gen}/${name}.slang")
endforeach()
set(_traced "${_gen}/traced_show.slang" "${_gen}/traced_sums.slang" "${_gen}/traced_learn.slang")
foreach(name traced traced_images traced_glass traced_glass_images traced_asks traced_asks_images)
  list(APPEND _traced "${_gen}/${name}.slang")
endforeach()
set(_clear "")
foreach(name clear clear_images clear_dull clear_dull_images thrown thrown_images hidden)
  list(APPEND _clear "${_gen}/${name}.slang")
endforeach()
set(_clear_check "")
foreach(name clear_exact clear_exact_images clear_exact_dull clear_exact_dull_images)
  list(APPEND _clear_check "${_gen}/${name}.slang")
endforeach()
list(APPEND _modules "${_gen}/find_tiles.slang" "${_gen}/merge_tiles.slang" "${_gen}/gather_tiles.slang" "${_gen}/tile_copies.slang")
foreach(name opaque build card_build resolve card card_map depth list scene geometry abuf)
  list(APPEND _sources "${_old}/tier1_${name}.slang")
endforeach()
list(APPEND _sources "${_old}/half16.slang" "${_old}/../common/palladion/msaa.slang" "${_old}/../common/palladion/tile_list.slang" "${_old}/../common/palladion/mirrored.slang" "${_old}/../common/palladion/light_colour.slang" "${_old}/../common/palladion/looks.slang")
# Contraction off: a form that reads the raster in this module's place (view3d/raster_outputs.h) gives the same bits.
set(_exact "${_gen}/view_opaque_resolve.slang" "${_gen}/view_opaque_shade.slang" "${_gen}/view_shade.slang"
           "${_gen}/view_opaque_shade_images.slang" "${_gen}/view_shade_images.slang"
           "${_gen}/view_opaque_shade_air.slang" "${_gen}/view_opaque_shade_air_images.slang")
set(_poison "${_gen}/view_poison.slang")
set(_poison_shade "${_gen}/view_poison_shade.slang")
# What the kernels include, all that bind.py writes beside them: named, or a build that changes one compiles the kernels whose own text
# stays as it was only the next time, and until then they read other data than the engine writes.
set(_shared "")
foreach(name palladion/mirrored palladion/light_colour palladion/looks scene_types shade clear_solids triangles shading half16 surfaces lit lamps_of sent_light arriving lit_through corners corner_values images marks mark_cover mark_tree one_plane cutter surface_image turning places painted_points through surface_place formula_table formula_place moved_place shares
             air air_knots air_meets along around_light asked body card_cells card_picture copy_finish copy_values coverage2d_layer crowd_tiles.h developed distinct draw_code edge_types edges edges_plane edges_patches
             finished flat_walk found_point fours_order fragments glass_pixel glass_samples its_own layer_cell layer_layout left_over lines_halo.h lines_laid lines_over lists moment_cards moves overlay_record painted_asks
             palladion/msaa palladion/tile_list pixels place_build raster request_count resolve resolve_pixel resolve_store row_stands.h sample_layout samples seen tail_enqueue tail_order tail_route through_surface
             tier1_abuf tier1_card tier1_card_map tier1_depth tier1_geometry tier1_list tier1_scene tile_draws way_of whole_lamps
             sheet sheet_lit sheet_table cards_over sun_map sun_arrives)
  list(APPEND _shared "${_gen}/${name}.slang")
endforeach()
# What moves hits onto formulas (cpp/render/view3d/src/formula_hits.h).
set(_formula "${_gen}/formula_tiles.slang" "${_gen}/formula_hits.slang" "${_gen}/formula_hits_tape.slang")
set(_place_check "${_gen}/place_check.slang" "${_gen}/place_check_tape.slang")
set(_plain "")
foreach(name view_plain view_plain_images view_plain_lamps view_plain_lamps_images plain_end plain_picture plain_finished sun_fit)
  list(APPEND _plain "${_gen}/${name}.slang")
endforeach()
set(_written ${_modules} ${_plain} ${_layered} ${_edges} ${_mirror} ${_layered_mirror} ${_traced} ${_clear} ${_clear_check} ${_exact} ${_formula} ${_place_check} "${_poison}" "${_poison_shade}" "${_gen}/found_points.slang")  # the last for cpp/shaderc
list(JOIN _written "\n" _lines)
list(JOIN _shared "\n" _more)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/written.txt" CONTENT "${_lines}\n${_more}\n${_gen}/tile_draw.metal\n${_gen}/tile_fold.metal\n${_gen}/plain_draw.metal\n${_gen}/plain_end.metal\n${_gen}/plain_finished.metal\n" @ONLY)
add_custom_command(OUTPUT ${_written}
  BYPRODUCTS ${_shared} "${_gen}/tile_draw.metal" "${_gen}/tile_fold.metal" "${_gen}/plain_draw.metal" "${_gen}/plain_end.metal" "${_gen}/plain_finished.metal"
  COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/bind.py" "${_old}" "${_gen}" "${CMAKE_CURRENT_BINARY_DIR}/written.txt" "${_gen}/bind.d"
  DEPFILE "${_gen}/bind.d"  # all that it reads; what is named here is some of that
  DEPENDS ${_sources} bind.py bends.slang copy_finish.slang thins.slang copy_values.slang crowd_tiles.h.slang row_stands.h.slang tile_copies.slang tile_draws.slang places.slang raster.slang resolve.slang tail.slang tail_order.slang tail_fours.slang fours_order.slang pixels.slang left_over.slang lists.slang samples.slang resolve_pixel.slang
          tail_route.slang request_count.slang tail_enqueue.slang resolve_store.slang ids.slang shade.slang triangles.slang corners.slang corner_values.slang images.slang marks.slang mark_cover.slang mark_tree.slang cutter.slang surface_image.slang surfaces.slang find_surfaces.slang find_materials.slang mirror.slang traced.slang clear.slang clear_exact.slang clear_solids.slang thrown.slang hidden.slang traced_sums.slang traced_show.slang traced_state.slang traced_learned.slang traced_learn.slang asked.slang asked_groups.slang found_point.slang found_points.slang worn_through.slang through.slang painted_points.slang painted_asks.slang through_surface.slang gather_painted.slang merge_places.slang lit.slang lamps_of.slang sent_light.slang around_light.slang along.slang arriving.slang lit_through.slang air.slang ../package/palladion/body.slang developed.slang lines_over.slang lines_laid.slang lines_halo.h.slang its_own.slang motion.slang moves.slang moved.slang draw_code.slang one_plane.slang whole_lamps.slang air_meets.slang
          card_cells.slang card_picture.slang moment_cards.slang card_moments.slang flat_walk.slang sheet.slang sheet_lit.slang sheet_places.slang sheet_moments.slang sheet_light.slang sheet_table.slang cards_over.slang card_tiles.slang sort_cards.slang ../coverage2d/layer_cell.slang ../coverage2d/coverage2d_layer.slang
          ../../cpp/render/coverage2d/include/palladion/render/coverage2d/layer_layout.h
          ../../cpp/render/view3d/include/palladion/render/view3d/turning.h
          edge_types.slang edges.slang edges_plane.slang edges_patches.slang edges_pick.slang edges_name.slang edges_areas.slang edges_store.slang finished.slang
          ../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h
          open.slang tile_draw.slang tile_fold.slang tile_draw.metal tile_fold.metal plain_draw.slang plain_end.slang plain_end.metal sun_map.slang sun_arrives.slang sun_fit.slang glass_pixel.slang glass_samples.slang shape.slang fragments.slang place_build.slang see_through.slang seen.slang ../regions/distinct.slang ../regions/overlay_record.slang ../regions/alike.slang
          shares.slang surface_place.slang formula_table.slang formula_tiles.slang formula_hits.slang formula_hits_tape.slang formula_place.slang place_check.slang place_check_tape.slang moved_place.slang way_of.slang VERBATIM)
# NO_CONTRACT, as every module whose numbers reach a picture (tools/shaders/CMakeLists.txt says why).
pld_gpu_shader_library(pld_view3d_shaders NAMESPACE palladion::render::view3d::shaders NO_CONTRACT SOURCES ${_modules} tail_args.slang copies.slang copy_rungs.slang copied_materials.slang lines.slang lines_draw.slang lines_tiles.slang lines_lay.slang lines_lay_veils.slang lines_lay_cards.slang lines_lay_veils_cards.slang lines_halo.slang lines_halo_splats.slang lines_halo_asks.slang lines_glow.slang lines_glow_cards.slang
  air_before.slang bodies.slang bodies_lie.slang cloud_shape.slang cloud_noise.slang cloud_light.slang cloud_shade.slang addresses.slang sent_grid.slang INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/package" "${CMAKE_SOURCE_DIR}/shaders/graph" "${CMAKE_SOURCE_DIR}/shaders/common" "${CMAKE_SOURCE_DIR}/shaders/tier1" "${CMAKE_SOURCE_DIR}/shaders/coverage2d")
pld_gpu_shader_library(pld_view3d_formula_shaders NAMESPACE palladion::render::view3d::shaders NO_CONTRACT SOURCES ${_formula}
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/common")
pld_gpu_shader_library(pld_view3d_layers_shaders NAMESPACE palladion::render::view3d::shaders NO_CONTRACT SOURCES ${_layered}
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/package" "${CMAKE_SOURCE_DIR}/shaders/graph" "${CMAKE_SOURCE_DIR}/shaders/common")
add_dependencies(pld_view3d_layers_shaders pld_view3d_shaders)
pld_gpu_shader_library(pld_view3d_exact_shaders NAMESPACE palladion::render::view3d::shaders NO_CONTRACT SOURCES ${_exact} INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")
# What surfaces mirror of the light from all round (cpp/render/sky/mirror.h): rays along their lobes, which their own shading says.
pld_gpu_shader_library(pld_mirror_shaders NAMESPACE palladion::render::sky::shaders NO_CONTRACT SOURCES ${_mirror} INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/package" "${CMAKE_SOURCE_DIR}/shaders/common")
add_dependencies(pld_mirror_shaders pld_view3d_shaders)
pld_gpu_shader_library(pld_mirror_layers_shaders NAMESPACE palladion::render::sky::shaders NO_CONTRACT SOURCES ${_layered_mirror} INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/package" "${CMAKE_SOURCE_DIR}/shaders/common")
add_dependencies(pld_mirror_layers_shaders pld_view3d_shaders)
# And all the light there is, by paths (cpp/render/traced/traced.h).
pld_gpu_shader_library(pld_traced_shaders NAMESPACE palladion::render::traced::shaders SOURCES ${_traced} INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/package" "${CMAKE_SOURCE_DIR}/shaders/graph" "${CMAKE_SOURCE_DIR}/shaders/common")
add_dependencies(pld_traced_shaders pld_view3d_shaders)
# What is seen in clear solids (cpp/render/clear/clear.h).
pld_gpu_shader_library(pld_clear_shaders NAMESPACE palladion::render::clear::shaders NO_CONTRACT SOURCES ${_clear} INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/package" "${CMAKE_SOURCE_DIR}/shaders/common")
add_dependencies(pld_clear_shaders pld_view3d_shaders)
pld_gpu_shader_library(pld_clear_check_shaders NAMESPACE palladion::render::clear::check NO_CONTRACT SOURCES ${_clear_check} INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/package" "${CMAKE_SOURCE_DIR}/shaders/common")
add_dependencies(pld_clear_check_shaders pld_view3d_shaders)
# The composite and an output kind in one pass over a view's triangle numbers (shaders/loop, raster_*): the same shading.
get_directory_property(_views_gen DIRECTORY "${CMAKE_SOURCE_DIR}/shaders/regions" DEFINITION _gen)
pld_gpu_shader_library(pld_view3d_fused_shaders NAMESPACE palladion::render::view3d::shaders NO_CONTRACT
  SOURCES shaded_bytes.slang shaded_planes.slang shaded_bytes_images.slang shaded_planes_images.slang INCLUDES "${CMAKE_SOURCE_DIR}/shaders/graph" "${_views_gen}" "${_gen}")
add_dependencies(pld_view3d_fused_shaders pld_motion_shaders pld_view3d_shaders)
# A Mac's plain light: a view drawn, finished and coded in one pass (cpp/render/view3d/plain.h). Its looks are the composite's.
pld_gpu_shader_library(pld_view3d_plain_shaders NAMESPACE palladion::render::view3d::shaders NO_CONTRACT SOURCES ${_plain}
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/package" "${CMAKE_SOURCE_DIR}/shaders/graph" "${_views_gen}" "${CMAKE_SOURCE_DIR}/shaders/common")
add_dependencies(pld_view3d_plain_shaders pld_motion_shaders pld_view3d_shaders)
pld_gpu_shader_library(pld_view3d_edge_shaders NAMESPACE palladion::render::view3d::shaders NO_CONTRACT
  SOURCES ${_edges} INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/regions" "${CMAKE_SOURCE_DIR}/shaders/package" "${CMAKE_SOURCE_DIR}/shaders/graph" "${_views_gen}" "${CMAKE_SOURCE_DIR}/shaders/common")
add_dependencies(pld_view3d_edge_shaders pld_motion_shaders)

pld_gpu_shader_library(pld_view3d_place_check_shaders NAMESPACE palladion::render::view3d::check NO_CONTRACT SOURCES ${_place_check}
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/common")
pld_gpu_shader_library(pld_view3d_control_shaders NAMESPACE palladion::render::view3d::check NO_CONTRACT
  SOURCES control.slang way_of_check.slang arrived_check.slang air_line_check.slang "${_poison}" INCLUDES "${_old}" "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/package" "${CMAKE_SOURCE_DIR}/shaders/common")
pld_gpu_shader_library(pld_view3d_control_exact_shaders NAMESPACE palladion::render::view3d::check NO_CONTRACT
  SOURCES "${_poison_shade}" INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")
