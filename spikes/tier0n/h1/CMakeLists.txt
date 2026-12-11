# spikes/tier0n/h1/ — H1: Tier 0 on the hardware rasteriser (spans to the right into per-pixel coverage state
# under ordered interlock), its CPU model and its Vulkan harness. Spike code; never landed.
pld_library(tier0n_h1_model SOURCES src/geom.cpp src/model.cpp PUBLIC_DEPS pld_render_tier0 pld_curve)
target_include_directories(tier0n_h1_model PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src")
add_executable(h1-model src/h1_model_main.cpp)
target_link_libraries(h1-model PRIVATE tier0n_h1_model tier0n_common)
set_target_properties(h1-model PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The Vulkan tool: shaders compiled by glslangValidator (from tools/env) into headers embedded in the binary.
find_package(Vulkan REQUIRED)
find_program(H1_GLSLANG glslangValidator REQUIRED)
set(_h1_spv_headers)
foreach(s h1_row.vert h1_row.frag h1_finish.comp h1_init.comp)
  string(REPLACE "." "_" _var "${s}")
  set(_out "${CMAKE_CURRENT_BINARY_DIR}/gen/${_var}.h")
  add_custom_command(OUTPUT "${_out}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/gen"
    COMMAND "${H1_GLSLANG}" -V --target-env vulkan1.3 "-I${CMAKE_CURRENT_SOURCE_DIR}/shaders" --vn "${_var}"
            -o "${_out}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${s}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${s}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/h1_common.glsl"
    VERBATIM)
  list(APPEND _h1_spv_headers "${_out}")
endforeach()
# Diagnostic builds of the row pass (wrong output by design; to split its cost): no interlock, no composite.
foreach(v NO_INTERLOCK NO_COMPOSITE)
  string(TOLOWER "${v}" _lv)
  set(_out "${CMAKE_CURRENT_BINARY_DIR}/gen/h1_row_frag_${_lv}.h")
  add_custom_command(OUTPUT "${_out}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/gen"
    COMMAND "${H1_GLSLANG}" -V --target-env vulkan1.3 "-I${CMAKE_CURRENT_SOURCE_DIR}/shaders" -DH1_${v}=1
            --vn "h1_row_frag_${_lv}" -o "${_out}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/h1_row.frag"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/h1_row.frag" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/h1_common.glsl"
    VERBATIM)
  list(APPEND _h1_spv_headers "${_out}")
endforeach()
add_executable(h1vk src/h1vk.cpp src/renderer.cpp src/vk.cpp src/pack.cpp ${_h1_spv_headers})
target_include_directories(h1vk PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(h1vk PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_link_libraries(h1vk PRIVATE tier0n_h1_model tier0n_common Vulkan::Vulkan)
set_target_properties(h1vk PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The Metal tool (macOS): production's strips resolved straight to the final colour (tile pass, fragment pass,
# compute) against the Y5 compute form. The MSL is embedded as a string.
if(APPLE)
  file(READ "${CMAKE_CURRENT_SOURCE_DIR}/metal/resolve.metal" _h1_msl)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/metal/resolve.metal")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/gen/h1mtl_msl.h" "static const char* kH1MtlSource = R\"MSL(${_h1_msl})MSL\";\n")
  add_executable(h1mtl metal/h1mtl.mm)
  set_source_files_properties(metal/h1mtl.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_include_directories(h1mtl PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen")
  target_link_libraries(h1mtl PRIVATE tier0n_h1_model pld_perf_pdl pld_render_tier0 "-framework Metal" "-framework Foundation")
  set_target_properties(h1mtl PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()
