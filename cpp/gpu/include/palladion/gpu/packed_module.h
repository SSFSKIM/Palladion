// What tools/shaders' gpu mode generates is made with this: a module whose code lies packed in the program (zstd). Every
// program that draws holds all the kernels it may ask for, 90 MB of SPIR-V and Metal text that packs to a fifth.
#pragma once
#include "palladion/gpu/gpu.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace palladion::gpu {
// The module `id` with its code unpacked, and nothing else set. The code is the program's own, so one that can't be read
// means a damaged file: it ends the program with a message that says so.
std::shared_ptr<ShaderModule> unpackedModule(std::string id, std::span<const uint8_t> spirv, std::span<const uint8_t> msl);
}  // namespace palladion::gpu
