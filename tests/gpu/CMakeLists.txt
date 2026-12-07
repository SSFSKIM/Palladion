# tests/gpu/ — owner K0. The smallest proof that a GPU is usable where the gate
# runs (C1 FD2, the gpu-smoke job): a device is created, a compute pass doubles
# a buffer, the result is read back, and the backend reports no error (Vulkan
# validation with synchronisation validation; the Metal debug layer and shader
# validation). Without a device the tests skip, unless PALLADION_REQUIRE_GPU=1.
find_package(Vulkan REQUIRED)
find_program(PLD_SLANGC slangc PATHS "${PALLADION_ENV_SLANG_DIR}/bin" REQUIRED NO_DEFAULT_PATH)
set(_spv "${CMAKE_CURRENT_BINARY_DIR}/double.spv")
add_custom_command(OUTPUT "${_spv}"
  COMMAND "${PLD_SLANGC}" "${CMAKE_CURRENT_SOURCE_DIR}/double.slang" -entry main -stage compute
          -target spirv -o "${_spv}"
  DEPENDS double.slang VERBATIM)
add_custom_target(pld_gpu_spirv DEPENDS "${_spv}")

pld_test(pld_gpu_vulkan SOURCES vulkan_probe.cpp DEPS Vulkan::Vulkan LABELS gpu)
add_dependencies(pld_gpu_vulkan pld_gpu_spirv)
target_compile_definitions(pld_gpu_vulkan PRIVATE "PLD_SPIRV_PATH=\"${_spv}\"")
if(APPLE)
  # Vulkan on macOS goes through KosmicKrisp, the pre-flight driver (C1 FD2).
  set_tests_properties(pld_gpu_vulkan PROPERTIES ENVIRONMENT
    "VK_DRIVER_FILES=${PALLADION_ENV_PALLADION_KOSMICKRISP_ICD};VK_ADD_LAYER_PATH=${PALLADION_ENV_VK_ADD_LAYER_PATH}")
  pld_test(pld_gpu_metal SOURCES metal_probe.mm LABELS gpu)
  target_link_libraries(pld_gpu_metal PRIVATE "-framework Metal" "-framework Foundation")
  target_compile_options(pld_gpu_metal PRIVATE -fobjc-arc)
  set_tests_properties(pld_gpu_metal PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
else()
  set_tests_properties(pld_gpu_vulkan PROPERTIES ENVIRONMENT
    "VK_ADD_LAYER_PATH=${PALLADION_ENV_VK_ADD_LAYER_PATH}")
endif()
