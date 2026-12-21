// One stream of package frames, served in arbitrary order by the loop's
// demand pass. The position is an index, not a scene frame number.
#pragma once
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "palladion/graph/today.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/residency.h"
#include "palladion/scene/frame_program.h"

namespace palladion::render::source {

enum class ViewBounds { Whole, Swept };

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
class PackageSource final : public loop::JobSource {
 public:
  PackageSource(std::shared_ptr<SceneWorkers> workers, std::vector<std::int64_t> frames,
                std::shared_ptr<const graph::RegistrySnapshot> registry,
                std::shared_ptr<const graph::ResolvedPreset> preset, std::shared_ptr<loop::ResidentStore> store,
                graph::TodayRoots roots = {{graph::OutputKind::Rgba8}, false, false},
                ViewBounds bounds = ViewBounds::Whole);

  std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override;

 private:
  const std::shared_ptr<SceneWorkers> workers_;
  const std::vector<std::int64_t> frames_;
  const std::shared_ptr<const graph::RegistrySnapshot> registry_;
  const std::shared_ptr<const graph::ResolvedPreset> preset_;
  const std::shared_ptr<loop::ResidentStore> store_;
  const graph::TodayRoots roots_;
  const ViewBounds bounds_;
  graph::PlanMemo plans_;
};

}  // namespace palladion::render::source
