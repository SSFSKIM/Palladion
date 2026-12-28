# cpp/shaderc/ — C12 N6: the compiler of a package's shaders.
#   pld_shaderc_code   what the engine reads of compiled code: the scan, the runner, how often a shader runs, and what it says at
#                      a place (no compiler in it)
#   pld_shaderc_answers  what a surface's shader answers at points of it, run by that (no compiler either)
#   pld-shaderc        the process that holds the Slang compiler (build/<preset>/bin, beside palladiond)
#   pld_shaderc        the client the build job links, which starts and asks it
find_package(flatbuffers CONFIG REQUIRED)
find_package(slang CONFIG REQUIRED PATHS "${PALLADION_ENV_SLANG_DIR}" NO_DEFAULT_PATH)

pld_library(pld_shaderc_code SOURCES src/spirv.cpp src/loops.cpp src/run.cpp src/passes.cpp src/asked.cpp src/splice.cpp)
target_include_directories(pld_shaderc_code SYSTEM PRIVATE "${PALLADION_ENV_VULKAN_SDK}/include")

set(_schema "${CMAKE_CURRENT_SOURCE_DIR}/schema/shaderc.fbs")
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_command(
  OUTPUT "${_gen}/palladion/shaderc/wire/shaderc_generated.h"
  COMMAND flatbuffers::flatc --cpp --scoped-enums --gen-object-api -o "${_gen}/palladion/shaderc/wire" "${_schema}"
  DEPENDS "${_schema}"
  COMMENT "flatc: the shader compiler's messages"
  VERBATIM)

# What the engine writes round an author's shader is in the program, and with it the identity of all that decides the
# code beside the author's text and the compiler: the package's `generator` (package.fbs ShaderBuild).
set(_modules "${CMAKE_SOURCE_DIR}/shaders/package/palladion/shader.slang" "${CMAKE_SOURCE_DIR}/shaders/graph/palladion/graph/rounding.slang"
             "${CMAKE_SOURCE_DIR}/shaders/graph/palladion/graph/material_points.slang" "${CMAKE_SOURCE_DIR}/shaders/package/palladion/space.slang"
             "${CMAKE_SOURCE_DIR}/shaders/package/palladion/body.slang" "${CMAKE_SOURCE_DIR}/shaders/graph/palladion/graph/space_rays.slang"
             "${CMAKE_SOURCE_DIR}/shaders/graph/palladion/graph/tables.slang" "${CMAKE_SOURCE_DIR}/shaders/graph/palladion/graph/skin_depth.slang"
             "${CMAKE_BINARY_DIR}/shaders/view3d/kernels/found_points.slang")  # shaders/view3d's, bound to the records of the engine's kernels
set(_generator src/wrapper.cpp src/compile.cpp src/spirv.cpp src/splice.cpp src/trim.cpp)
list(TRANSFORM _generator PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
add_custom_command(
  OUTPUT "${_gen}/modules.cpp"
  COMMAND "${PALLADION_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/embed.py" "${_gen}/modules.cpp" ${_modules} -- ${_generator}
  DEPENDS embed.py ${_modules} ${_generator} "${CMAKE_SOURCE_DIR}/shaders/common/palladion/light_colour.slang"
  COMMENT "the modules a package's shader is compiled with"
  VERBATIM)

# FlatBuffers' headers alone, which is all that generated code needs. Its library is built without the sanitizers: linked
# here it stood before pld_ir in some tests, and its copy of std::vector's functions then took the place of ours, which
# tell ASan what a vector holds.
pld_library(pld_shaderc_messages SOURCES "${_gen}/modules.cpp" "${_gen}/palladion/shaderc/wire/shaderc_generated.h")
target_include_directories(pld_shaderc_messages SYSTEM PUBLIC $<TARGET_PROPERTY:flatbuffers::flatbuffers,INTERFACE_INCLUDE_DIRECTORIES>)
target_include_directories(pld_shaderc_messages PUBLIC "${_gen}")
target_include_directories(pld_shaderc_messages PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

pld_library(pld_shaderc_answers SOURCES src/wrapper.cpp src/answers.cpp PUBLIC_DEPS pld_shaderc_code pld_shaderc_messages)
target_include_directories(pld_shaderc_answers PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_executable(pld-shaderc src/main.cpp src/compile.cpp src/said.cpp src/check.cpp src/shells.cpp src/trim.cpp)
target_compile_options(pld-shaderc PRIVATE -Wall -Wextra)
target_link_libraries(pld-shaderc PRIVATE pld_shaderc_answers pld_shaderc_code pld_shaderc_messages slang::slang)
set_target_properties(pld-shaderc PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

pld_library(pld_shaderc SOURCES src/client.cpp DEPS pld_cache_file PUBLIC_DEPS pld_shaderc_messages)
target_include_directories(pld_shaderc PRIVATE "${CMAKE_SOURCE_DIR}/cpp/gpu/src")  # cache_file.h
add_dependencies(pld_shaderc pld-shaderc)
target_compile_definitions(pld_shaderc PRIVATE PLD_SHADERC="$<TARGET_FILE:pld-shaderc>")

pld_test(pld_shaderc_test SOURCES tests/shaderc_test.cpp DEPS pld_shaderc pld_shaderc_code)
target_compile_definitions(pld_shaderc_test PRIVATE PLD_SPIRV_VAL="${PALLADION_ENV_VULKAN_SDK}/bin/spirv-val")

add_executable(edit-times EXCLUDE_FROM_ALL tests/edit_times.cpp)
target_link_libraries(edit-times PRIVATE pld_shaderc)
