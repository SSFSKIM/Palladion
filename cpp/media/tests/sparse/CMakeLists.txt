pld_test(pld_sparse_plan_test SOURCES plan_test.cpp DEPS pld_gpu pld_ir pld_render_tier0_overlay)

set(oracle "${CMAKE_SOURCE_DIR}/shaders/media/convert.slang")
set(reader "${CMAKE_CURRENT_BINARY_DIR}/reader.slang")
set(scatter "${CMAKE_CURRENT_BINARY_DIR}/scatter.slang")
add_custom_command(OUTPUT "${reader}" "${scatter}"
  COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/bind.py" "${oracle}" "${reader}" "${scatter}"
  DEPENDS bind.py "${oracle}" VERBATIM)
pld_gpu_shader_library(pld_sparse_video_shaders NAMESPACE palladion::sparse::sh
  SOURCES "${reader}" "${scatter}" "${CMAKE_CURRENT_SOURCE_DIR}/paint.slang")
add_executable(pld-sparse-video video.cpp)
target_compile_options(pld-sparse-video PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld-sparse-video PRIVATE pld_sparse_video_shaders pld_gpu_testkit pld_gpu_test_guard
  pld_media GTest::gtest_main)
set_target_properties(pld-sparse-video PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

pld_gpu_shader_library(pld_sparse_finish NAMESPACE palladion::sparse::finish NO_CONTRACT
  SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/finish.slang")
target_sources(pld-sparse-video PRIVATE joined.cpp)
target_include_directories(pld-sparse-video PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/overlay2d/tests/pq_y5")
target_link_libraries(pld-sparse-video PRIVATE pld_sparse_finish pld_overlay2d pld_overlay2d_shaders
  pld_motion_shaders pld_perf_pdl)

target_sources(pld-sparse-video PRIVATE flight.cpp)
target_link_libraries(pld-sparse-video PRIVATE pld_eval pld_render_tier0_overlay pld_render_tier1)
set_source_files_properties(flight.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

option(PLD_PRIVATE_WORKER "Build the private Worker delivery probe in pld-sparse-video" OFF)
if(PLD_PRIVATE_WORKER)
  include(worker/worker.cmake)
  target_link_libraries(pld-sparse-video PRIVATE pq-worker)
  target_compile_definitions(pld-sparse-video PRIVATE PLD_PRIVATE_WORKER=1)
endif()

option(PLD_PRIVATE_BOUND "Use pinned CPU FFV1 bridge in private Worker experiments" OFF)
if(PLD_PRIVATE_BOUND)
  if(NOT PLD_PRIVATE_WORKER)
    message(FATAL_ERROR "PLD_PRIVATE_BOUND requires PLD_PRIVATE_WORKER")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/../delivery/bridge.c")
  file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/../delivery/bridge.c" bridge)
  if(NOT bridge STREQUAL "a79f8fd458d9484e031da2056260478a3e47f22016c2d776eaccde783886bbfc")
    message(FATAL_ERROR "Use the pinned c940cd9fb bridge from SCREEN.md")
  endif()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(BOUND REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil)
  add_library(pq-bound STATIC EXCLUDE_FROM_ALL bound.c packet_bank.c lag.c)
  target_compile_options(pq-bound PRIVATE -Wall -Wextra -Werror)
  target_link_libraries(pq-bound PRIVATE PkgConfig::BOUND)
  target_link_libraries(pld-sparse-video PRIVATE pq-bound)
  target_compile_definitions(pld-sparse-video PRIVATE PLD_PRIVATE_BOUND=1)
endif()

if(PLD_PRIVATE_WORKER)
  add_executable(pq-bands EXCLUDE_FROM_ALL bands.cpp)
  target_link_libraries(pq-bands PRIVATE pq-worker)
  target_compile_options(pq-bands PRIVATE -Wall -Wextra)
  set_target_properties(pq-bands PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

if(PLD_PRIVATE_WORKER)
  add_executable(pq-cold EXCLUDE_FROM_ALL cold.cpp)
  target_link_libraries(pq-cold PRIVATE pq-worker)
  target_compile_options(pq-cold PRIVATE -Wall -Wextra)
  set_target_properties(pq-cold PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

if(PLD_PRIVATE_WORKER)
  add_executable(pq-observe EXCLUDE_FROM_ALL observe.cpp)
  target_link_libraries(pq-observe PRIVATE pq-worker)
  target_compile_options(pq-observe PRIVATE -Wall -Wextra)
  set_target_properties(pq-observe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()
