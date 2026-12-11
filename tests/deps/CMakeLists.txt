# tests/deps/ — owner K0. Proves the dependency install is usable from this
# build: each pinned library is found, linked and called, each pinned tool runs.
find_package(flatbuffers CONFIG REQUIRED)
find_package(blake3 CONFIG REQUIRED)
find_package(zstd CONFIG REQUIRED)
find_package(OpenColorIO CONFIG REQUIRED)
find_package(Vulkan REQUIRED)
find_package(slang CONFIG REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil)
find_library(PLD_SPIRV_CROSS_C spirv-cross-c-shared PATHS "$ENV{VULKAN_SDK}/lib" REQUIRED NO_DEFAULT_PATH)
find_program(PLD_FLATC flatc REQUIRED)
find_program(PLD_SLANGC slangc PATHS "${PALLADION_ENV_SLANG_DIR}/bin" REQUIRED NO_DEFAULT_PATH)

pld_test(pld_deps_probe SOURCES probe.cpp LABELS deps
  DEPS flatbuffers::flatbuffers BLAKE3::blake3 OpenColorIO::OpenColorIO Vulkan::Vulkan
       slang::slang PkgConfig::FFMPEG zstd::libzstd_static "${PLD_SPIRV_CROSS_C}")
target_include_directories(pld_deps_probe PRIVATE "$ENV{VULKAN_SDK}/include")
target_compile_definitions(pld_deps_probe PRIVATE
  "PLD_EXPECT_FFMPEG_HW_ENCODER=\"$<IF:$<PLATFORM_ID:Darwin>,hevc_videotoolbox,hevc_nvenc>\"")

add_test(NAME pld_deps_flatc COMMAND "${PLD_FLATC}" --version)
add_test(NAME pld_deps_slangc
  COMMAND "${CMAKE_COMMAND}" -DSLANGC=${PLD_SLANGC} -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/probe.slang
          -DOUT=${CMAKE_CURRENT_BINARY_DIR} -P "${CMAKE_CURRENT_SOURCE_DIR}/slangc_probe.cmake")
set_tests_properties(pld_deps_flatc pld_deps_slangc PROPERTIES LABELS deps)
