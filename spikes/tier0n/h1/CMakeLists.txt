# spikes/tier0n/h1/ — H1: Tier 0 on the hardware rasteriser (spans to the right into per-pixel coverage state
# under ordered interlock), its CPU model and its Vulkan harness. Spike code; never landed.
pld_library(tier0n_h1_model SOURCES src/geom.cpp src/model.cpp PUBLIC_DEPS pld_render_tier0 pld_curve)
target_include_directories(tier0n_h1_model PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src")
add_executable(h1-model src/h1_model_main.cpp)
target_link_libraries(h1-model PRIVATE tier0n_h1_model tier0n_common)
set_target_properties(h1-model PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
