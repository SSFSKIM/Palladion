# cpp/sim/ — simulations: what a run is, its names, the store's list and the loop (P3; docs/doperpowers/specs/2026-12-25-bakes.md),
# and the solvers behind it.

# A run's name holds its solver's own text, with what writes its samples down and what compiled both, or a repaired solver would
# leave the cloth that the old one made. No machine, card or driver is in it: those a run may change on its way.
function(pld_solver_text out)  # the hash of these files of cpp/
  set(hashes "")
  foreach(dir IN LISTS ARGN)
    file(GLOB files CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/cpp/${dir}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${files})
    foreach(file IN LISTS files)
      file(SHA256 "${file}" hash)
      string(APPEND hashes "${hash}")
    endforeach()
  endforeach()
  string(SHA256 all "${hashes}")
  set(${out} "${all}" PARENT_SCOPE)
endfunction()
set(PLD_COMPILER "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
pld_solver_text(PLD_CLOTH_HASH "sim/src/cloth/*" "ir/include/palladion/ir/shape_block.h")
pld_solver_text(PLD_GAS_HASH "sim/src/gas/*" "sim/src/cloth/card.*" "ir/include/palladion/ir/field_block.h" "ir/src/field_block.cpp")
pld_solver_text(PLD_STIFF_HASH "sim/src/stiff/*" "sim/src/cloth/card.*" "sim/src/gas/distances.*")
pld_solver_text(PLD_LIQUID_HASH "sim/src/liquid/*" "sim/src/cloth/card.*" "sim/src/gas/shapes.*" "sim/src/gas/distances.*")
pld_solver_text(PLD_TOGETHER_HASH "sim/src/together/*")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen/palladion/sim/solver_text.h"
  CONTENT "#pragma once\nnamespace palladion::sim {\ninline constexpr char kClothText[] = \"cloth/1 @PLD_CLOTH_HASH@ @PLD_COMPILER@\", kGasText[] = \"gas/1 @PLD_GAS_HASH@ @PLD_COMPILER@\", kStiffText[] = \"stiff/1 @PLD_STIFF_HASH@ @PLD_COMPILER@\", kLiquidText[] = \"liquid/1 @PLD_LIQUID_HASH@ @PLD_COMPILER@\", kTogetherText[] = \"together/1 @PLD_TOGETHER_HASH@ @PLD_COMPILER@\";\n}\n" @ONLY)

pld_library(pld_sim
  SOURCES src/run.cpp src/cloth/card.cpp src/cloth/cloth.cpp src/cloth/tiles.cpp src/cloth/worn.cpp src/gas/bricks.cpp src/gas/distances.cpp src/gas/gas.cpp src/gas/shapes.cpp src/liquid/liquid.cpp src/liquid/start.cpp src/stiff/solid.cpp src/stiff/stiff.cpp src/together/afloat.cpp src/together/together.cpp
  DEPS pld_curve pld_sim_shaders
  PUBLIC_DEPS pld_ir pld_gpu)
target_include_directories(pld_sim PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen")

pld_test(pld_sim_run_test SOURCES tests/run_test.cpp DEPS pld_sim)
# A flag on the card: the same bits in one go, stopped and gone on with, and with what nobody wrote filled.
pld_test(pld_sim_cloth_gpu_test SOURCES tests/cloth_gpu_test.cpp DEPS pld_sim pld_gpu_testkit LABELS gpu)
pld_test(pld_sim_cloth_test SOURCES tests/cloth_test.cpp DEPS pld_sim)
pld_test(pld_sim_gas_test SOURCES tests/gas_test.cpp DEPS pld_sim)
pld_test(pld_sim_gas_gpu_test SOURCES tests/gas_gpu_test.cpp DEPS pld_sim pld_gpu_testkit LABELS gpu)
pld_test(pld_sim_liquid_test SOURCES tests/liquid_test.cpp DEPS pld_sim)
pld_test(pld_sim_liquid_sea_gpu_test SOURCES tests/liquid_sea_gpu_test.cpp DEPS pld_sim pld_gpu_testkit LABELS gpu)
pld_test(pld_sim_liquid_gpu_test SOURCES tests/liquid_gpu_test.cpp DEPS pld_sim pld_gpu_testkit LABELS gpu)
pld_test(pld_sim_afloat_gpu_test SOURCES tests/afloat_gpu_test.cpp DEPS pld_sim pld_gpu_testkit LABELS gpu)
pld_test(pld_sim_stiff_test SOURCES tests/stiff_test.cpp DEPS pld_sim)
pld_test(pld_sim_stiff_gpu_test SOURCES tests/stiff_gpu_test.cpp DEPS pld_sim pld_gpu_testkit LABELS gpu)
pld_test(pld_sim_together_gpu_test SOURCES tests/together_gpu_test.cpp DEPS pld_sim pld_gpu_testkit LABELS gpu)
if(APPLE)  # Metal reads its validation switches when the process starts
  # A liquid's small cases once more with the shader checks: of the large ones they make a commit longer than Metal lets it be, now and then.
  add_test(NAME pld_sim_liquid_small_gpu_test COMMAND pld_sim_liquid_gpu_test
    --gtest_filter=Liquid.ItStandsStillAndLevel:Liquid.WhatFallsForeverIsLetGo:Liquid.ATapThatDripsForgetsNoneOfItWhereItStops:Liquid.AThreadOfHoneyIsOneHoweverThin)
  set_tests_properties(pld_sim_liquid_small_gpu_test PROPERTIES LABELS gpu)
  set_tests_properties(pld_sim_liquid_small_gpu_test pld_sim_stiff_gpu_test pld_sim_afloat_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
  # The API's checks alone: beside the shader checks they allow a kernel half its group memory, and clothFind and gasFlow take more; a liquid's
  # large cases are as above.
  set_tests_properties(pld_sim_liquid_gpu_test pld_sim_liquid_sea_gpu_test pld_sim_cloth_gpu_test pld_sim_gas_gpu_test pld_sim_together_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=0;MTL_DEBUG_LAYER_ERROR_MODE=assert;PALLADION_GPU_API_VALIDATION_ONLY=1")
endif()
# A cloth from a file of numbers, for measuring and for looking at it beside the study's (docs/doperpowers/ledgers/2026-12-25-cloth-study).
add_executable(pld_sim_cloth EXCLUDE_FROM_ALL tools/pld_sim_cloth.cpp)
target_link_libraries(pld_sim_cloth PRIVATE pld_sim)
# A smoke by a scene's name, for the same (docs/doperpowers/ledgers/2026-12-26-smoke-study).
add_executable(pld_sim_gas EXCLUDE_FROM_ALL tools/pld_sim_gas.cpp)
target_link_libraries(pld_sim_gas PRIVATE pld_sim)
# A liquid by a scene's name (docs/doperpowers/ledgers/2026-12-27-liquid-study.md).
add_executable(pld_sim_liquid EXCLUDE_FROM_ALL tools/pld_sim_liquid.cpp)
target_link_libraries(pld_sim_liquid PRIVATE pld_sim)
# Stiff bodies from a file that the study's program writes, for looking at them beside its own (docs/doperpowers/ledgers/2026-12-27-stiff-study).
add_executable(pld_sim_stiff EXCLUDE_FROM_ALL tools/pld_sim_stiff.cpp)
target_link_libraries(pld_sim_stiff PRIVATE pld_sim)
