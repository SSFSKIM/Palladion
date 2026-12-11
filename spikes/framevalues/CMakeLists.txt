# Spike C (archrev 2026-12-10): the resident scene plus a per-frame block of values, measured
# against production's FrameSnapshot path. Never lands: the branch spike/frame-values stays local.
find_package(blake3 CONFIG REQUIRED)
add_executable(pld-fv src/main.cpp src/program.cpp src/reconstruct.cpp src/variance.cpp)
target_compile_options(pld-fv PRIVATE -Wall -Wextra)
target_include_directories(pld-fv PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/src")
target_link_libraries(pld-fv PRIVATE pld_ir_build BLAKE3::blake3)
