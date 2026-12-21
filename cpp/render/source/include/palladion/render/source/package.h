// One stream of package frames, served in arbitrary order by the loop's
// demand pass. The position is an index, not a scene frame number.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/graph/today.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/residency.h"
#include "palladion/scene/frame_program.h"

namespace palladion::render::source {

// Supply the same frozen registry and resolved preset as the EngineJob.
// The store must serve all mesh requests synchronously. It owns their
// budget charges; no RangeNeed is emitted for an already resident range.
class PackageSource final : public loop::JobSource {
 public:
  PackageSource(std::shared_ptr<const scene::OpenedScene> scene, std::vector<std::int64_t> frames,
                std::shared_ptr<const graph::RegistrySnapshot> registry,
                std::shared_ptr<const graph::ResolvedPreset> preset, std::shared_ptr<loop::ResidentStore> store,
                graph::TodayRoots roots = {{graph::OutputKind::Rgba8}, false, false});

  std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override;

 private:
  const std::shared_ptr<const scene::OpenedScene> scene_;
  const std::vector<std::int64_t> frames_;
  const std::shared_ptr<const graph::RegistrySnapshot> registry_;
  const std::shared_ptr<const graph::ResolvedPreset> preset_;
  const std::shared_ptr<loop::ResidentStore> store_;
  const graph::TodayRoots roots_;
  graph::PlanMemo plans_;
};

}  // namespace palladion::render::source
