# The layer's CPU tests: no device, no `gpu` label (they run in `unit` and `unit-sanitize`).
set(_t "${CMAKE_CURRENT_SOURCE_DIR}")

pld_test(pld_gpu_pass_graph_test SOURCES pass_graph_test.cpp DEPS pld_gpu)
target_compile_options(pld_gpu_pass_graph_test PRIVATE ${_pld_gpu_prefix_map})

# DeviceFacts::msaa's refusals, on the trace devices (the stated direction is the battery's).
pld_test(pld_gpu_msaa_test SOURCES msaa_test.cpp DEPS pld_gpu_trace)
target_compile_options(pld_gpu_msaa_test PRIVATE ${_pld_gpu_prefix_map})

# A tile stage's refusals, on the trace devices (the stated direction is the battery's).
pld_test(pld_gpu_tile_test SOURCES tile_test.cpp DEPS pld_gpu_trace)
target_compile_options(pld_gpu_tile_test PRIVATE ${_pld_gpu_prefix_map})

pld_test(pld_gpu_derive_test SOURCES derive_test.cpp DEPS pld_gpu)
target_compile_options(pld_gpu_derive_test PRIVATE ${_pld_gpu_prefix_map})

pld_test(pld_gpu_core_test SOURCES core_test.cpp room_model.cpp queue_memory_test.cpp brackets_test.cpp pools_test.cpp cache_file_test.cpp product_memory_test.cpp DEPS pld_gpu_trace)
target_compile_options(pld_gpu_core_test PRIVATE ${_pld_gpu_prefix_map})
# The frame pool's room model is an entry of its own (the same binary, filtered), so the balancer places it apart; the
# main entry leaves it out. It runs the gate's named worlds and sub-family (room_model.cpp, PALLADION_ROOM_MODEL; "family" and then
# "stamp" close every generated class, sharded, on an engineering host). Not under the sanitizers: it exercises pure functions and
# test code, and the device code it stands for runs there in the walk and the named cases.
# Its stamp's guard (TheNeedModelsWholeWorldStampMatchesItsSources) reads the sources it digests.
pld_source_paths(room_model.cpp PLD_SOURCE_DIR=${CMAKE_SOURCE_DIR})
set(_pld_need_model "FramePool.TheRoomModelHoldsLivenessOverItsWorlds")
set_tests_properties(pld_gpu_core_test PROPERTIES ENVIRONMENT "GTEST_FILTER=-${_pld_need_model}")
if(NOT PALLADION_SANITIZE AND NOT PALLADION_THREAD_SANITIZE)
  add_test(NAME pld_gpu_core_model_test COMMAND pld_gpu_core_test --gtest_filter=${_pld_need_model})
  set_tests_properties(pld_gpu_core_model_test PROPERTIES PROCESSORS 8)
else()
  # Under the sanitizers, a smoke of the same model code on L1's worlds alone: it proves nothing about closure; it
  # shows the checker's own state store and threads rely on no undefined behaviour.
  add_test(NAME pld_gpu_core_model_smoke COMMAND pld_gpu_core_test --gtest_filter=${_pld_need_model})
  set_tests_properties(pld_gpu_core_model_smoke PROPERTIES PROCESSORS 8 ENVIRONMENT "PALLADION_ROOM_MODEL=smoke")
endif()

# Slots that share memory: the placement, and that need and record agree on it.
pld_test(pld_gpu_lives_test SOURCES lives_test.cpp DEPS pld_gpu_trace)
target_compile_options(pld_gpu_lives_test PRIVATE ${_pld_gpu_prefix_map})

# A generated module holds the code the shader tool wrote, whole, and a damaged one is refused; a pipeline gets its entry's part.
pld_test(pld_gpu_packed_module_test SOURCES packed_module_test.cpp DEPS pld_gpu pld_gpu_battery_shaders)
target_compile_options(pld_gpu_packed_module_test PRIVATE ${_pld_gpu_prefix_map})
pld_source_paths(packed_module_test.cpp PLD_BATTERY_CODE=${CMAKE_BINARY_DIR}/shaders/gpu/pld_gpu_battery_shaders)

# Acceleration structures' refusals, identity and memory (rays_test.cpp).
pld_test(pld_gpu_rays_test SOURCES rays_test.cpp DEPS pld_gpu_trace)
target_compile_options(pld_gpu_rays_test PRIVATE ${_pld_gpu_prefix_map})

