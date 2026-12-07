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

# The toolchain's own tests, against the pinned slangc and the SDK's SPIR-V
# tools (the repository's pytest.ini collects only python/ and tools/tests),
# with the python3 of the environment ctest runs in (tools/env), which has pytest.
add_test(NAME pld_shader_toolchain_test
  COMMAND env python3 -m pytest -q -p no:cacheprovider "${CMAKE_CURRENT_SOURCE_DIR}/tests"
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(pld_shader_toolchain_test PROPERTIES ENVIRONMENT_MODIFICATION
  "PATH=path_list_prepend:${PALLADION_ENV_VULKAN_SDK}/bin;PATH=path_list_prepend:${PALLADION_ENV_SLANG_DIR}/bin")
