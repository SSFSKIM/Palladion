pld_gpu_shader_library(pld_coverage2d_bin_shaders NO_CONTRACT
  NAMESPACE palladion::render::coverage2d::bin::shaders
  SOURCES "${CMAKE_CURRENT_LIST_DIR}/coverage2d_bin.slang" coverage2d_bin_runs.slang coverage2d_fine.slang coverage2d_tile.slang coverage2d_batch.slang coverage2d_record.slang
    coverage2d_fine_folds.slang coverage2d_tile_folds.slang coverage2d_batch_folds.slang coverage2d_record_folds.slang
    coverage2d_fold.slang coverage2d_fold_deep.slang coverage2d_fold_any.slang coverage2d_cover.slang coverage2d_cover_deep.slang
    coverage2d_pixels.slang coverage2d_lay.slang coverage2d_pack.slang coverage2d_pack_strips.slang coverage2d_tile_light.slang coverage2d_batch_light.slang coverage2d_fine_light.slang
    coverage2d_tile_folds_light.slang coverage2d_batch_folds_light.slang coverage2d_fine_folds_light.slang coverage2d_gather.slang coverage2d_soft.slang
    coverage2d_bin_sweep.slang coverage2d_fold_sweep.slang coverage2d_fold_sweep_deep.slang coverage2d_near.slang coverage2d_times.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/regions")
