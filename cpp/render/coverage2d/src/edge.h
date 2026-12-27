// A draw's soft edge, placed (edge.cpp).
#pragma once
#include "palladion/render/coverage2d/paint.h"
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {

// The part of a very large outline that a plane's frame can see, in its pixels (plane_draw.cpp).
scene::Path32 clipped_edge(const scene::Path32& path, const scene::Affine2d& px, int width, int height, double margin);

// Gives `paint`, the draw's, its edge. False where nothing of the draw shows.
bool paint_edge(const scene::Draw2& draw, const scene::Affine2d& px, int width, int height, const CpuResources& resources,
                SoftStore& store, Placed& to, Paint& paint, const PlacedNet* net);

// A grain, `px` taking what it lies in to pixels: its image's place among `pictures`, and how strong it is there; 0 for none.
struct PlacedGrain {
  uint32_t at = 0;
  float strength = 0;
};
PlacedGrain place_grain(const scene::Grain& grain, const scene::Affine2d& px, const CpuResources& resources, SoftStore& store,
                        std::vector<PlacedPicture>& pictures, const PlacedNet* net);

}  // namespace palladion::render::coverage2d
