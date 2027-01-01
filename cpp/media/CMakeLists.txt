# cpp/media/ — owner K7 (C1 FD2, FD12; contract Y11): FrameSink and its sinks. The hardware sink calls VideoToolbox on
# macOS and NVENC through CUDA on Linux (both loaded from the system: the OS frameworks, the NVIDIA driver); the
# software encoders and the MP4 container are the pinned ffmpeg binary run as a child process, but for x264, which the frame
# loop's sink for macOS previews links.
#
# The split (the frame loop plan's R7, granted with conditions by the Phase 1 writer on 2026-12-14): the file and process
# half is pld_media_io, which links no RHI and no GPU layer; pld_media links it publicly, so its consumers see what they
# saw before. The frame loop's sinks (pld_loop_sinks, below) link pld_media_io and never pld_media.
pld_library(pld_media_io SOURCES src/video.cpp src/process.cpp src/mux.cpp src/readback_args.cpp
  PUBLIC_DEPS pld_ir)
target_compile_options(pld_media_io PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")

# FAAC (deps.d/c7.lock), compiled here from its sources as its documentation gives them, AAC-LC in two channels alone.
if(NOT IS_DIRECTORY "${PALLADION_ENV_PALLADION_FAAC_SOURCE_DIR}")
  message(FATAL_ERROR "The dependency install has no faac-src: run tools/bootstrap")
endif()
set(_faac "${PALLADION_ENV_PALLADION_FAAC_SOURCE_DIR}")
set(_faac_sources)
foreach(_f bitstream blockswitch channels cpu_compute faac filtbank frame huff2 huffdata quantize ratecontrol stereo tns util)
  list(APPEND _faac_sources "${_faac}/libfaac/${_f}.c")
endforeach()
add_library(pld_faac STATIC ${_faac_sources} "${_faac}/common/fft.c" "${_faac}/common/sfb_tables.c")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  target_sources(pld_faac PRIVATE "${_faac}/libfaac/quantize_sse.c")
  target_compile_definitions(pld_faac PRIVATE HAVE_SSE2 HAVE_IMMINTRIN_H)
endif()
target_include_directories(pld_faac SYSTEM PUBLIC "${_faac}/include" PRIVATE "${_faac}/common" "${_faac}/libfaac")
target_compile_definitions(pld_faac PRIVATE COMMON_PREFIX=faac_ PACKAGE="faac" PACKAGE_VERSION="3.1.1" MAX_CHANNELS=2
  FAAC_ENCODER_SBR=0 FAAC_ENCODER_PS=0 FAAC_ENCODER_DRC=0)
target_compile_options(pld_faac PRIVATE -O3 -w "-fmacro-prefix-map=${_faac}/=")
target_link_libraries(pld_faac PUBLIC m)

# Final assembly (C7): encoded chunks joined, the narration mixed once, the captions. No device and no daemon: the
# native command line links it.
pld_library(pld_media_assembly SOURCES src/aac.cpp src/assembly.cpp src/captions.cpp src/loudness.cpp src/make_way.cpp src/sound_work.cpp src/mp4.cpp PUBLIC_DEPS pld_media_io DEPS pld_hevc_repeats pld_faac)
target_compile_options(pld_media_assembly PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")

# Media in (C7 D10): which frame of a locked clip is shown when, what its planes mean, and reading them. No device.
pld_library(pld_media_clip SOURCES src/clip.cpp src/conform.cpp src/conform_lanes.cpp src/placed_clip.cpp src/footage.cpp PUBLIC_DEPS pld_ir pld_media_io)
target_compile_options(pld_media_clip PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")

# The pictures that a package names as files (resources.fbs ImageData.file), read by the library that reads an SVG's.
pld_library(pld_media_pictures SOURCES src/pictures.cpp PUBLIC_DEPS pld_ir DEPS pld_typeset)
target_compile_options(pld_media_pictures PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
pld_test(pld_media_pictures_test SOURCES tests/pictures_test.cpp DEPS pld_media_pictures)

# Chunks and the store they are kept in (C7): the plan, the keys and the entries on disk, for the daemon that encodes
# them and the client that joins them.
find_package(zstd CONFIG REQUIRED)  # small.cpp
pld_library(pld_media_chunks SOURCES src/chunks.cpp src/store.cpp src/small.cpp src/blur_steps.cpp DEPS zstd::libzstd_static PUBLIC_DEPS pld_ir pld_media_io)
target_compile_options(pld_media_chunks PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")

set(_media_sources src/convert.cpp src/output.cpp src/readback.cpp src/sink.cpp)
if(APPLE)
  list(APPEND _media_sources src/vt_sink.mm)
endif()
pld_library(pld_media SOURCES ${_media_sources} PUBLIC_DEPS pld_rhi pld_media_io DEPS pld_shaders_media)
target_compile_options(pld_media PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
if(APPLE)
  set_source_files_properties(src/vt_sink.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(pld_media PRIVATE "-framework VideoToolbox" "-framework CoreMedia" "-framework CoreVideo"
    "-framework IOSurface" "-framework CoreFoundation" "-framework Foundation")
else()
  # NVENC's API and the CUDA driver API as FFmpeg's nv-codec-headers declare them (pinned in deps.lock), loaded at
  # run time from the driver.
  find_path(PLD_FFNVCODEC_INCLUDE ffnvcodec/nvEncodeAPI.h)
  if(PLD_FFNVCODEC_INCLUDE)
    target_sources(pld_media PRIVATE src/nvenc_sink.cpp)
    target_include_directories(pld_media SYSTEM PRIVATE "${PLD_FFNVCODEC_INCLUDE}")
    target_compile_definitions(pld_media PRIVATE PALLADION_MEDIA_NVENC=1)
    set_source_files_properties(src/nvenc_sink.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
    target_link_libraries(pld_media PRIVATE ${CMAKE_DL_LIBS})
  else()
    message(STATUS "cpp/media: no nv-codec-headers on the prefix path, so no NVENC sink")
  endif()
endif()

# HEVC repeat pictures (C12 N4): a bitstream library alone, without a device, an encoder or a file. Its test decodes with
# the pinned ffmpeg; pld-hevc-repeats rewrites a file, times the writer and counts its allocations.
pld_library(pld_hevc_repeats SOURCES src/hevc_messages.cpp src/hevc_repeats.cpp src/hevc_skip.cpp src/hevc_cells.cpp
  src/hevc_syntax.cpp PUBLIC_DEPS pld_ir)
target_compile_options(pld_hevc_repeats PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
pld_test(pld_hevc_repeats_test SOURCES tests/hevc_repeats_test.cpp DEPS pld_hevc_repeats)
target_compile_definitions(pld_hevc_repeats_test PRIVATE
  PLD_HEVC_REPEATS_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/hevc_repeats")
# One picture from cells of several encoder sessions, on the same syntax.
pld_test(pld_hevc_cells_test SOURCES tests/hevc_cells_test.cpp DEPS pld_hevc_repeats)
target_compile_definitions(pld_hevc_cells_test PRIVATE
  PLD_HEVC_CELLS_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/hevc_cells")
pld_test(pld_cell_rule_test SOURCES tests/cell_rule_test.cpp src/cell_fit.cpp DEPS pld_loop pld_hevc_repeats)
add_executable(pld-hevc-repeats tools/pld_hevc_repeats.cpp)
target_compile_options(pld-hevc-repeats PRIVATE -Wall -Wextra)
target_link_libraries(pld-hevc-repeats PRIVATE pld_hevc_repeats)

# Without a GPU: the colour tags, the bitstream framing, the child process.
pld_test(pld_media_test SOURCES tests/media_test.cpp DEPS pld_media)

# Assembly, without a GPU: the caption rules, the loudness meter against ffmpeg's, and whole files made with the pinned
# ffmpeg and read back.
pld_test(pld_media_assembly_test SOURCES tests/captions_test.cpp tests/loudness_test.cpp tests/make_way_test.cpp tests/assembly_test.cpp
  DEPS pld_media_assembly pld_hevc_repeats)
pld_source_paths(tests/assembly_test.cpp PLD_HEVC_REPEATS_DATA=${CMAKE_CURRENT_SOURCE_DIR}/tests/hevc_repeats)

pld_test(pld_media_clip_test SOURCES tests/clip_test.cpp tests/conform_test.cpp tests/placed_clip_test.cpp tests/footage_test.cpp
  DEPS pld_media_clip)
pld_source_paths(tests/clip_test.cpp PLD_MEDIA_TEST_DATA=${CMAKE_CURRENT_SOURCE_DIR}/tests/data)
pld_source_paths(tests/footage_test.cpp PLD_MEDIA_TEST_DATA=${CMAKE_CURRENT_SOURCE_DIR}/tests/data)
pld_source_paths(tests/placed_clip_test.cpp PLD_MEDIA_TEST_DATA=${CMAKE_CURRENT_SOURCE_DIR}/tests/data)

pld_test(pld_media_chunks_test SOURCES tests/chunks_test.cpp tests/store_test.cpp tests/small_test.cpp tests/blur_steps_test.cpp DEPS pld_media_chunks)
add_executable(pld-chunk-seal tests/chunk_seal.cpp)  # for worker_check.py
target_compile_options(pld-chunk-seal PRIVATE -Wall -Wextra)
target_link_libraries(pld-chunk-seal PRIVATE pld_media_chunks)

# encode-check (FD12's standing gate) and the GPU tests: run by the encode-check job (ci/jobs.d/k7.toml) through
# tests/run_encode_check.sh, one process per backend under its validation. Not a ctest: it needs a GPU, its validation
# environment, a hardware encoder and the pinned ffmpeg.
pld_shader_library(pld_media_test_shaders NAMESPACE palladion::media::test_shaders SOURCES tests/sequence.slang)
add_executable(pld_media_gpu_test tests/gpu_test.cpp tests/sequence.cpp)
target_compile_options(pld_media_gpu_test PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld_media_gpu_test PRIVATE pld_media pld_media_test_shaders pld_reference GTest::gtest)
target_link_libraries(pld_media_gpu_test PRIVATE pld_gpu_test_guard)  # load guard, crash report, end without exit handlers (#342)

# FD16's measurements: throughput and CPU time per frame of each sink (tools/run_bench.sh).
add_executable(pld-media-bench tools/pld_media_bench.cpp tests/sequence.cpp)
target_include_directories(pld-media-bench PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_compile_options(pld-media-bench PRIVATE -Wall -Wextra)
target_link_libraries(pld-media-bench PRIVATE pld_media pld_media_test_shaders)

# The frame loop's readback sinks (C12 N4, the frame loop plan's sink section and M1): the raw and the ffmpeg (FFV1)
# sinks ported onto the loop's sink interface (palladion/render/loop/sink.h), taking each committed position's bytes
# through the layer's readback hold. pld_media_io and the loop's core only: no RHI, no pld_media.
pld_library(pld_loop_sinks SOURCES src/loop_sinks.cpp PUBLIC_DEPS pld_media_io pld_loop)
target_compile_options(pld_loop_sinks PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")

# The frame loop's hardware encoder sink (C12 N4, M4; palladion/media/loop_encoder.h): NVENC on the GPU layer's exported
# surfaces, VideoToolbox on imported ones. pld_media_io (the muxer), the layer and the loop only: no RHI, no pld_media.
set(_loop_encoder)
if(APPLE)
  set(_loop_encoder src/loop_videotoolbox.mm)
  # x264 (deps.d/x264.lock), for the format's H.264: loop_x264.cpp. Its stream alone has a test without a GPU.
  if(NOT EXISTS "${PALLADION_ENV_PALLADION_X264_DIR}/lib/libx264.a")
    message(FATAL_ERROR "The dependency install has no x264: run tools/bootstrap")
  endif()
  pld_library(pld_x264_stream SOURCES src/x264_stream.cpp PUBLIC_DEPS pld_media_io)
  target_compile_options(pld_x264_stream PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
  target_include_directories(pld_x264_stream SYSTEM PRIVATE "${PALLADION_ENV_PALLADION_X264_DIR}/include")
  target_link_libraries(pld_x264_stream PRIVATE "${PALLADION_ENV_PALLADION_X264_DIR}/lib/libx264.a")
  pld_test(pld_x264_stream_test SOURCES tests/x264_stream_test.cpp DEPS pld_x264_stream pld_media_assembly)
elseif(PLD_FFNVCODEC_INCLUDE)
  set(_loop_encoder src/loop_nvenc.cpp src/cell_fit.cpp)
endif()
if(_loop_encoder)
  pld_library(pld_loop_encoder SOURCES ${_loop_encoder} src/loop_file.cpp PUBLIC_DEPS pld_media_io pld_loop pld_gpu
    DEPS pld_loop_outputs pld_hevc_repeats)
  target_compile_options(pld_loop_encoder PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
  if(APPLE)
    set_source_files_properties(${_loop_encoder} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_sources(pld_loop_encoder PRIVATE src/loop_x264.cpp)
    target_link_libraries(pld_loop_encoder PRIVATE pld_x264_stream)
    target_link_libraries(pld_loop_encoder PRIVATE "-framework VideoToolbox" "-framework CoreMedia" "-framework CoreVideo"
      "-framework IOSurface" "-framework CoreFoundation" "-framework Foundation")
  else()
    set_source_files_properties(${_loop_encoder} PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
    target_include_directories(pld_loop_encoder SYSTEM PRIVATE "${PLD_FFNVCODEC_INCLUDE}")
    target_link_libraries(pld_loop_encoder PRIVATE ${CMAKE_DL_LIBS})
  endif()
  # encode-check on it, beside today's sinks and against their file.
  target_sources(pld_media_gpu_test PRIVATE tests/loop_feed.cpp)
  target_include_directories(pld_media_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/gpu/tests")  # builder.h
  target_link_libraries(pld_media_gpu_test PRIVATE pld_loop_encoder pld_loop_outputs)
  target_compile_definitions(pld_media_gpu_test PRIVATE PLD_LOOP_ENCODER)
endif()
