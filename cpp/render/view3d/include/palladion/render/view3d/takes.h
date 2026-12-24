// What a ray loses at the things that do not end it: a word for each draw, and for those whose images let light through a
// record of each such image, which a kernel reads at the place that the ray meets (shaders/rays/let_by.slang).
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
  /// asks about. With the upper bit, the first of its records. Empty where no word would be other than 0.
  std::vector<std::uint32_t> words;
  std::uint32_t images = 0;  // the records
  ir::Hash hash{};           // of it all, wherever the device has the images; zero where `words` is empty

  /// Whether every word but the images' is at most `most`, and there is no image.
  bool at_most(std::uint32_t most) const;
  std::size_t bytes() const;  // the words and then the records, a multiple of 16
  /// Writes them at `at` from `base`, a multiple of 16, which the kernel names the records from. Of a frame's attempt alone,
  /// as FrameData::put_images: they hold the addresses of what it has loaded.
  /// Null serves where there is no image.
  void put(const FrameData*, std::byte* base, std::size_t at) const;
};
/// `asks`: whether rays may meet the draw. Only what is translucent or has holes takes less than all.
Takes takes_of(const scene::Scene3&, const std::function<bool(const scene::Draw3&)>& asks);
std::uint32_t takes(float opacity);

}  // namespace palladion::render::view3d
