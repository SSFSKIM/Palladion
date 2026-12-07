// Shaders built by the toolchain (tools/shaders, C1 FD7): one Slang module compiled at build time to SPIR-V and to
// Metal Shading Language, with its bind-group layouts and threads per group generated from Slang reflection.
//
// A CMake target made with pld_shader_library(<target> ...) gives, for each module <name>.slang, a
//   palladion::rhi::ShaderSource const& <namespace>::<name>()
// declared in the generated header <target>.h. Passes build their modules and layouts from it:
//   ShaderModule* m = createShaderModule(dev, shaders::smoke());
//   BindGroupLayout* frame = createBindGroupLayout(dev, shaders::smoke(), 0);
#pragma once

#include "palladion/rhi/rhi.h"

#include <span>
#include <string_view>

namespace palladion::rhi {

// The layout of one ParameterBlock: group index == the block's declaration order in the module.
struct ShaderGroupLayout {
    const char* block = "";  // the ParameterBlock variable's name
    const char* type = "";   // its element struct's name
    std::span<const BindGroupLayoutEntry> entries;
};

struct ShaderSource {
    const char* name = "";                        // the module's file stem
    std::span<const uint8_t> spirv;               // every entry point; Vulkan
    std::string_view msl;                         // every entry point; Metal, compiled at run time
    std::span<const ShaderEntryPoint> entryPoints;
    std::span<const ShaderGroupLayout> groups;    // groups[g] is group g
    const char* slangVersion = "";
    // Root I6's fallback route to Metal: the module's unoptimised SPIR-V with its parameters preserved, through
    // SPIRV-Cross, one MSL text per entry point in entryPoints order (SPIRV-Cross writes one entry point at a time).
    // Used on a device created with DeviceOptions::spirvCrossMsl; empty for a module with no Metal target.
    std::span<const std::string_view> mslSpirvCross;

    const ShaderEntryPoint* entryPoint(std::string_view name) const;
};

// The module for the device's backend (on Metal, the route Caps::spirvCrossMsl names). Null (and an error on the device)
// if the backend rejects it.
ShaderModule* createShaderModule(Device&, const ShaderSource&);
// The generated layout of group `group`. Null (and a message) if the module has no such group.
BindGroupLayout* createBindGroupLayout(Device&, const ShaderSource&, uint32_t group);

}  // namespace palladion::rhi
