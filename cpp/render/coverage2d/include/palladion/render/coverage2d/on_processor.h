// The frames of a job that the CPU drew because the front passes refused them (bin.h's Upload::refusal, node.h): the same
// picture, many times slower, and nothing else tells it. Not those that a member leaves to the CPU by choice (LightSteps),
// nor where the device has no front passes: there they are never asked, so nothing was refused.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

namespace palladion::render::coverage2d {

struct OnProcessor {
  uint64_t frames = 0;  // in which it drew something: a step, a kept layer's part or a picture
  uint32_t draws = 0;   // the most of one such
  std::string why;      // that one's refusal, as bin.cpp says it
};

// A job's, shared by its frames.
class ProcessorTally {
 public:
  void add(bool frame, std::string_view why, uint32_t draws) {
    std::lock_guard lock(mutex_);
    found_.frames += frame;
    if (!found_.why.empty() && draws <= found_.draws) return;
    found_.draws = draws, found_.why = why;
  }
  // What came since the last call.
  OnProcessor take() {
    std::lock_guard lock(mutex_);
    return std::exchange(found_, {});
  }

 private:
  std::mutex mutex_;
  OnProcessor found_;
};

// A frame's (regions::Producers::on_processor), which counts it once. A frame made of two pictures has one for each.
class ProcessorFrame {
 public:
  explicit ProcessorFrame(std::shared_ptr<ProcessorTally> job) : job_(std::move(job)) {}
  void refused(std::string_view why, uint32_t draws) const { job_->add(!told_->exchange(true), why, draws); }
  void of_one_frame_with(const ProcessorFrame& other) { told_ = other.told_; }  // before either is drawn

 private:
  const std::shared_ptr<ProcessorTally> job_;
  std::shared_ptr<std::atomic<bool>> told_ = std::make_shared<std::atomic<bool>>(false);
};

}  // namespace palladion::render::coverage2d
