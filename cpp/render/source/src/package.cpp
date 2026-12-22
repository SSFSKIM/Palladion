#include "palladion/render/source/package.h"

#include <algorithm>
#include <atomic>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include "palladion/eval/scene.h"
#include "palladion/graph/key.h"
#include "palladion/render/overlay2d/frame_data.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::source {

SceneWorkers::SceneWorkers(std::shared_ptr<const scene::OpenedScene> opened) : scene(std::move(opened)) {
  if (!scene) throw std::invalid_argument("scene workers require an opened scene");
}

std::shared_ptr<const scene::FrameDescription> SceneWorkers::describe(std::int64_t frame, std::uint32_t steps,
                                                                     ir::Diagnostics& diagnostics) {
  std::optional<scene::Worker> worker;
  {
    std::lock_guard lock(mutex_);
    if (!idle_.empty()) {
      worker.emplace(std::move(idle_.back()));
      idle_.pop_back();
    }
  }
  if (!worker) worker.emplace(scene);
  // Don't return a worker that threw partway through advancing the scene.
  auto description = worker->describe(frame, steps, diagnostics);
  {
    std::lock_guard lock(mutex_);
    idle_.push_back(std::move(*worker));
  }
  return description;
}

std::vector<std::optional<ir::Hash>> SceneWorkers::digests(std::span<const std::int64_t> frames, std::uint32_t steps) {
  // Neighbouring frames together: a worker's next frame costs what changed since its last. A block is a few ms.
  constexpr std::size_t kBlock = 32;
  std::vector<std::optional<ir::Hash>> out(frames.size());
  std::atomic<std::size_t> next{0};
  const auto work = [&] {
    for (std::size_t at; (at = next.fetch_add(kBlock)) < frames.size();)
      for (std::size_t k = at; k < std::min(at + kBlock, frames.size()); ++k) try {
          ir::Diagnostics diagnostics;
          const auto description = describe(frames[k], steps, diagnostics);
          if (description && !diagnostics.has_errors()) out[k] = description->digest;
        } catch (const std::exception&) {  // the loop's own request for the frame reports it
        }
  };
  const std::size_t threads = std::min<std::size_t>(std::max(1u, std::thread::hardware_concurrency()),
                                                    (frames.size() + kBlock - 1) / kBlock);
  {
    std::vector<std::jthread> others;
    for (std::size_t t = 1; t < threads; ++t) others.emplace_back(work);
    work();
  }
  return out;
}

PackageSource::PackageSource(std::shared_ptr<SceneWorkers> workers, std::vector<std::int64_t> frames,
                             std::shared_ptr<const graph::RegistrySnapshot> registry,
                             std::shared_ptr<const graph::ResolvedPreset> preset,
                             std::shared_ptr<loop::ResidentStore> store, graph::TodayRoots roots, ViewBounds bounds,
                             Positions positions, std::span<const ir::Hash> keys)
    : workers_(std::move(workers)), registry_(std::move(registry)), preset_(std::move(preset)),
      store_(std::move(store)), roots_(std::move(roots)), bounds_(bounds) {
  if (!workers_ || !registry_ || !preset_ || !preset_->table.settings || !store_)
    throw std::invalid_argument("package source requires an opened scene, registry, preset settings and resident store");
  if (!keys.empty() && keys.size() != frames.size()) throw std::invalid_argument("package source: one key for each frame");
  if (positions == Positions::Runs)
    join(frames, keys);
  else
    for (const std::int64_t f : frames) runs_.push_back({f, 1});
}

