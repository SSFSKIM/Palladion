# spikes/tier0n/cpux/ — a CPU executor of G2's function, built for speed, whose frames equal G2's model byte for byte
# (notes/cpux.md; spike/tier0-native, never landed).
# G2's snap grid, 2^-F px: the executor (namespace cpux) computes on the model's (model.h kGridBits); cpux8 and
# cpux10 are built at 2^-8 and 2^-10 for the grids' comparison (time --arms kept8,kept10; lanecheck)
# Q2's variants on the model's grid (CPUX_SAMPLES): cpux_s32 and cpux_s16 (narrower masks), cpux_nm (no masks)
foreach(v "cpux;model;tier0n_cpux;64" "cpux8;8;tier0n_cpux8;64" "cpux10;10;tier0n_cpux10;64"
          "cpux_s32;model;tier0n_cpux_s32;32" "cpux_s16;model;tier0n_cpux_s16;16" "cpux_nm;model;tier0n_cpux_nm;0")
  list(GET v 0 ns)
  list(GET v 1 gs)
  list(GET v 2 lib)
  list(GET v 3 samples)
  pld_library(${lib} SOURCES src/cpux.cpp src/lanes.cpp src/flat.cpp PUBLIC_DEPS pld_render_tier0 tier0n_cpu tier0n_judge)
  target_include_directories(${lib} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
                             PRIVATE "${CMAKE_SOURCE_DIR}/spikes/tier0n/g2/src")  # denorm.h, model.h
  target_compile_definitions(${lib} PRIVATE CPUX_NS=${ns} CPUX_SAMPLES=${samples})
  if(NOT gs STREQUAL "model")
    target_compile_definitions(${lib} PRIVATE CPUX_GRID_SHIFT=${gs})
  endif()
endforeach()
add_executable(tier0n-cpux tools/main.cpp)
target_compile_options(tier0n-cpux PRIVATE -Wall -Wextra)
target_link_libraries(tier0n-cpux PRIVATE tier0n_cpux tier0n_cpux8 tier0n_cpux10 tier0n_cpux_s32 tier0n_cpux_s16 tier0n_cpux_nm tier0n_g2_model tier0n_cpu tier0n_judge pld_perf_pdl)
set_target_properties(tier0n-cpux PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# the same with cycle counters in the coverage phase (profiling only; x86)
pld_library(tier0n_cpux_prof SOURCES src/cpux.cpp src/lanes.cpp src/flat.cpp PUBLIC_DEPS pld_render_tier0 tier0n_cpu tier0n_judge)
target_include_directories(tier0n_cpux_prof PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
                           PRIVATE "${CMAKE_SOURCE_DIR}/spikes/tier0n/g2/src")
target_compile_definitions(tier0n_cpux_prof PRIVATE CPUX_PROF=1)
add_executable(tier0n-cpux-prof tools/main.cpp)
target_link_libraries(tier0n-cpux-prof PRIVATE tier0n_cpux_prof tier0n_cpux8 tier0n_cpux10 tier0n_cpux_s32 tier0n_cpux_s16 tier0n_cpux_nm tier0n_g2_model tier0n_cpu tier0n_judge pld_perf_pdl)
set_target_properties(tier0n-cpux-prof PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# the mixed row: G2 on the GPU and the executor on the cores in one render (tools/mixed.cpp); the CPU path needs G2's
# upload_records (the composite-only entry over records written elsewhere)
add_executable(tier0n-mixed tools/mixed.cpp)
target_compile_options(tier0n-mixed PRIVATE -Wall -Wextra)
target_link_libraries(tier0n-mixed PRIVATE tier0n_cpux tier0n_g2 tier0n_g2_model tier0n_cpu tier0n_judge pld_perf_pdl
                                           pld_render_tier0)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/spikes/tier0n/g2/src/g2.h")
file(READ "${CMAKE_SOURCE_DIR}/spikes/tier0n/g2/src/g2.h" _g2h)
string(FIND "${_g2h}" "upload_records" _g2up)
if(NOT _g2up EQUAL -1)
  target_compile_definitions(tier0n-mixed PRIVATE G2_HAS_UPLOAD_RECORDS=1)
endif()
set_target_properties(tier0n-mixed PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