# The symbolic checker: a model of what each API's dependencies mean (sync_model.*, ported from cpp/rhi's, not linked),
# judging what each lowering records over seeded random scenarios.
# It also judges the battery's mutation arm's generated graphs (battery/differential.cpp), hence the battery's library.
pld_test(pld_gpu_symcheck_test SOURCES symcheck_test.cpp symcheck_witness.cpp sync_model.cpp battery/differential.cpp
  DEPS pld_gpu_testkit pld_gpu_battery_shaders)
target_compile_options(pld_gpu_symcheck_test PRIVATE ${_pld_gpu_prefix_map})

# The core battery (the plan's M2): run by the gpu-battery job (ci/jobs.d/n2.toml) through
# cpp/gpu/testkit/run_battery.sh, one process per executor, each under its validation. Not a ctest: it needs a GPU and
# its validation environment, and the MacBook runs no GPU program.
set(_classic_spv "${CMAKE_CURRENT_BINARY_DIR}/battery/classic.spv")
set(_classic_h "${CMAKE_CURRENT_BINARY_DIR}/battery/include/classic_spirv.h")
add_custom_command(OUTPUT "${_classic_h}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/battery/include"
  COMMAND "${PLD_SLANGC}" "${_t}/battery/classic.slang" -target spirv -entry main -stage compute -o "${_classic_spv}"
  COMMAND "${CMAKE_COMMAND}" -DIN=${_classic_spv} -DOUT=${_classic_h} -P "${_t}/battery/embed.cmake"
  DEPENDS "${_t}/battery/classic.slang" "${_t}/battery/embed.cmake"
  COMMENT "slangc classic.slang (the validation control's classic descriptor kernel)"
  VERBATIM)
# M3's cases: ownership across graphs, budget, refusal and faults; and #343's named cases, whose lowered shapes are
# asserted with no device (so the flow ctests check them on the CPU) before their bytes are compared on a GPU.
set(_pld_gpu_battery_m3 battery/products_test.cpp battery/frames_test.cpp battery/budget_test.cpp battery/recording_test.cpp battery/steady_test.cpp battery/rate_test.cpp
  battery/refusal_test.cpp battery/errors_test.cpp battery/encoder_cost_test.cpp battery/upload_cost_test.cpp battery/executor_test.cpp
  battery/copy_order_343_test.cpp battery/kernel_probe_test.cpp battery/delivery_test.cpp battery/msaa_test.cpp
  battery/indexed_test.cpp battery/rays_test.cpp battery/tile_test.cpp battery/export_test.cpp battery/import_test.cpp battery/queue_memory_test.cpp)
add_executable(pld_gpu_battery
  battery/basics_test.cpp battery/differential.cpp battery/differential_test.cpp battery/mutations_test.cpp battery/assumptions_test.cpp
  battery/hang_rule_test.cpp battery/validation_test.cpp battery/submission_test.cpp battery/hang_test.cpp battery/sched_test.cpp
  battery/vk_copy_order_test.cpp battery/guard_test.cpp battery/verdicts.cpp symcheck_witness.cpp sync_model.cpp ${_pld_gpu_battery_m3}
  "${_classic_h}")
