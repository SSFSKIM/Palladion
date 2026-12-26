#pragma once
#include <cstdint>
#include <functional>
#include <span>

#include "palladion/ir/hash.h"
#include "palladion/ir/resource_fn.h"

namespace palladion::render::view3d {

// The frame's owner keeps the returned resource bytes alive through preparation.
using ResourceFn = ir::ResourceFn;

}  // namespace palladion::render::view3d
