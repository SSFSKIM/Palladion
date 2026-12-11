# spikes/tier0n/gpu/ — the spike's minimal GPU layer (gpu.h) and its kernel compiler.
find_package(Vulkan REQUIRED)
pld_library(tier0n_gpu SOURCES src/vk.cpp PUBLIC_DEPS Vulkan::Vulkan)
set_source_files_properties(src/vk.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")

set(TIER0N_SPV_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/spv_tool.py" CACHE INTERNAL "")

# tier0n_kernels(<target> SOURCES <module.slang>... [INCLUDES <dir>...] [DEFINES <name=value>...] [SUFFIX <s>]):
# each module compiled by slangc to one SPIR-V module (every entry point), every float op decorated NoContraction,
# validated (Vulkan 1.3), and embedded as `tier0n_spv_<module><s>[]` / `_words` and as
# `tier0n::gpu::Module tier0n_mod_<module><s>()` in a static library. DEFINES and SUFFIX build a variant of the same
# sources (G1's FXP rule).
function(tier0n_kernels target)
  cmake_parse_arguments(A "" "SUFFIX" "SOURCES;INCLUDES;DEFINES" ${ARGN})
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
    add_custom_command(OUTPUT "${out}/${name}.gen.cpp"
      COMMAND "${PLD_SLANGC}" "${abs}" -O2 -fvk-use-entrypoint-name -target spirv -profile spirv_1_6
              -capability spvGroupNonUniformBallot -capability spvGroupNonUniformArithmetic
              ${defs} ${incs} -o "${out}/${name}.raw.spv" -depfile "${out}/${name}.d"
      COMMAND "${PLD_PYTHON}" "${TIER0N_SPV_TOOL}" nocontract "${out}/${name}.raw.spv" "${out}/${name}.spv"
      COMMAND "${PLD_SPIRV_VAL}" --target-env vulkan1.3 "${out}/${name}.spv"
      COMMAND "${PLD_PYTHON}" "${TIER0N_SPV_TOOL}" embed "${out}/${name}.gen.cpp" "tier0n_spv_${name}" "${out}/${name}.spv"
              "tier0n_mod_${name}"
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
set_target_properties(tier0n-gpu-selftest PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
