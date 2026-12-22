// One stream of package frames, served in arbitrary order by the loop's
// demand pass. A position is an index, not a scene frame number: it stands
// for a run of the frames asked for that the scene proves equal, so the job's
// stream is positions() long and not one for each frame.
#pragma once
#include <cstdint>
#include <memory>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include "palladion/graph/today.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/residency.h"
#include "palladion/scene/frame_program.h"

namespace palladion::render::source {

enum class ViewBounds { Whole, Swept };
// Runs: equal neighbours are drawn once. Those the scene proves equal are one
// position. Where it cannot say, a position whose description turns out equal to
// the one before repeats that picture (loop::Described::repeats).
// Frames: each frame is a position of its own (what a run is checked against).
enum class Positions { Runs, Frames };

// Share one of these between jobs using the same opened scene. Workers
// are exclusive during N1 evaluation, not tied to an OS thread. At most
// the high-water mark of concurrent evaluations survives for reuse.
class SceneWorkers final {
 public:
  explicit SceneWorkers(std::shared_ptr<const scene::OpenedScene> opened);
  const std::shared_ptr<const scene::OpenedScene> scene;
  std::shared_ptr<const scene::FrameDescription> describe(std::int64_t frame, std::uint32_t steps,
                                                          ir::Diagnostics& diagnostics);

 private:
  std::mutex mutex_;
  std::vector<scene::Worker> idle_;
};

// Supply the same frozen registry and resolved preset as the EngineJob.
// The store must serve all mesh requests synchronously. It owns their
// budget charges; no RangeNeed is emitted for an already resident range.
// `keys`, for a caller that has them already: one for each of `frames`, equal only
// where the frames' pictures are. They join in place of the scene's proof, and
// nothing is compared later. Neither a key nor a description's digest says which
// entity a pixel shows, so with ids only the scene's proof joins.
class PackageSource final : public loop::JobSource {
 public:
  PackageSource(std::shared_ptr<SceneWorkers> workers, std::vector<std::int64_t> frames,
                std::shared_ptr<const graph::RegistrySnapshot> registry,
                std::shared_ptr<const graph::ResolvedPreset> preset, std::shared_ptr<loop::ResidentStore> store,
                graph::TodayRoots roots = {{graph::OutputKind::Rgba8}, false, false},
                ViewBounds bounds = ViewBounds::Whole, Positions positions = Positions::Runs,
                std::span<const ir::Hash> keys = {});

  std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override;
  std::uint32_t frames(std::uint32_t stream, std::uint32_t pos) const override;
  bool mayRepeat(std::uint32_t stream) const override;
  // Frames that don't follow one another in the scene never share a position.
  std::uint32_t positions() const { return std::uint32_t(runs_.size()); }

  // The positions that repeat no other, of those described so far: once a job has ended, the pictures it drew.
  std::uint32_t drawn() const;

 private:
  struct Described {
    std::shared_ptr<const scene::FrameDescription> description;
    ir::Diagnostics diagnostics;
  };
  // One position's description, made by the first call that needs it: its own, or the next position's to compare with.
  struct Evaluation {
    enum class State : std::uint8_t { None, Running, Done } state = State::None;
    bool compared = false;  // with the position before it, whose last frame comes right before its first
    std::optional<bool> repeats;
    std::optional<ir::Hash> digest;  // none if refused
    std::optional<Described> kept;   // made for the next position, until its own call takes it
  };
  // A thread that evaluates waits for no other, so one that waits here is never waited for: any order of calls ends.
  Described evaluate(std::uint32_t pos, bool own);
  bool repeats(std::uint32_t pos);
  const std::shared_ptr<SceneWorkers> workers_;
  std::vector<scene::OpenedScene::Run> runs_;
  const std::shared_ptr<const graph::RegistrySnapshot> registry_;
  const std::shared_ptr<const graph::ResolvedPreset> preset_;
  const std::shared_ptr<loop::ResidentStore> store_;
  const graph::TodayRoots roots_;
  const ViewBounds bounds_;
  graph::PlanMemo plans_;
  mutable std::mutex mutex_;
  std::condition_variable evaluated_;
  std::vector<Evaluation> evaluations_;  // a position each; empty where nothing is compared
};

}  // namespace palladion::render::source
