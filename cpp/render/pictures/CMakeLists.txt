# cpp/render/pictures/ — a package's pictures as textures: their smaller copies and the resident store's loader of them
# (C12 N6 and C5's 3D content). Whoever reads a picture on the GPU, a surface or a package's shader, reads these.
pld_library(pld_render_pictures SOURCES src/pictures.cpp src/halve_lanes.cpp PUBLIC_DEPS pld_loop_residency pld_gpu pld_ir DEPS Threads::Threads)

pld_test(pld_render_pictures_test SOURCES tests/pictures_test.cpp DEPS pld_render_pictures)

# A picture that the frame's own graph makes, with its smaller copies (map.h): engine.map.
pld_library(pld_render_map SOURCES src/map.cpp PUBLIC_DEPS pld_graph pld_gpu DEPS pld_pictures_map_shaders pld_render_context pld_motion_composite)
