# Zero-copy video encode on the L4 (spikes/s3/notes/enc-l4.md).
#   s3enc       harness: readback -> NVENC, Vulkan external memory -> CUDA -> NVENC, Vulkan Video; cheap source or W-3d
#   s3vvtest    Vulkan Video encoder self-test on synthetic NV12 frames
# NVENC and CUDA are loaded at run time through FFmpeg's nv-codec-headers (n13.0.19.1 = NVENC API 13.0, what driver 580 offers).
set(NVCODEC_INCLUDE "$ENV{HOME}/s3-enc-l4/third/nv-codec-headers/include" CACHE PATH "nv-codec-headers include directory")
file(GLOB ENC_RENDERER_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../renderer/*.cpp)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/s3enc.cpp)
  add_executable(s3enc s3enc.cpp nvenc.cpp ${ENC_RENDERER_SRC})
  target_include_directories(s3enc PRIVATE ${NVCODEC_INCLUDE} ${CMAKE_CURRENT_SOURCE_DIR}/../.. ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party ${CMAKE_CURRENT_SOURCE_DIR}/../../app)
  target_link_libraries(s3enc PRIVATE s3rhi dl pthread)
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/vv_selftest.cpp)
  add_executable(s3vvtest vv_selftest.cpp)
  target_include_directories(s3vvtest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../.. ${CMAKE_CURRENT_SOURCE_DIR}/../../app)
  target_link_libraries(s3vvtest PRIVATE s3rhi dl pthread)
endif()
