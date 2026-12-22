// One stream of package frames, served in arbitrary order by the loop's
// demand pass. A position is an index, not a scene frame number: it stands
// for a run of the frames asked for that are equal, so the job's stream is
// positions() long and not one for each frame.
#pragma once
#include <cstdint>
#include <memory>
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
// Runs: equal neighbours are one position, drawn once. The scene proves most of
// them equal without describing any; where it cannot, their keys are compared.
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
  // The digest of each frame's description, on as many threads as it is worth. None for a frame that is refused.
  std::vector<std::optional<ir::Hash>> digests(std::span<const std::int64_t> frames, std::uint32_t steps);

 private:
  std::mutex mutex_;
  std::vector<scene::Worker> idle_;
};

// Supply the same frozen registry and resolved preset as the EngineJob.
// The store must serve all mesh requests synchronously. It owns their
// budget charges; no RangeNeed is emitted for an already resident range.
// `keys`, for a caller that has them already: one for each of `frames`, equal only
// where the frames' pictures are. Without them, making a source of Runs describes
// one frame of each run the scene proves that has a neighbour among `frames`.
// Neither says which entity a pixel shows, so with ids only the scene's proof joins.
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
  // Frames that don't follow one another in the scene never share a position.
  std::uint32_t positions() const { return std::uint32_t(runs_.size()); }

 private:
  void join(std::span<const std::int64_t> frames, std::span<const ir::Hash> keys);
  const std::shared_ptr<SceneWorkers> workers_;
  std::vector<scene::OpenedScene::Run> runs_;
  const std::shared_ptr<const graph::RegistrySnapshot> registry_;
  const std::shared_ptr<const graph::ResolvedPreset> preset_;
  const std::shared_ptr<loop::ResidentStore> store_;
  const graph::TodayRoots roots_;
  const ViewBounds bounds_;
  graph::PlanMemo plans_;
};

}  // namespace palladion::render::source
