# Zero-copy video encode on the L4 (spikes/s3/notes/enc-l4.md).
#   s3enc       harness: readback -> NVENC, Vulkan external memory -> CUDA -> NVENC, Vulkan Video; cheap source or W-3d
#   s3vvtest    Vulkan Video encoder self-test on synthetic NV12 frames
# NVENC and CUDA are loaded at run time through FFmpeg's nv-codec-headers (n13.0.19.1 = NVENC API 13.0, what driver 580 offers).
# encode/linux/setup.sh puts them next to the build directory (~/<S3_L4_DIR>/third); without them s3enc is skipped.
set(NVCODEC_INCLUDE "${CMAKE_BINARY_DIR}/../third/nv-codec-headers/include" CACHE PATH "nv-codec-headers include directory")
file(GLOB ENC_RENDERER_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../renderer/*.cpp)
list(FILTER ENC_RENDERER_SRC EXCLUDE REGEX "draws_bench\\.cpp$")   # the draw-recording benchmark belongs to the s3 binary
if(NOT EXISTS ${NVCODEC_INCLUDE}/ffnvcodec/nvEncodeAPI.h)
  message(STATUS "s3enc skipped: no nv-codec-headers in ${NVCODEC_INCLUDE} (run encode/linux/setup.sh)")
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/s3enc.cpp)
  add_executable(s3enc s3enc.cpp nvenc.cpp ${ENC_RENDERER_SRC})
  target_include_directories(s3enc PRIVATE ${NVCODEC_INCLUDE} ${CMAKE_CURRENT_SOURCE_DIR}/../.. ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party ${CMAKE_CURRENT_SOURCE_DIR}/../../app)
  target_link_libraries(s3enc PRIVATE s3rhi dl pthread)
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/vv_selftest.cpp)
  add_executable(s3vvtest vv_selftest.cpp)
  target_include_directories(s3vvtest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../.. ${CMAKE_CURRENT_SOURCE_DIR}/../../app)
  target_link_libraries(s3vvtest PRIVATE s3rhi dl pthread)
endif()
