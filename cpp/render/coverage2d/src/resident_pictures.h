// Pictures that paint, in the device's resident memory: written once, and read by every frame and every kept layer's part that names them.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/coverage2d/frame_data.h"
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
// What paints a frame's cards, by the names that a PictureHistory knows them by.
void add_pictures(const DrawnCards& of, uint32_t step, std::vector<std::pair<PictureHistory::Draw, ir::Hash>>& names, std::vector<PaintsWith>& all);

}  // namespace palladion::render::coverage2d
