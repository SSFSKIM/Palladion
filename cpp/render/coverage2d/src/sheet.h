// Sharp pictures of drawn nodes on a net. See 2026-12-27-c2-bent-pictures.md.
#pragma once

#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {
// Append the levels to pictures. back maps the frame at rest into source coordinates.
bool sheet(const scene::SoftPicture& soft, const PlacedNet& net, const maps::Affine2d& back, const maps::Box& box,
           int width, int height, SoftStore& store, const CpuResources& resources, std::vector<PlacedPicture>& pictures);
}
