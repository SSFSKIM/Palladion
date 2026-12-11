# spikes/tier0n/gpu/ — the spike's minimal GPU layer (gpu.h) and its kernel compiler.
find_package(Vulkan REQUIRED)
set(_tier0n_gpu_sources src/vk.cpp)
if(APPLE)
  list(APPEND _tier0n_gpu_sources src/mtl.mm)
endif()
pld_library(tier0n_gpu SOURCES ${_tier0n_gpu_sources} PUBLIC_DEPS Vulkan::Vulkan)
set_source_files_properties(src/vk.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
if(APPLE)
  set_source_files_properties(src/mtl.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc;-Wno-missing-field-initializers")
  target_link_libraries(tier0n_gpu PUBLIC "-framework Metal" "-framework Foundation")
  find_program(TIER0N_XCRUN xcrun REQUIRED)
endif()

set(TIER0N_SPV_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/spv_tool.py" CACHE INTERNAL "")

# tier0n_kernels(<target> SOURCES <module.slang>... [INCLUDES <dir>...] [DEFINES <name=value>...] [SUFFIX <s>] [METAL]):
# each module compiled by slangc to one SPIR-V module (every entry point), every float op decorated NoContraction,
# validated (Vulkan 1.3), and embedded as `tier0n_spv_<module><s>[]` / `_words` and as
# `tier0n::gpu::Module tier0n_mod_<module><s>()` in a static library. DEFINES and SUFFIX build a variant of the same
# sources (G1's FXP rule).
# METAL (macOS; ignored elsewhere): each module also compiled by slangc to MSL with the same defines and includes, the
# two no-contraction pragmas prepended (spv_tool.py msl), validated by the offline Metal compiler, and embedded with
# each entry point's threadgroup size and push-constant buffer index (slangc's reflection), so the Module's `msl` and
# `entries` are set. The build stops if a buffer's Metal index differs from its Vulkan binding (spv_tool.py embed).
function(tier0n_kernels target)
  cmake_parse_arguments(A "METAL;FASTMATH" "SUFFIX" "SOURCES;INCLUDES;DEFINES" ${ARGN})
  set(msl_mode msl)
  if(A_FASTMATH)  # a measurement variant: its MSL compiled with fast math (spv_tool.py msl-fast)
    set(msl_mode msl-fast)
  endif()
  set(defs "")
  foreach(d IN LISTS A_DEFINES)
    list(APPEND defs "-D${d}")
  endforeach()
  set(out "${CMAKE_CURRENT_BINARY_DIR}/${target}")
  file(MAKE_DIRECTORY "${out}")
  set(gen "")
  set(incs "")
  foreach(i IN LISTS A_INCLUDES)
    list(APPEND incs -I "${i}")
  endforeach()
  foreach(src IN LISTS A_SOURCES)
    get_filename_component(abs "${src}" ABSOLUTE)
    get_filename_component(name "${src}" NAME_WE)
    set(name "${name}${A_SUFFIX}")
    set(spv_reflection "")
    set(metal_steps "")
    set(metal_embed "")
    if(A_METAL AND APPLE)
      set(spv_reflection -reflection-json "${out}/${name}.spv.json")
      set(metal_steps
        COMMAND "${PLD_SLANGC}" "${abs}" -O2 -fvk-use-entrypoint-name -target metal ${defs} ${incs}
                -o "${out}/${name}.raw.metal" -reflection-json "${out}/${name}.metal.json"
        COMMAND "${PLD_PYTHON}" "${TIER0N_SPV_TOOL}" ${msl_mode} "${out}/${name}.raw.metal" "${out}/${name}.metal"
        COMMAND "${TIER0N_XCRUN}" -sdk macosx metal -Wno-unused-variable -c "${out}/${name}.metal" -o "${out}/${name}.air")
      set(metal_embed "${out}/${name}.metal" "${out}/${name}.metal.json" "${out}/${name}.spv.json")
    endif()
    add_custom_command(OUTPUT "${out}/${name}.gen.cpp"
      COMMAND "${PLD_SLANGC}" "${abs}" -O2 -fvk-use-entrypoint-name -target spirv -profile spirv_1_6
              -capability spvGroupNonUniformBallot -capability spvGroupNonUniformArithmetic
              ${defs} ${incs} -o "${out}/${name}.raw.spv" -depfile "${out}/${name}.d" ${spv_reflection}
      COMMAND "${PLD_PYTHON}" "${TIER0N_SPV_TOOL}" nocontract "${out}/${name}.raw.spv" "${out}/${name}.spv"
      COMMAND "${PLD_SPIRV_VAL}" --target-env vulkan1.3 "${out}/${name}.spv"
      ${metal_steps}
      COMMAND "${PLD_PYTHON}" "${TIER0N_SPV_TOOL}" embed "${out}/${name}.gen.cpp" "tier0n_spv_${name}" "${out}/${name}.spv"
              "tier0n_mod_${name}" ${metal_embed}
      DEPENDS "${abs}" "${TIER0N_SPV_TOOL}"
      DEPFILE "${out}/${name}.d"
      COMMENT "tier0n kernels ${name}.slang"
      VERBATIM)
    list(APPEND gen "${out}/${name}.gen.cpp")
  endforeach()
  add_library(${target} STATIC ${gen})
  target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/spikes/tier0n/gpu/include")
endfunction()

add_executable(tier0n-gpu-selftest src/selftest.cpp)
tier0n_kernels(tier0n_gpu_selftest_kernels SOURCES src/selftest.slang)
target_link_libraries(tier0n-gpu-selftest PRIVATE tier0n_gpu tier0n_gpu_selftest_kernels)
if(APPLE)
  # The Metal variant: no fp64 tests (Metal has no binary64)
  tier0n_kernels(tier0n_gpu_selftest_kernels_metal SOURCES src/selftest.slang DEFINES TIER0N_NO_FP64=1 SUFFIX _metal
                 METAL)
  target_link_libraries(tier0n-gpu-selftest PRIVATE tier0n_gpu_selftest_kernels_metal)
endif()
set_target_properties(tier0n-gpu-selftest PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
