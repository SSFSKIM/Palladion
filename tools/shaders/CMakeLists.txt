# tools/shaders/ — owner K2 (C1 FD2): the shader toolchain. The top-level build
# adds this directory before every shaders/ directory, so a CMake function
# defined here (for example one that compiles Slang to SPIR-V and MSL) is in
# scope there. A stub from K0.
add_custom_target(pld_shader_toolchain)
