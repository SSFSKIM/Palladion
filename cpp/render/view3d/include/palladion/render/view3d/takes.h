// What a ray loses at the things that do not end it: a word for each draw, for those whose images let light through a
// record of each such image, and for those that cutters take part of away one of these, which a kernel reads at the place that
// the ray meets (shaders/rays/let_by.slang).
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {
struct FrameData;

struct Takes {
  /// By draw, of the light that goes through a side of it: 1 << 20 for each half, 1 << 30 for all, 0 for one that nothing
  /// asks about. With the upper bit, the first of its images; with the one below it too, its cutters. Empty where no word would be other than 0.
  /// A copy with an opacity of its own takes as much less as its instance says (rays/let_by.slang, thinned).
  std::vector<std::uint32_t> words;
  std::uint32_t images = 0;  // the records of images
  struct Cut {
    std::uint32_t draw, next;  // `next`: the draw's word without its cutters
  };
  std::vector<Cut> cuts;  // the draws that cutters take part of away, ascending
  /// The draws whose shader says it, ascending: a kernel that can't ask it takes nothing there, and one that can asks them
  /// beside this (rays/asks.slang; scene::ShaderCall::lets_through).
  std::vector<std::uint32_t> told;
  ir::Hash hash{};           // of it all, wherever the device has the images; zero where `words` is empty

  /// Whether every word is at most `most`, and there is no image, no cutter and no shader.
  bool at_most(std::uint32_t most) const;
  bool some(std::uint32_t draw) const;  // whether it may take any
  std::size_t bytes() const;  // the words and then the records, a multiple of 16
  /// Writes them at `at` from `base`, a multiple of 16, which the kernel names the records from, for a view of shutter step
  /// `step`. Of a frame's attempt alone, as FrameData::put_images: they hold the addresses of what it has loaded.
  /// Null serves where there is no record.
  void put(const FrameData*, std::uint32_t step, std::byte* base, std::size_t at) const;
};
/// `asks`: whether rays may meet the draw. Only what is translucent or has holes takes less than all.
Takes takes_of(const scene::Scene3&, const std::function<bool(const scene::Draw3&)>& asks);
std::uint32_t takes(float opacity);

}  // namespace palladion::render::view3d
