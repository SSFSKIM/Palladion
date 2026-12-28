# shaders/sim/ — the solvers' kernels (cpp/sim). A run's name holds their bytes (cpp/sim names.h).
pld_gpu_shader_library(pld_sim_shaders NAMESPACE palladion::sim::shaders NO_CONTRACT
  SOURCES cloth_step.slang cloth_slow.slang cloth_touch.slang cloth_pack.slang
    gas_flow.slang gas_stuff.slang
    liquid_bricks.slang liquid_flow.slang liquid_solve.slang liquid_drag.slang liquid_skin.slang liquid_mesh.slang liquid_float.slang liquid_sea.slang liquid_heap.slang
    stiff_touch.slang stiff_move.slang stiff_hold.slang)
