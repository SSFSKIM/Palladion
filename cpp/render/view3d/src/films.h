// Films: a view's see-through meshes that lie in one plane. Where one covers 8 x 8 pixels whole, the resolve reads it from a
// record (shaders/view3d/flat_walk.slang); the raster puts only what is left of it on the pixels' lists.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {

struct Films {
  static constexpr std::size_t kMost = 1024;
  abi::FilmSight sight{};
  std::vector<abi::Film> films;  // the last of the view's draws first: of two at the same depth it is in front
  std::vector<abi::FilmSpan> spans;
};

// Of a step of a view. Null: none covers enough.
std::shared_ptr<const Films> find_films(const PreparedView&, std::uint32_t step, const scene::CameraStep&, std::uint32_t width,
                                        std::uint32_t height, const ResourceFn&);

}  // namespace palladion::render::view3d
