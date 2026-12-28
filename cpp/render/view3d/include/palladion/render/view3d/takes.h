// What a ray loses at the things that do not end it: a word for each draw, for those whose images let light through a
// record of each such image, and for those that cutters take part of away one of these, which a kernel reads at the place that
// the ray meets (shaders/rays/let_by.slang).
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {
struct FrameData;

struct Takes {
  /// By draw, of the light that goes through a side of it: 1 << 20 for each half, 1 << 30 for all, 0 for one that nothing
  /// asks about. With the upper bit, the first of its images; with the one below it too, its cutters. Empty where no word would be other than 0.
  std::vector<std::uint32_t> words;
  std::uint32_t images = 0;  // the records of images
  struct Cut {
    std::uint32_t draw, next;  // `next`: the draw's word without its cutters
  };
  std::vector<Cut> cuts;  // the draws that cutters take part of away or that something is painted onto, ascending
  std::uint32_t marks = 0;   // the records of what is painted onto them
  std::size_t tree_bytes = 0;  // and which of them are where (mark_tree.h)
  ir::Hash hash{};           // of it all, wherever the device has the images; zero where `words` is empty

  /// Whether every word is at most `most`, and there is no image and no cutter.
  bool at_most(std::uint32_t most) const;
  std::size_t bytes(std::size_t moments = 1) const;  // the words and then the records, a multiple of 16
  /// Writes them at `at` from `base`, a multiple of 16, which the kernel names the records from, for a view of shutter step
  /// `step`. Of a frame's attempt alone, as FrameData::put_images: they hold the addresses of what it has loaded.
  /// Null serves where there is no record. For lamp rays over a moving cut, one cutter record for each ray
  /// moment instead, at the steps in `moments`.
  void put(const FrameData*, std::uint32_t step, std::byte* base, std::size_t at, std::span<const std::uint32_t> moments = {}) const;
};
/// `asks`: whether rays may meet the draw. Only what is translucent or has holes takes less than all.
/// `lamps`: they are a lamp's. A clear solid that fades takes its opacity from them, by its two sides together.
Takes takes_of(const scene::Scene3&, const std::function<bool(const scene::Draw3&)>& asks, bool lamps = false);
std::uint32_t takes(float opacity);

}  // namespace palladion::render::view3d
