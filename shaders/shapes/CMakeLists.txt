# shaders/shapes/ — meshes whose points are data over time, posed at a frame's moments (cpp/render/shapes). NO_CONTRACT: tools/shaders/CMakeLists.txt.
pld_gpu_shader_library(pld_shapes_shaders NAMESPACE palladion::render::shapes::shaders NO_CONTRACT SOURCES shapes.slang boxes.slang copy_forms.slang)
