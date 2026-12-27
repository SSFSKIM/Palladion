// view3d::kSpace (view3d/bodies.h): what the shaders a package brings draw in space (package.fbs Density.shader;
// palladion.space's IAlongRay), one node for each such thing and step of the shutter. Its kernel walks along the lines of sight
// of the tiles of 8 x 8 texels that may meet the thing, and leaves how light and cover grow on the way, whatever stands in it:
// solids, panes, cards and the air's layers read what lies before them.
//
// For Vulkan alone, as the views that read it are.
#pragma once
#include <memory>

#include "palladion/graph/registry.h"
#include "palladion/render/package/package.h"

namespace palladion::render::materials {

/// The implementation, with the package's shaders of that point. Nothing where the package has none.
void add_space(graph::Registry& r, std::shared_ptr<const package::Package> package);

}  // namespace palladion::render::materials
