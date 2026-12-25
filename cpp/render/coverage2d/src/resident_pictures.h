// Pictures that paint, in the device's resident memory: written once, and read by every frame and every kept layer's part that names them.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/render/coverage2d/paint.h"
#include "palladion/render/loop/residency.h"

namespace palladion::render::coverage2d {

struct PaintsWith {
  std::shared_ptr<const PictureWords> words;
  uint32_t entity = 0;  // that it paints; 0: a kept layer's
};
struct ResidentPictures {
  std::shared_ptr<const loop::ResidentSet> set;  // null: none lie there
  ResidentPlaces places;                         // by name, among the set's ranges
};
// Each of them once, in this order, in at most `room` bytes: one without a place there goes with the frame.
ResidentPictures keep_pictures(loop::ResidentStore& store, const std::vector<PaintsWith>& pictures, uint64_t room);

}  // namespace palladion::render::coverage2d
