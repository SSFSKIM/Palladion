# tools/shaders/ — owner K2 (C1 FD2, FD7): the shader toolchain. The top-level
# build adds this directory before every directory that compiles shaders, so
# the function below is in scope there.
#
#   pld_shader_library(<target> NAMESPACE <c++ namespace> SOURCES <module.slang>...)
#
# Each module is compiled by pld_shaderc.py (pinned slangc -> SPIR-V, validated,
# and Metal Shading Language; and SPIR-V -> SPIRV-Cross MSL, root I6's fallback
# route) into generated C++; <target> is a static library
# whose header <target>.h (include as "palladion/shaders/<target>.h") declares
# `const palladion::rhi::ShaderSource& <namespace>::<module>()` for each module.
# shaders/common is always on the include path.
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
find_program(PLD_SLANGC slangc PATHS "${PALLADION_ENV_SLANG_DIR}/bin" REQUIRED NO_DEFAULT_PATH)
find_program(PLD_SPIRV_VAL spirv-val PATHS "${PALLADION_ENV_VULKAN_SDK}/bin" REQUIRED NO_DEFAULT_PATH)
find_program(PLD_SPIRV_CROSS spirv-cross PATHS "${PALLADION_ENV_VULKAN_SDK}/bin" REQUIRED NO_DEFAULT_PATH)
# Cached: the function runs in other directories' scopes.
set(PLD_PYTHON "${Python3_EXECUTABLE}" CACHE INTERNAL "")
set(PLD_SHADERC "${CMAKE_CURRENT_SOURCE_DIR}/pld_shaderc.py" CACHE INTERNAL "")
find_package(zstd CONFIG REQUIRED)
add_executable(pld-pack pack.cpp)
target_link_libraries(pld-pack PRIVATE zstd::libzstd_static)
set(PLD_PACK_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/pack.cpp" CACHE INTERNAL "")
set(PLD_SHADERS_COMMON "${CMAKE_SOURCE_DIR}/shaders/common" CACHE INTERNAL "")

function(pld_shader_library target)
  cmake_parse_arguments(A "" "NAMESPACE" "SOURCES" ${ARGN})
  set(out "${CMAKE_CURRENT_BINARY_DIR}/${target}")
  set(gen_sources "")
  set(names "")
  foreach(src IN LISTS A_SOURCES)
    get_filename_component(abs "${src}" ABSOLUTE)
    get_filename_component(name "${src}" NAME_WE)
    set(gen "${out}/${name}.gen.cpp")
    add_custom_command(OUTPUT "${gen}"
      COMMAND "${PLD_PYTHON}" "${PLD_SHADERC}" compile --src "${abs}" --out-dir "${out}"
              --namespace "${A_NAMESPACE}" -I "${PLD_SHADERS_COMMON}"
              --slangc "${PLD_SLANGC}" --spirv-val "${PLD_SPIRV_VAL}"
              --spirv-cross "${PLD_SPIRV_CROSS}" --depfile "${out}/${name}.d"
      DEPENDS "${abs}" "${PLD_SHADERC}"
      DEPFILE "${out}/${name}.d"
      COMMENT "pld_shaderc ${name}.slang"
      VERBATIM)
    list(APPEND gen_sources "${gen}")
    list(APPEND names "${name}")
  endforeach()
  set(header "${out}/include/palladion/shaders/${target}.h")
  add_custom_command(OUTPUT "${header}"
    COMMAND "${PLD_PYTHON}" "${PLD_SHADERC}" header --out "${header}" --namespace "${A_NAMESPACE}" ${names}
    DEPENDS "${PLD_SHADERC}"
    COMMENT "pld_shaderc header ${target}.h"
    VERBATIM)
  add_library(${target} STATIC ${gen_sources} "${header}")
  target_include_directories(${target} PUBLIC "${out}/include")
  target_link_libraries(${target} PUBLIC pld_rhi)
endfunction()

# The GPU layer's modules (cpp/gpu, C12 N2; pld_shaderc.py's gpu mode, described at compile_gpu_module):
#
#   pld_gpu_shader_library(<target> NAMESPACE <c++ namespace> SOURCES <module.slang>... [NO_CONTRACT | AS_WRITTEN])
#
# <target> is a static library linking pld_gpu (not pld_rhi), whose header <target>.h (include as
# "palladion/shaders/<target>.h") declares `std::shared_ptr<const palladion::gpu::ShaderModule> <namespace>::<module>()`
# for each module: SPIR-V and Metal text (packed in the program, palladion/gpu/packed_module.h), the entry points, no
# bind-group layout. NO_CONTRACT pins floating-point
# contraction off in both and sets the modules' noContract mark. Every module whose numbers reach a picture has it: NVIDIA's
# driver compiles a pipeline that runs often again in the background, and the second version of a kernel without it fuses
# other products with their sums, so the same frame came out with other bytes some seconds after a process began
# (EveryKernelOfAFrameRoundsEachOperationByItself holds the registry to it). AS_WRITTEN is NO_CONTRACT with Slang's
# optimizer kept from merging constants as well (pld_shaderc.py says when that matters). `//! mutation-safe` in a module
# sets its mutationSafe mark. shaders/gpu is on the include path (`import palladion.gpu.table;`), then each directory
# INCLUDES names.
#
# On Metal an entry that says nothing is safe math, as IEEE 754 has it, and [RelaxedMath] relaxes one (palladion/gpu/push.slang
# says what that allows and what to check). Relaxed are what shades a view on a Mac: view3d's view_opaque, view_*build_metal,
# view_*see_metal, view_*lit* and view_shade_cards_metal. The others were looked at too (2026-12-28) and stay safe:
#   coverage2d, overlay2d, view3d's card kernels, pictures, world2d: whether and how much a sample is covered, by what is told of
#     two sides of an edge from the same numbers; cards and places in two floats correct their own rounding.
#   every vertex entry, ids, shape, find_surfaces, surfaces, formula, shapes, rows, copies, fields, exprnodes: places, depths,
#     triangle numbers and values that other kernels or C++ compare, or go on from.
#   rays, shadows, sky: which way a ray goes and what it meets: a last bit there is another shadow for a pixel, not another shade.
#   regions, loop, graph and the fused forms: a fused form equals the chain that it replaces, and a frame is read back by its bytes.
#   view3d's resolves of an unlit view, tails and lists: they put layers in order and over each other, and hardly divide.
#   lines, clouds, bodies, tile memory's pass: not measured with relaxed math, so not marked.
#   checks, controls, probes: they test the others.
#   mirror, traced, edges, motion's two views, *_layers: not on Metal, where alone the mark says something.
set(PLD_SHADERS_GPU "${CMAKE_SOURCE_DIR}/shaders/gpu" CACHE INTERNAL "")

function(pld_gpu_shader_library target)
  cmake_parse_arguments(A "NO_CONTRACT;AS_WRITTEN" "NAMESPACE" "SOURCES;INCLUDES" ${ARGN})
  set(out "${CMAKE_CURRENT_BINARY_DIR}/${target}")
  set(gen_sources "")
  set(names "")
  set(flags "")
  if(A_NO_CONTRACT)
    list(APPEND flags --no-contract)
  endif()
  if(A_AS_WRITTEN)
    list(APPEND flags --as-written)
  endif()
  # INCLUDES: more directories an `import` resolves against, after shaders/gpu (a consumer's own modules, so
  # `import palladion.graph.forms;` finds <dir>/palladion/graph/forms.slang wherever the importing file is).
  foreach(inc IN LISTS A_INCLUDES)
    get_filename_component(inc_abs "${inc}" ABSOLUTE)
    list(APPEND flags -I "${inc_abs}")
  endforeach()
  foreach(src IN LISTS A_SOURCES)
    get_filename_component(abs "${src}" ABSOLUTE)
    get_filename_component(name "${src}" NAME_WE)
    set(gen "${out}/${name}.gen.cpp")
    add_custom_command(OUTPUT "${gen}"
      BYPRODUCTS "${out}/${name}.push.json"
      COMMAND "${PLD_PYTHON}" "${PLD_SHADERC}" gpu --src "${abs}" --out-dir "${out}"
              --namespace "${A_NAMESPACE}" -I "${PLD_SHADERS_GPU}" ${flags}
              --slangc "${PLD_SLANGC}" --spirv-val "${PLD_SPIRV_VAL}" --pack "$<TARGET_FILE:pld-pack>"
              --depfile "${out}/${name}.d"
      DEPENDS "${abs}" "${PLD_SHADERC}" "${PLD_PACK_SOURCE}"
      DEPFILE "${out}/${name}.d"
      COMMENT "pld_shaderc gpu ${name}.slang"
      VERBATIM)
    list(APPEND gen_sources "${gen}")
    list(APPEND names "${name}")
  endforeach()
  set(header "${out}/include/palladion/shaders/${target}.h")
  add_custom_command(OUTPUT "${header}"
    COMMAND "${PLD_PYTHON}" "${PLD_SHADERC}" gpu-header --out "${header}" --namespace "${A_NAMESPACE}"
            --layouts "${out}" ${names}
    DEPENDS "${PLD_SHADERC}" ${gen_sources}
    COMMENT "pld_shaderc gpu-header ${target}.h"
    VERBATIM)
  add_library(${target} STATIC ${gen_sources} "${header}")
  target_include_directories(${target} PUBLIC "${out}/include")
  target_link_libraries(${target} PUBLIC pld_gpu)
  add_dependencies(${target} pld-pack)
endfunction()

# The toolchain's own tests, against the pinned slangc and the SDK's SPIR-V
# tools (the repository's pytest.ini collects only python/ and tools/tests),
# with the python3 of the environment ctest runs in (tools/env), which has pytest.
add_test(NAME pld_shader_toolchain_test
  COMMAND env python3 -m pytest -q -p no:cacheprovider "${CMAKE_CURRENT_SOURCE_DIR}/tests"
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(pld_shader_toolchain_test PROPERTIES ENVIRONMENT_MODIFICATION
  "PATH=path_list_prepend:${PALLADION_ENV_VULKAN_SDK}/bin;PATH=path_list_prepend:${PALLADION_ENV_SLANG_DIR}/bin")

# No kernel over 2.5 MB of SPIR-V but those that large_kernels.toml names, in the whole build's own modules (it runs bin/pld-gpu-entries).
add_test(NAME pld_shader_kernel_sizes COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/kernel_sizes.py" "${CMAKE_BINARY_DIR}")