target_include_directories(pld_gpu_battery PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/battery/include")
# Vulkan structures are initialised as {sType} with the rest zeroed.
set_source_files_properties(battery/validation_test.cpp battery/vk_copy_order_test.cpp
  PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
target_compile_options(pld_gpu_battery PRIVATE -Wall -Wextra ${_pld_gpu_prefix_map})
target_link_libraries(pld_gpu_battery PRIVATE pld_gpu_testkit pld_gpu_battery_shaders Vulkan::Vulkan GTest::gtest_main
  pld_gpu_test_guard)
# A formula's functions on a device against the processor's, word for word (shaders/formula). Run through
# cpp/gpu/testkit/run_battery.sh, never by ctest (job formula-words, ci/jobs.d/n1.toml).
add_executable(pld_formula_gpu_test formula_gpu_test.cpp)
target_compile_options(pld_formula_gpu_test PRIVATE -Wall -Wextra ${_pld_gpu_prefix_map})
target_link_libraries(pld_formula_gpu_test PRIVATE pld_formula pld_formula_check_shaders pld_gpu_testkit pld_gpu_battery_shaders
  GTest::gtest_main pld_gpu_test_guard)

# battery/import_test.cpp's consumer: a pixel-buffer pool's IOSurfaces, read by the CPU.
set(_pld_import_frameworks "")
if(APPLE)
  set(_pld_import_frameworks "-framework CoreVideo" "-framework IOSurface" "-framework CoreFoundation")
endif()
target_link_libraries(pld_gpu_battery PRIVATE ${_pld_import_frameworks})

# The other API of battery/export_test.cpp: CUDA, loaded from the driver at run time through FFmpeg's nv-codec-headers.
if(NOT APPLE)
  find_path(PLD_FFNVCODEC_INCLUDE ffnvcodec/dynlink_loader.h)
  if(PLD_FFNVCODEC_INCLUDE)
    target_include_directories(pld_gpu_battery SYSTEM PRIVATE "${PLD_FFNVCODEC_INCLUDE}")
    target_compile_definitions(pld_gpu_battery PRIVATE PLD_GPU_BATTERY_CUDA=1)
    target_link_libraries(pld_gpu_battery PRIVATE ${CMAKE_DL_LIBS})
  endif()
endif()

# The archive child (macOS): one device with the pipeline cache, under a bundle identifier of its own, so
# PipelineCache.ASerialiseInAPrivateCacheFolderIsCounted counts what a serialisation leaves in Apple's cache folder of
# that identifier alone (N3's graph-cost-coldcache's mechanism). Beside the battery binary, which runs it.
if(APPLE)
  set(_pld_archive_plist "${CMAKE_CURRENT_BINARY_DIR}/pld-gpu-archive-child.plist")
  file(WRITE "${_pld_archive_plist}" [=[<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleIdentifier</key>
  <string>org.palladion.gpu-archive-child</string>
  <key>CFBundleName</key>
  <string>pld-gpu-archive-child</string>
  <key>CFBundleInfoDictionaryVersion</key>
  <string>6.0</string>
</dict>
</plist>
]=])
  add_executable(pld-gpu-archive-child battery/archive_child.cpp)
  target_compile_options(pld-gpu-archive-child PRIVATE -Wall -Wextra ${_pld_gpu_prefix_map})
  target_link_libraries(pld-gpu-archive-child PRIVATE pld_gpu_testkit pld_gpu_battery_shaders GTest::gtest)
  target_link_options(pld-gpu-archive-child PRIVATE "LINKER:-sectcreate,__TEXT,__info_plist,${_pld_archive_plist}")
  set_target_properties(pld-gpu-archive-child PROPERTIES LINK_DEPENDS "${_pld_archive_plist}")
  # Signed again (ad hoc) under the same identifier, so the signature binds the embedded Info.plist.
  add_custom_command(TARGET pld-gpu-archive-child POST_BUILD
    COMMAND codesign --force --sign - --identifier org.palladion.gpu-archive-child "$<TARGET_FILE:pld-gpu-archive-child>"
    VERBATIM)
  add_dependencies(pld_gpu_battery pld-gpu-archive-child)
endif()

# run_battery.sh's executor selection, with a stand-in binary (no GPU).
add_test(NAME pld_gpu_run_battery_test COMMAND bash "${_t}/../testkit/run_battery_test.sh")

# The testkit's trap reporter (PALLADION_GPU_TRAP_REPORT), on a probe that dies by a trap instruction (no GPU). Its
# symbols exported, so the reporter names the probe's function on Linux too.
add_executable(pld-gpu-trap-probe ../testkit/trap_probe.cpp)
target_link_libraries(pld-gpu-trap-probe PRIVATE pld_gpu_testkit)
set_target_properties(pld-gpu-trap-probe PROPERTIES ENABLE_EXPORTS ON)
add_test(NAME pld_gpu_trap_report_test COMMAND bash "${_t}/../testkit/trap_report_test.sh" $<TARGET_FILE:pld-gpu-trap-probe>)

# The battery's graphs on the CPU: every graph the differential generator makes is valid and records whole on the
# trace device of each class (no GPU; a ctest in unit and unit-sanitize).
pld_test(pld_gpu_battery_graphs_test SOURCES battery/graphs_test.cpp battery/differential.cpp
  DEPS pld_gpu_testkit pld_gpu_battery_shaders)
target_compile_options(pld_gpu_battery_graphs_test PRIVATE ${_pld_gpu_prefix_map})

# The battery's flows on the CPU (no GPU; ctests in unit and unit-sanitize): M3's cases and the differential
# generator's run on a trace device of each class whose submissions complete on their own (testkit's executors
# trace-apple and trace-vulkan), so their recordings, submissions, refusals, outcomes, hooks and memory are exercised
# before a GPU's time is spent; nothing a kernel would compute is checked there; and the battery's verdicts
# (battery/verdicts.h) on figures devices gave. flow_main.cpp forces a trace executor:
# this binary never opens a GPU.
add_executable(pld_gpu_battery_flow battery/flow_main.cpp battery/differential.cpp battery/differential_test.cpp
  battery/testkit_test.cpp battery/verdicts.cpp battery/verdicts_test.cpp symcheck_witness.cpp sync_model.cpp ${_pld_gpu_battery_m3})
target_compile_options(pld_gpu_battery_flow PRIVATE -Wall -Wextra ${_pld_gpu_prefix_map})
target_link_libraries(pld_gpu_battery_flow PRIVATE pld_gpu_testkit pld_gpu_battery_shaders GTest::gtest
  ${_pld_import_frameworks})
foreach(_cls apple vulkan)
  add_test(NAME pld_gpu_battery_flow_${_cls} COMMAND pld_gpu_battery_flow)
  set_tests_properties(pld_gpu_battery_flow_${_cls} PROPERTIES
    ENVIRONMENT "PALLADION_GPU_EXECUTOR=trace-${_cls}")
  # The same with frames in flight in the queue's memory.
  add_test(NAME pld_gpu_battery_flow_${_cls}_queue COMMAND pld_gpu_battery_flow)
  set_tests_properties(pld_gpu_battery_flow_${_cls}_queue PROPERTIES
    ENVIRONMENT "PALLADION_GPU_EXECUTOR=trace-${_cls};PALLADION_GPU_QUEUE_MEMORY=1")
endforeach()
# Executor.SaysItRunsKernels red on a device that says it runs none, under the variable run_battery.sh sets: the trace
# device is that stand-in. The case's failure text is what passes this test (its exit is the failure's).
add_test(NAME pld_gpu_battery_executor_says_no_kernels COMMAND pld_gpu_battery_flow --gtest_filter=Executor.SaysItRunsKernels)
set_tests_properties(pld_gpu_battery_executor_says_no_kernels PROPERTIES
  ENVIRONMENT "PALLADION_GPU_EXECUTOR=trace-apple;PALLADION_GPU_EXECUTOR_RUNS_KERNELS=1"
  PASS_REGULAR_EXPRESSION "its device says it runs none.*\\[  FAILED  \\] Executor\\.SaysItRunsKernels")

# pld-gpu-digest: digests of the generator window's shapes, derivations and lowerings and of the trace device's upload
# dependencies, compared between two heads (evidence that a change left the existing forms untouched); not a test.
add_executable(pld-gpu-digest "${_t}/../tools/pld_gpu_digest.cpp" battery/differential.cpp)
target_compile_options(pld-gpu-digest PRIVATE -Wall -Wextra ${_pld_gpu_prefix_map})
target_link_libraries(pld-gpu-digest PRIVATE pld_gpu_testkit pld_gpu_battery_shaders GTest::gtest)
set_target_properties(pld-gpu-digest PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The recording's life cycle, checked exhaustively to a stated bound on the trace device (the plan's M3 item): every
# sequence of each small world's operations up to its depth, each operation's outcome predicted by a model written from
# gpu.h, each sequence closed and judged by the symbolic checker. PALLADION_LIFECYCLE_DEPTH moves the depth
# (lifecycle_test.cpp says how).
pld_test(pld_gpu_lifecycle_test SOURCES lifecycle_test.cpp sync_model.cpp DEPS pld_gpu_trace)
target_compile_options(pld_gpu_lifecycle_test PRIVATE ${_pld_gpu_prefix_map})
set_tests_properties(pld_gpu_lifecycle_test PROPERTIES TIMEOUT 1800)  # 493 s on a slow hosted runner
