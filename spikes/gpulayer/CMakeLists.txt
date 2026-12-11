# spikes/gpulayer/ — spike B of the architecture revision (2026-12-10): the GPU layer prototype, its backends, today's
# 2D passes ported onto it, and the frame-production harness. Added by the top-level CMakeLists.txt on the spike branch
# only (spike/gpu-layer, never pushed).
find_package(Vulkan REQUIRED)
find_package(blake3 CONFIG REQUIRED)
find_package(Threads REQUIRED)

# Shaders: pgl_shader(<target> <module.slang> [NAME n] [NO_CONTRACT] [DEFS A=1 ...] [SPIRV_EXTRA ...]) appends the generated source
# defining palladion::gpu::shaders::<n>_spirv() and <n>_msl() to <target>.
set(PGL_SHADERC "${CMAKE_CURRENT_SOURCE_DIR}/tools/pgl_shaderc.py")
function(pgl_shader target src)
  cmake_parse_arguments(A "NO_CONTRACT" "NAME" "DEFS;SPIRV_EXTRA;INCLUDES;DEPENDS" ${ARGN})
  get_filename_component(abs "${src}" ABSOLUTE)
  get_filename_component(stem "${src}" NAME_WE)
  if(NOT A_NAME)
    set(A_NAME "${stem}")
  endif()
  set(out "${CMAKE_CURRENT_BINARY_DIR}/pgl_shaders")
  set(defs "")
  foreach(d IN LISTS A_DEFS)
    list(APPEND defs -D "${d}")
  endforeach()
  set(extra "")
  foreach(e IN LISTS A_SPIRV_EXTRA)
    list(APPEND extra "--spirv-extra=${e}")
  endforeach()
  if(A_NO_CONTRACT)
    list(APPEND extra --no-contract)
  endif()
  file(GLOB _incs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.slang")
  set(incs "")
  foreach(i IN LISTS A_INCLUDES)
    list(APPEND incs -I "${i}")
  endforeach()
  add_custom_command(OUTPUT "${out}/${A_NAME}.gen.cpp"
    COMMAND "${PLD_PYTHON}" "${PGL_SHADERC}" --src "${abs}" --out-dir "${out}" --name "${A_NAME}"
            --slangc "${PLD_SLANGC}" --spirv-val "${PLD_SPIRV_VAL}" -I "${CMAKE_SOURCE_DIR}/shaders/tier0"
            -I "${CMAKE_SOURCE_DIR}/shaders/tier1" ${incs} ${defs} ${extra}
    DEPENDS "${abs}" "${PGL_SHADERC}" ${_incs} ${A_DEPENDS}
    COMMENT "pgl_shaderc ${A_NAME}"
    VERBATIM)
  target_sources(${target} PRIVATE "${out}/${A_NAME}.gen.cpp")
endfunction()

# The layer: the shared derivation and helpers, and both backends (Vulkan everywhere, Metal on macOS).
set(_pgl_sources src/common/common.cpp src/common/sync.cpp src/common/stream_ring.cpp src/common/frame_slot.cpp src/vulkan/device_vk.cpp
                 src/vulkan/record_vk.cpp)
if(APPLE)
  list(APPEND _pgl_sources src/metal/device_mtl.mm src/metal/list_mtl.mm)
endif()
add_library(pgl STATIC ${_pgl_sources})
target_include_directories(pgl PUBLIC include PRIVATE src)
target_compile_options(pgl PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pgl PUBLIC Vulkan::Vulkan Threads::Threads)
set_source_files_properties(src/vulkan/device_vk.cpp src/vulkan/record_vk.cpp PROPERTIES COMPILE_OPTIONS
                            "-Wno-missing-field-initializers")
if(APPLE)
  set_source_files_properties(src/metal/device_mtl.mm src/metal/list_mtl.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(pgl PUBLIC "-framework Metal" "-framework Foundation")
endif()

# Optional parts, each present once its sources exist (the spike grows in rounds).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
  add_subdirectory(tests)
endif()
# The Metal backend's barrier probe (probes/metal/barrier_probe.cpp: GPU work, the mini only; not a test).
if(APPLE)
  add_executable(pgl_metal_probe probes/metal/barrier_probe.cpp)
  pgl_shader(pgl_metal_probe tests/smoke.slang)
  pgl_shader(pgl_metal_probe probes/metal/render_probe.slang)
  target_compile_options(pgl_metal_probe PRIVATE -Wall -Wextra)
  target_link_libraries(pgl_metal_probe PRIVATE pgl)
  set_target_properties(pgl_metal_probe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/frame/CMakeLists.txt")
  add_subdirectory(frame)
endif()

# Coverage reuse on paint-only changes, counted over a PDL workload (CPU only).
if(TARGET pld_perf_pdl)
  add_executable(pgl-reuse tools/pgl_reuse.cpp)
  target_compile_options(pgl-reuse PRIVATE -Wall -Wextra)
  target_link_libraries(pgl-reuse PRIVATE pld_perf_pdl)
  set_target_properties(pgl-reuse PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()
