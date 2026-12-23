pld_gpu_shader_library(pld_coverage2d_bin_shaders NO_CONTRACT
  NAMESPACE palladion::render::coverage2d::bin::shaders
  SOURCES "${CMAKE_CURRENT_LIST_DIR}/coverage2d_bin.slang" coverage2d_fine.slang coverage2d_tile.slang coverage2d_batch.slang coverage2d_record.slang
    coverage2d_fine_paint.slang coverage2d_tile_paint.slang coverage2d_batch_paint.slang coverage2d_record_paint.slang
    coverage2d_groups.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/regions")
