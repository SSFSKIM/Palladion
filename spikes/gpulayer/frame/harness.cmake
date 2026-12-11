# The frame harness of spike B (included by frame/CMakeLists.txt): today's 2D path on the layer (frame2d), the
# production reference (prod2d), and pgl-frames, which runs either over W-math or built packages with every
# execution-model change a switch (notes/harness.md).

# The fusion chain (design 4.12): production's conversion with only its binding replaced (port_shaders.py), the fused
# resolve-to-NV12, each also with contraction off; and the harness's small kernels.
foreach(nc "" "_nc")
  set(_ncopt "")
  if(nc)
    set(_ncopt NO_CONTRACT)
  endif()
  pgl_shader(pgl_frame_shaders "${_sh}/fused_nv12.slang" NAME "fused_nv12${nc}" ${_ncopt}
             DEFS "PGL_NV12=1" "PGL_TARGET_BUFFER=1" INCLUDES "${_port}" "${_sh}" DEPENDS ${_ported})
  pgl_shader(pgl_frame_shaders "${_port}/convert_nv12.slang" NAME "convert_nv12${nc}" ${_ncopt} DEPENDS ${_ported})
endforeach()
pgl_shader(pgl_frame_shaders "${_sh}/util.slang" NAME "util")

find_package(blake3 CONFIG REQUIRED)

add_library(pgl_frame2d STATIC frame2d.cpp)
target_include_directories(pgl_frame2d PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
                           PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../src" "${CMAKE_SOURCE_DIR}/cpp/media/include")
target_compile_options(pgl_frame2d PRIVATE -Wall -Wextra)
target_link_libraries(pgl_frame2d PUBLIC pgl pld_render_tier0 PRIVATE pgl_frame_shaders pld_tier0_shaders pld_frame_shaders)

add_library(pgl_prod2d STATIC prod2d.cpp)
target_include_directories(pgl_prod2d PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(pgl_prod2d PRIVATE -Wall -Wextra)
target_link_libraries(pgl_prod2d PUBLIC pld_render_tier0_gpu pld_rhi PRIVATE pld_frame_shaders)

add_executable(pgl-frames "${CMAKE_CURRENT_SOURCE_DIR}/../tools/pgl_frames.cpp")
target_include_directories(pgl-frames PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../src")
target_compile_options(pgl-frames PRIVATE -Wall -Wextra)
target_link_libraries(pgl-frames PRIVATE pgl_frame2d pgl_prod2d pld_perf_pdl pld_render_delegate pld_render_frame
                      pld_render_tier0_overlay BLAKE3::blake3 Threads::Threads)
set_target_properties(pgl-frames PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
