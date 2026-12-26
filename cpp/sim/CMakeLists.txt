# cpp/sim/ — simulations: what a run is, its names, the store's list and the loop (P3; docs/doperpowers/specs/2026-12-25-bakes.md),
# and the solvers behind it.

# A run's name holds its solver's own text, or a repaired solver would leave the cloth that the old one made.
function(pld_solver_text out)  # the hash of what stands in the directories
  set(hashes "")
  foreach(dir IN LISTS ARGN)
    file(GLOB files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/${dir}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${files})
    foreach(file IN LISTS files)
      file(SHA256 "${file}" hash)
      string(APPEND hashes "${hash}")
    endforeach()
  endforeach()
  string(SHA256 all "${hashes}")
  set(${out} "${all}" PARENT_SCOPE)
endfunction()
pld_solver_text(PLD_CLOTH_HASH "cloth/*")
pld_solver_text(PLD_GAS_HASH "gas/*" "cloth/card.*")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen/palladion/sim/solver_text.h"
  CONTENT "#pragma once\nnamespace palladion::sim {\ninline constexpr char kClothText[] = \"cloth/1 @PLD_CLOTH_HASH@\", kGasText[] = \"gas/1 @PLD_GAS_HASH@\";\n}\n" @ONLY)

pld_library(pld_sim
  SOURCES src/run.cpp src/cloth/card.cpp src/cloth/cloth.cpp src/cloth/tiles.cpp src/gas/bricks.cpp src/gas/distances.cpp src/gas/gas.cpp
  DEPS pld_curve pld_sim_shaders
  PUBLIC_DEPS pld_ir pld_gpu)
target_include_directories(pld_sim PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen")

pld_test(pld_sim_run_test SOURCES tests/run_test.cpp DEPS pld_sim)
# A flag on the card: the same bits in one go, stopped and gone on with, and with what nobody wrote filled.
pld_test(pld_sim_cloth_gpu_test SOURCES tests/cloth_gpu_test.cpp DEPS pld_sim pld_gpu_testkit LABELS gpu)
pld_test(pld_sim_cloth_test SOURCES tests/cloth_test.cpp DEPS pld_sim)
pld_test(pld_sim_gas_test SOURCES tests/gas_test.cpp DEPS pld_sim)
pld_test(pld_sim_gas_gpu_test SOURCES tests/gas_gpu_test.cpp DEPS pld_sim pld_gpu_testkit LABELS gpu)
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_sim_cloth_gpu_test pld_sim_gas_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
# A cloth from a file of numbers, for measuring and for looking at it beside the study's (docs/doperpowers/ledgers/2026-12-25-cloth-study).
add_executable(pld_sim_cloth EXCLUDE_FROM_ALL tools/pld_sim_cloth.cpp)
target_link_libraries(pld_sim_cloth PRIVATE pld_sim)
# A smoke by a scene's name, for the same (docs/doperpowers/ledgers/2026-12-26-smoke-study).
add_executable(pld_sim_gas EXCLUDE_FROM_ALL tools/pld_sim_gas.cpp)
target_link_libraries(pld_sim_gas PRIVATE pld_sim)
