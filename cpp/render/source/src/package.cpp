#include "palladion/render/source/package.h"

#include <stdexcept>
#include <string>
#include <utility>

#include "palladion/eval/scene.h"
#include "palladion/graph/key.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::source {

PackageSource::PackageSource(std::shared_ptr<const scene::OpenedScene> scene, std::vector<std::int64_t> frames,
                             std::shared_ptr<const graph::RegistrySnapshot> registry,
                             std::shared_ptr<const graph::ResolvedPreset> preset,
                             std::shared_ptr<loop::ResidentStore> store, graph::TodayRoots roots)
    : scene_(std::move(scene)), frames_(std::move(frames)), registry_(std::move(registry)), preset_(std::move(preset)),
      store_(std::move(store)), roots_(std::move(roots)) {
  if (!scene_ || !registry_ || !preset_ || !preset_->table.settings || !store_)
    throw std::invalid_argument("package source requires an opened scene, registry, preset settings and resident store");
}

std::shared_ptr<const loop::Described> PackageSource::describe(std::uint32_t stream, std::uint32_t pos) {
  auto result = std::make_shared<loop::Described>();
  if (stream != 0 || pos >= frames_.size()) {
    result->refusal = "no package frame at stream " + std::to_string(stream) + ", position " + std::to_string(pos);
    return result;
  }
  const auto frame = frames_[pos];
  auto refuse = [&](const std::string& why) {
    result->refusal = "scene frame " + std::to_string(frame) + ": " + why;
    return result;
  };
  if (frame < 0 || frame >= scene_->duration()) return refuse("outside package duration");

  // N1's opened scene is shared. A worker's evaluation scratch and memos
  // are not: neither an earlier position nor thread affinity is required.
  const auto& settings = *preset_->table.settings;
  ir::Diagnostics diagnostics;
  auto description = scene::Worker(scene_).describe(frame, settings.shutter_steps, diagnostics);
  if (!description || diagnostics.has_errors()) {
    std::string why = "frame description failed";
    for (const auto& item : diagnostics.items()) why += "\n" + item.to_json();
    return refuse(why);
  }
  auto built = graph::build_today(*description, *registry_, roots_);
  if (!built.graph) {
    std::string why = "graph construction failed";
    for (const auto& error : built.errors) why += "\n" + error.to_string();
    return refuse(why);
  }
  auto shaped = plans_.get(*built.graph, *preset_, *registry_);
  if (!shaped.plan) return refuse("graph lowering failed: " + shaped.error);

  regions::ResourceFn resources = [scene = scene_](const ir::Hash& id) {
    return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{});
  };
  regions::Producers data;
  try {
    for (const auto& node : built.graph->nodes()) {
      if (node.kind->id == "engine.overlay2d") return refuse("engine.overlay2d: no package producer yet");
      if (node.kind->id == "engine.view3d" && !data.view)
        data.view = std::make_shared<const view3d::FrameData>(description, settings, resources, *store_);
    }
    result->context = std::make_shared<const regions::FrameContext>(description, settings, std::move(resources),
                                                                   std::move(data));
  } catch (const std::exception& e) {
    // acquire_mesh names the content. Add its package draw(s) to the
    // diagnostic only; never use diagnostic text to decide what to run.
    std::string why = e.what();
    const auto& draws = description->scene3->draws;
    for (std::size_t i = 0; i < draws.size(); ++i)
      if (draws[i].kind == scene::Draw3::Kind::Mesh && why.contains(draws[i].mesh.hex()))
        why += " (draw " + std::to_string(i) + ", entity " + std::to_string(draws[i].entity) + ")";
    return refuse("frame preparation failed: " + why);
  }
  result->graph = std::make_shared<const graph::Graph>(std::move(*built.graph));
  result->canonical = std::move(shaped.canonical);
  result->plan = std::move(shaped.plan);
  // The loop's 64-bit record join field, never used for cache identity.
  const auto key = graph::frame_key(*result->graph);
  for (unsigned i = 0; i < 8; ++i) result->frameKey |= std::uint64_t(key.bytes[i]) << (8 * i);
  return result;
}

}  // namespace palladion::render::source
