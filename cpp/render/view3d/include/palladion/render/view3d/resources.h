#pragma once
#include <cstdint>
#include <functional>
#include <span>

#include "palladion/ir/hash.h"

namespace palladion::render::view3d {

// The frame's owner keeps the returned resource bytes alive through preparation.
using ResourceFn = std::function<std::span<const std::uint8_t>(const ir::Hash&)>;

}  // namespace palladion::render::view3d