void PackageSource::join(std::span<const std::int64_t> frames, std::span<const ir::Hash> keys) {
  // A frame before the scene or past its end is refused by name when it is described, so it joins no other.
  const auto follows = [&](std::int64_t a, std::int64_t b) { return a >= 0 && b < workers_->scene->duration() && b == a + 1; };
  const auto add = [&](const scene::OpenedScene::Run& run, bool equal) {
    if (equal)
      runs_.back().length += run.length;
    else
      runs_.push_back(run);
  };
  // Which entity a pixel shows is in no key: two like meshes may trade places. With ids, only what is proved joins.
  if (!keys.empty() && !roots_.ids) {
    for (std::size_t k = 0; k < frames.size(); ++k)
      add({frames[k], 1}, k && follows(frames[k - 1], frames[k]) && keys[k] == keys[k - 1]);
    return;
  }
  const auto steps = preset_->table.settings->shutter_steps;
  std::vector<scene::OpenedScene::Run> proved;
  for (std::size_t at = 0; at < frames.size();) {
    std::size_t end = at + 1;
    while (end < frames.size() && follows(frames[end - 1], frames[end])) ++end;
    const auto runs = workers_->scene->runs(frames[at], frames[end - 1] + 1, steps);
    proved.insert(proved.end(), runs.begin(), runs.end());
    at = end;
  }
  // Every frame of a proved run has its first frame's description, so comparing the first frames of two neighbouring
  // runs compares the two frames that meet.
  const auto meets = [&](std::size_t k) {
    return !roots_.ids && k && k < proved.size() && follows(proved[k - 1].first + proved[k - 1].length - 1, proved[k].first);
  };
  std::vector<std::int64_t> firsts;
  for (std::size_t k = 0; k < proved.size(); ++k)
    if (meets(k) || meets(k + 1)) firsts.push_back(proved[k].first);
  const auto digests = workers_->digests(firsts, steps);
  for (std::size_t k = 0, at = 0; k < proved.size(); ++k) {
    const bool described = meets(k) || meets(k + 1);
    add(proved[k], meets(k) && digests[at] && digests[at] == digests[at - 1]);
    at += described;
  }
}

std::uint32_t PackageSource::frames(std::uint32_t stream, std::uint32_t pos) const {
  return stream == 0 && pos < runs_.size() ? std::uint32_t(runs_[pos].length) : 1;
}

std::shared_ptr<const loop::Described> PackageSource::describe(std::uint32_t stream, std::uint32_t pos) {
  auto result = std::make_shared<loop::Described>();
  if (stream != 0 || pos >= runs_.size()) {
    result->refusal = "no package frame at stream " + std::to_string(stream) + ", position " + std::to_string(pos);
    return result;
  }
  const auto frame = runs_[pos].first;
  auto refuse = [&](const std::string& why) {
    result->refusal = "scene frame " + std::to_string(frame) + ": " + why;
    return result;
  };
  if (frame < 0 || frame >= workers_->scene->duration()) return refuse("outside package duration");

  const auto& settings = *preset_->table.settings;
  if (settings.output_transform != "sRGB")
    return refuse("FRAME_OUTPUT_TRANSFORM_UNAVAILABLE: output transform '" + settings.output_transform +
                  "'; the output kinds encode sRGB only");
  ir::Diagnostics diagnostics;
  auto description = workers_->describe(frame, settings.shutter_steps, diagnostics);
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

  regions::ResourceFn resources = [scene = workers_->scene](const ir::Hash& id) {
    return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{});
  };
  regions::Producers data;
  try {
    for (const auto& node : built.graph->nodes()) {
      // Empty until the node's own preparation: a section already published is never built.
      if (node.kind->id == "engine.overlay2d" && !data.overlay) data.overlay = overlay2d::FrameData::make(*description);
      if (node.kind->id == "engine.view3d" && !data.view)
        data.view = std::make_shared<const view3d::FrameData>(description, settings, resources, *store_);
    }
    // A held overlay folds with half the general fold's record per pixel. Without bounds a moving view folds whole.
    const auto bounds = data.view && bounds_ == ViewBounds::Swept ? view3d::footprint(data.view) : regions::Footprint{};
    result->context = std::make_shared<const regions::FrameContext>(description, settings, std::move(resources),
                                                                   std::move(data), bounds, true);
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
