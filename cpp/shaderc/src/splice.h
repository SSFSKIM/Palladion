// A kernel put together from two compiled modules: the engine's, which holds a stand-in for the author's code, and the author's, which
// holds that code. The first is the same for every edit and is compiled once; so an edit costs what the author wrote and no more.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/shaderc/spirv.h"

namespace palladion::shaderc {

/// `shell` with the functions called `names` taken from `part`, with all that they need, and those called `engines`, which `part` calls,
/// its own; none of either is asked for by the driver to be kept apart. Null, with why, where the two do not fit: the caller then compiles
/// the kernel whole. Reads the modules as SPIRV-Tools leaves them, with their names.
std::optional<std::vector<std::uint32_t>> spliced(const Module& shell, const Module& part, const std::vector<std::string_view>& names, const std::vector<std::string_view>& engines, std::string& why);

}  // namespace palladion::shaderc
