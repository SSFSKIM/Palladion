// Frames whose light is a sum of many samples (cpp/render/traced), each made part by part: a part has a position of its own in
// the job's stream, goes on from the sum that the one before left in the store, and leaves its own. So no work is longer than a
// part, a picture that someone asks for meanwhile comes between two, and a job that was stopped goes on from the last part that was
// done. Every part's graph has the whole sum up to its end, by the same nodes: where the store has none of it, it is made from the
// beginning, and how it was cut changes no byte.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include "palladion/render/loop/engine.h"

namespace palladion::render::source {

class SumsSource final : public loop::JobSource {
 public:
  /// `of`: the source of the same frames with the first so many of their sums (graph::TodayRoots::sums). `ends`: traced::parts_of. `frames`: how many positions these
  /// sources have. `standing`: how many sums of a description are in the store (loop::Engine::standing, with the job's own); none: a
  /// frame that was begun before is made from the first part that the store has no sum of.
  SumsSource(const std::function<std::shared_ptr<loop::JobSource>(std::uint32_t sums)>& of, std::vector<std::uint32_t> ends, std::uint32_t frames,
             std::function<std::uint32_t(const loop::Described&)> standing = {});
  std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override;
  std::uint32_t frames(std::uint32_t stream, std::uint32_t pos) const override;  // 0 but for a frame's last part
  std::uint32_t positions() const { return frames_ * std::uint32_t(of_.size()); }

 private:
  std::vector<std::shared_ptr<loop::JobSource>> of_;
  // The part whose sum was in the store as the first of a frame's positions was described: those before it have nothing left to
  // make, and are described as that one.
  std::uint32_t begun(std::uint32_t stream, std::uint32_t frame);
  const std::vector<std::uint32_t> ends_;
  const std::uint32_t frames_;
  const std::function<std::uint32_t(const loop::Described&)> standing_;
  std::mutex m_;
  std::map<std::uint32_t, std::uint32_t> begun_;  // by frame
};

}  // namespace palladion::render::source
