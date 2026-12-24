# perf/tools/motionblur/ — a study: how few 3D views, blurred along their motion, look like a long exposure. CPU only.
# On demand; no renderer depends on it.
add_executable(pld-motion-blur EXCLUDE_FROM_ALL motion_blur.cpp)
target_compile_options(pld-motion-blur PRIVATE -Wall -Wextra -O3 -march=native -fno-math-errno -fno-trapping-math)
target_link_libraries(pld-motion-blur PRIVATE pld_scene)
target_compile_definitions(pld-motion-blur PRIVATE AGX_TABLE="${CMAKE_SOURCE_DIR}/cpp/render/frame/colour/agx_contrast.spi1d")
set_target_properties(pld-motion-blur PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
