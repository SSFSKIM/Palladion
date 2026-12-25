// Frames whose light is a sum of many samples (cpp/render/traced), each made part by part: a part has a position of its own in
// the job's stream, goes on from the sum that the one before left in the store, and leaves its own. So no work is longer than a
// part, a picture that someone asks for meanwhile comes between two, and a job that was stopped goes on from the last part that was
// done. Every part's graph has the whole sum up to its end, by the same nodes: where the store has none of it, it is made from the
// beginning, and how it was cut changes no byte.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "palladion/render/loop/engine.h"

namespace palladion::render::source {

class SumsSource final : public loop::JobSource {
 public:
  /// `of`: the source of the same frames with so many samples a pixel. `ends`: how many each part of a frame ends with, rising, the
  /// last the frame's own (traced::parts_of). `frames`: how many positions these sources have.
  SumsSource(const std::function<std::shared_ptr<loop::JobSource>(std::uint32_t samples)>& of, const std::vector<std::uint32_t>& ends, std::uint32_t frames);
  std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override;
  std::uint32_t frames(std::uint32_t stream, std::uint32_t pos) const override;  // 0 but for a frame's last part
  std::uint32_t positions() const { return frames_ * std::uint32_t(of_.size()); }

 private:
  std::vector<std::shared_ptr<loop::JobSource>> of_;
  const std::uint32_t frames_;
};

}  // namespace palladion::render::source
