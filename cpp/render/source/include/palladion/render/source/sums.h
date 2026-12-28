// Frames whose light is a sum of many samples (cpp/render/traced), each made one sum after another until it is good enough: a sum has
// a position of its own in the job's stream, goes on from the one that the position before left in the store, and leaves its own. So
// no work is longer than a sum, a picture that someone asks for meanwhile comes between two, and a job that was stopped goes on
// from the last sum that was done. How many a frame takes nobody knows before: each sum tells how good it is (traced::State), and
// the stream stays open until the last frame's picture (loop::StreamSpec::open).
//
// A frame's picture is the sum after the first that is good enough: two are on their way at once, or the card would wait for the
// processors to read what each one tells. That hangs on nothing but the sums, whose bytes hang on the frame alone, so a frame is
// the same bytes wherever it was stopped and whatever came between.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "palladion/graph/plan.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/traced/traced.h"

namespace palladion::render::source {

/// Where all the sources of a job of sums (SumsSource::With::of) keep their plans: that of a frame's n sums is the next frame's too, and each is lowered from the one before.
/// It has room for a few hundred of them.
std::shared_ptr<graph::PlanMemo> plans_of_sums();

class SumsSource final : public loop::JobSource {
 public:
  struct With {
    /// The source of the same frames with the first so many of their sums (graph::TodayRoots::sums).
    std::function<std::shared_ptr<loop::JobSource>(std::uint32_t sums)> of;
    /// By frame, whether it has such a sum: one with nothing in 3D is one position. Its size is how many those sources have.
    std::vector<bool> has;
    /// When a sum is good enough, and after how many sums a frame ends though none was.
    traced::Enough enough;
    std::uint32_t most = 1;
    /// And after so many samples a pixel in the mean; 0: no such end.
    float most_samples = 0;
    /// How many sums of a description are in the store (loop::Engine::standing, with the job's own); none: a frame that was begun
    /// before is made from the beginning.
    std::function<loop::Engine::Standing(const loop::Described&)> standing{};
    /// What each sum of a frame says of itself as it is done, on the stream's thread.
    std::function<void(std::uint32_t frame, const traced::State&)> heard{};
    /// Each frame once its picture is made, in their order, with its sums: the last of them is in the store then. On the stream's thread.
    std::function<void(std::uint32_t frame, std::uint32_t sums)> whole{};
  };
  explicit SumsSource(With);
  /// Of the one stream of its job, which is open: the positions that it begins with.
  std::uint32_t positions() const;
  /// Once the job is added: `more` is Engine::extend for its stream. From here on, on the threads of the engine.
  void begin(std::function<void(loop::StreamMore)> more);
  /// What the sum of a frame's picture said of itself; none of a frame that has none, and before its picture is given out.
  std::optional<traced::State> state(std::uint32_t frame) const;
  /// Whether a frame's picture is what was asked for, once it is given out: the sum after one that was good enough is made without a look at
  /// what it tells, and may have met light that no sum before it had; or a frame ended with its last sum, though none was good enough.
  enum class Met { Yes, LightFoundLate, Ended };
  Met met(std::uint32_t frame) const;
  std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override;
  std::uint32_t frames(std::uint32_t stream, std::uint32_t pos) const override;  // 0 but for a frame's picture
  void told(std::uint32_t stream, std::uint32_t pos, std::span<const std::byte> words) override;

 private:
  struct At {
    std::uint32_t frame = 0, step = 0;
    std::uint32_t sums = 0;  // of the picture; 0: it is a sum on the way there, the `step`th of the frame's positions
  };
  // The sum that stood in the store as the first of a frame's positions was described; 0: none did.
  std::uint32_t begun(std::uint32_t stream, std::uint32_t frame);
  bool ends(const traced::State&) const;  // whether a frame gets no more, good or not
  void next_frames();  // under m_: positions up to and with the next frame that has a sum
  void extend(std::unique_lock<std::mutex>);
  // The source of so many sums. A few are kept, those asked for last: each has whole graphs of its frames, as long as their sums.
  std::shared_ptr<loop::JobSource> of(std::uint32_t sums);
  const With with_;
  std::vector<std::uint32_t> frames_;  // each frame's, once it is whole
  mutable std::mutex m_;
  std::vector<std::pair<std::uint32_t, std::shared_ptr<loop::JobSource>>> kept_;
  std::vector<At> at_;                  // by position
  std::uint32_t frame_ = 0;             // the one that is being made, or past the last
  std::uint32_t steps_ = 0;             // its positions so far
  std::map<std::uint32_t, std::uint32_t> begun_;  // by frame
  std::map<std::uint32_t, traced::State> states_;
  std::function<void(loop::StreamMore)> more_;
};

// The same frames for a sink with surfaces of its own (loop::Sink::ring): it has one for every position, and so none for a sum. They are
// drawn by a job beside that of their sums, each once its last sum is in the store (SumsSource::With::whole).
class SummedSource final : public loop::JobSource {
 public:
  /// `of`: as SumsSource::With has it; `frames`: how many it is of; `extend`: Engine::extend for its stream, which is open and
  /// begins with no position.
  SummedSource(std::function<std::shared_ptr<loop::JobSource>(std::uint32_t sums)> of, std::uint32_t frames, std::function<void(loop::StreamMore)> extend);
  void whole(std::uint32_t frame, std::uint32_t sums);
  std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override;
  std::uint32_t frames(std::uint32_t, std::uint32_t pos) const override { return counts_.at(pos); }

 private:
  const std::function<std::shared_ptr<loop::JobSource>(std::uint32_t)> of_;
  const std::function<void(loop::StreamMore)> extend_;
  std::vector<std::uint32_t> counts_;  // SumsSource::frames of a frame's picture
  std::mutex m_;
  std::vector<std::uint32_t> sums_;  // of each frame that is whole
};

}  // namespace palladion::render::source
