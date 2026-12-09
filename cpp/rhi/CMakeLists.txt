# cpp/rhi/ — owner K2 (C1 FD2, FD7): the RHI interface (include/palladion/rhi)
# and its two backends, Vulkan 1.3 everywhere (KosmicKrisp on macOS) and
# Metal 4 on macOS.
find_package(Vulkan REQUIRED)

set(_rhi_sources src/common.cpp src/frames.cpp src/vulkan/device_vk.cpp)
if(APPLE)
  list(APPEND _rhi_sources src/metal/device_mtl.mm)
endif()
pld_library(pld_rhi SOURCES ${_rhi_sources} PUBLIC_DEPS Vulkan::Vulkan)  # public: palladion/rhi/vulkan/native.h
# Vulkan structures are initialised as {sType} with the rest zeroed.
set_source_files_properties(src/vulkan/device_vk.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
if(APPLE)
  set_source_files_properties(src/metal/device_mtl.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(pld_rhi PUBLIC "-framework Metal" "-framework Foundation" "-framework IOSurface")
endif()

# Diagnostics (__FILE__ in assertions and checks) name paths relative to the
# checkout: the repository and its job logs are public.
target_compile_options(pld_rhi PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")

# The rules both backends share, without a GPU.
pld_test(pld_rhi_rules_test SOURCES tests/rules_test.cpp DEPS pld_rhi)
target_compile_options(pld_rhi_rules_test PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
# Derived synchronisation, without a GPU.
pld_test(pld_rhi_sync_test SOURCES tests/sync_test.cpp tests/sync_model.cpp tests/sync_check_test.cpp DEPS pld_rhi)
target_compile_options(pld_rhi_sync_test PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")

add_subdirectory(tests/battery)

# The Vulkan drivers stay loaded between devices (a GPU test, in a process of its own).
pld_test(pld_rhi_driver_pin_test SOURCES tests/pin/driver_pin_test.cpp DEPS pld_rhi LABELS gpu)

# Pass variants and the render preset (FD8): resolution and the preset key, which needs K1's schema and canonical hash.
pld_library(pld_rhi_preset SOURCES src/preset.cpp PUBLIC_DEPS pld_rhi pld_ir)
pld_test(pld_rhi_preset_test SOURCES tests/preset_test.cpp DEPS pld_rhi_preset)
target_compile_options(pld_rhi_preset PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_compile_options(pld_rhi_preset_test PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
# The renderer's registry (Tier 1's variants, through K6's testing library, defined by a later directory) resolves
# under the built-in "shared" preset on both backends, without a GPU.
pld_test(pld_rhi_shared_preset_test SOURCES tests/shared_preset_test.cpp DEPS pld_rhi_preset pld_render_frame_testing)
target_compile_options(pld_rhi_shared_preset_test PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")

# The Metal backend's autorelease pools: frames recorded from a thread with no pool leave nothing autoreleased
# behind, on that thread or the backend's own (a GPU test; Metal only).
if(APPLE)
  pld_shader_library(pld_rhi_pools_shaders NAMESPACE palladion::rhi::pools SOURCES tests/pools/pools.slang)
  pld_test(pld_rhi_pools_test SOURCES tests/pools/pools_test.cpp DEPS pld_rhi_pools_shaders LABELS gpu)
  target_compile_options(pld_rhi_pools_test PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
  target_link_libraries(pld_rhi_pools_test PRIVATE "-framework CoreFoundation")
  # Under the debug layer each pass binds through an argument table of its own (a GPU test; Metal only).
  pld_test(pld_rhi_debug_tables_test SOURCES tests/tables/debug_tables_test.mm DEPS pld_rhi LABELS gpu)
  target_compile_options(pld_rhi_debug_tables_test PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
  set_source_files_properties(tests/tables/debug_tables_test.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(pld_rhi_debug_tables_test PRIVATE "-framework Metal")
endif()

# pld-frame-measure: a measurement tool, not a test (ctest does not run it): GPU time and synchronisation counts per
# frame of the frame entry point, to compare synchronisation rules on real frames (tests/measure/pld_frame_measure.cpp).
# Its renderer libraries are defined by later directories (K6's, K4's); a target named before it is defined resolves.
add_executable(pld-frame-measure tests/measure/pld_frame_measure.cpp)
target_compile_options(pld-frame-measure PRIVATE -Wall -Wextra)
target_link_libraries(pld-frame-measure PRIVATE pld_render_frame_testing pld_closedform_k6 pld_closedform_s3)
set_target_properties(pld-frame-measure PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
