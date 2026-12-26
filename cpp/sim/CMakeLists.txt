# cpp/sim/ — simulations: what a run is, its names, the store's list and the loop (P3; docs/doperpowers/specs/2026-12-25-bakes.md),
# and the solvers behind it.

# A run's name holds its solver's own text, or a repaired solver would leave the cloth that the old one made.
file(GLOB PLD_CLOTH_TEXT CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/cloth/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PLD_CLOTH_TEXT})
set(PLD_CLOTH_HASHES "")
foreach(file IN LISTS PLD_CLOTH_TEXT)
  file(SHA256 "${file}" hash)
  string(APPEND PLD_CLOTH_HASHES "${hash}")
endforeach()
string(SHA256 PLD_CLOTH_HASH "${PLD_CLOTH_HASHES}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen/palladion/sim/solver_text.h"
  CONTENT "#pragma once\nnamespace palladion::sim {\ninline constexpr char kClothText[] = \"cloth/1 @PLD_CLOTH_HASH@\";\n}\n" @ONLY)

pld_library(pld_sim
  SOURCES src/run.cpp src/cloth/card.cpp src/cloth/cloth.cpp src/cloth/tiles.cpp
  DEPS pld_curve pld_sim_shaders
  PUBLIC_DEPS pld_ir pld_gpu)
target_include_directories(pld_sim PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen")

pld_test(pld_sim_run_test SOURCES tests/run_test.cpp DEPS pld_sim)
# A flag on the card: the same bits in one go, stopped and gone on with, and with what nobody wrote filled.
pld_test(pld_sim_cloth_gpu_test SOURCES tests/cloth_gpu_test.cpp DEPS pld_sim pld_gpu_testkit LABELS gpu)
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_sim_cloth_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
# A cloth from a file of numbers, for measuring and for looking at it beside the study's (docs/doperpowers/ledgers/2026-12-25-cloth-study).
add_executable(pld_sim_cloth EXCLUDE_FROM_ALL tools/pld_sim_cloth.cpp)
target_link_libraries(pld_sim_cloth PRIVATE pld_sim)
