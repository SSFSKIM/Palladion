#include "palladion/render/source/package.h"

#include <bit>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "palladion/eval/scene.h"
#include "palladion/graph/key.h"
#include "palladion/graph/preset.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/rows.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/overlay2d/frame_data.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::source {

static regions::ResourceFn resources_of(std::shared_ptr<const scene::OpenedScene> scene) {
  return [scene = std::move(scene)](const ir::Hash& id) {
    return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{});
  };
}

static std::shared_ptr<const exprnodes::Package> lower_formulas(const std::shared_ptr<const scene::OpenedScene>& scene) {
  if (!scene) throw std::invalid_argument("scene workers require an opened scene");
  std::vector<exprnodes::SurfaceKey> keys;
  for (auto& f : scene->formulas()) keys.push_back({f.kernel, std::move(f.outputs)});
  return exprnodes::Package::open(resources_of(scene), std::move(keys));
}

SceneWorkers::SceneWorkers(std::shared_ptr<const scene::OpenedScene> opened)
    : scene(std::move(opened)), formulas(lower_formulas(scene)) {}

std::shared_ptr<const scene::FrameDescription> SceneWorkers::describe(std::int64_t frame, const eval::Shutter& shutter,
                                                                     ir::Diagnostics& diagnostics) {
  std::optional<scene::Worker> worker;
  {
    std::lock_guard lock(mutex_);
    if (!idle_.empty()) {
      // At or below the frame by how far below; above it, after all of those, by how far above.
      const auto distance = [frame](std::int64_t last) {
        return last <= frame ? std::uint64_t(frame - last) : (std::uint64_t(1) << 63) + std::uint64_t(last - frame);
      };
      std::size_t pick = 0;
      for (std::size_t k = 1; k < idle_.size(); ++k)
        if (distance(idle_[k].last) < distance(idle_[pick].last)) pick = k;
      worker.emplace(std::move(idle_[pick].worker));
      if (pick + 1 != idle_.size()) idle_[pick] = std::move(idle_.back());
      idle_.pop_back();
    }
  }
  if (!worker) worker.emplace(scene);
  // Don't return a worker that threw partway through advancing the scene.
  auto description = worker->describe(frame, shutter, diagnostics);
  {
    std::lock_guard lock(mutex_);
    idle_.push_back({frame, std::move(*worker)});
  }
  return description;
}

OverlayStores OverlayStores::make() {
  return {std::make_shared<coverage2d::OutlineStore>(), std::make_shared<coverage2d::bin::PathStore>()};
}

PackageSource::PackageSource(std::shared_ptr<SceneWorkers> workers, std::vector<std::int64_t> frames,
                             std::shared_ptr<const graph::RegistrySnapshot> registry,
                             std::shared_ptr<const graph::ResolvedPreset> preset,
                             std::shared_ptr<loop::ResidentStore> store, graph::TodayRoots roots, ViewBounds bounds,
                             Positions positions, std::span<const ir::Hash> keys, Rows rows,
                             OverlayStores kept)
    : workers_(std::move(workers)), registry_(std::move(registry)), preset_(std::move(preset)),
      store_(std::move(store)), roots_(std::move(roots)), bounds_(bounds), rows_(rows) {
  if (!workers_ || !registry_ || !preset_ || !preset_->table.settings || !store_)
    throw std::invalid_argument("package source requires an opened scene, registry, preset settings and resident store");
  if (preset_->group("engine.overlay2d") == coverage2d::kGroup) {
    outlines_ = kept.outlines ? std::move(kept.outlines) : std::make_shared<coverage2d::OutlineStore>();
    paths_ = kept.paths ? std::move(kept.paths) : std::make_shared<coverage2d::bin::PathStore>();
    reuse_ = std::make_shared<coverage2d::CpuReuse>();
  }
  if (!keys.empty() && keys.size() != frames.size()) throw std::invalid_argument("package source: one key for each frame");
  // A frame before the scene or past its end is refused by name when it is described, so it joins no other.
  const auto follows = [&](std::int64_t a, std::int64_t b) { return a >= 0 && b == a + 1 && b < workers_->scene->duration(); };
  for (std::size_t at = 0; at < frames.size();) {
    std::size_t end = at + 1;
    if (positions == Positions::Frames) {
      runs_.push_back({frames[at], 1});
    } else if (!keys.empty() && !roots_.ids) {
      while (end < frames.size() && follows(frames[end - 1], frames[end]) && keys[end] == keys[at]) ++end;
      runs_.push_back({frames[at], std::int64_t(end - at)});
    } else {
      while (end < frames.size() && follows(frames[end - 1], frames[end])) ++end;
      const auto runs = workers_->scene->runs(frames[at], frames[end - 1] + 1, eval::Shutter::of(*preset_->table.settings));
      runs_.insert(runs_.end(), runs.begin(), runs.end());
    }
    at = end;
  }
}

std::uint32_t PackageSource::frames(std::uint32_t stream, std::uint32_t pos) const {
  return stream == 0 && pos < runs_.size() ? std::uint32_t(runs_[pos].length) : 1;
}

std::shared_ptr<const loop::RowHashes> PackageSource::rows_of(const graph::Graph& graph,
                                                              const regions::FrameContext& context) const {
  static_assert(loop::kRowBand == coverage2d::kTile);
  if (rows_ == Rows::None || !outlines_ || roots_.ids || context.description->overlay.size() > 1) return nullptr;
  // Everything between the overlay and the output is in these nodes' parameters. A node of any other kind: not known.
  std::vector<std::uint32_t> rest;
  bool overlay = false;  // one step has one such node at the most
  for (const auto& node : graph.nodes()) {
    if (node.kind->id == coverage2d::kKind) {
      overlay = true;
    } else if (node.kind->id == "engine.composite") {
      for (const auto& value : node.params) {
        if (value.type != graph::ParamType::F32) return nullptr;
        for (std::uint32_t k = 0; k < value.count; ++k) rest.push_back(std::bit_cast<std::uint32_t>(value.f[k]));
      }
    } else if (!node.kind->id.starts_with("engine.out.") || !node.params.empty()) {
      return nullptr;
    }
  }
  if (!overlay) {
    const auto rows = (context.settings.output_height + loop::kRowBand - 1) / loop::kRowBand;
    return std::make_shared<const loop::RowHashes>(coverage2d::row_hashes(rows, rest));
  }
  const auto& step = context.description->overlay.front()->hash;
  const auto& data = *context.producers.coverage;
  const auto& settings = context.settings;
  const auto cls = preset_->table.device_class;
  for (const auto& row : coverage2d::cost_rows())  // a step that its front passes draw has no coverage here
    if (graph::schema_class(row.device_class) == cls && row.front_from && data.points(step, context) >= row.front_from)
      return std::make_shared<const loop::RowHashes>(coverage2d::row_hashes(
          *context.description, 0, int(settings.output_width), int(settings.output_height), context.resources, rest));
  const auto* drawn = data.build(step, context);
  if (!drawn || !drawn->drawn) return nullptr;  // the node will say why
  return std::make_shared<const loop::RowHashes>(coverage2d::row_hashes(drawn->lists, *drawn->drawn, rest));
}

std::shared_ptr<const loop::Described> PackageSource::describe(std::uint32_t stream, std::uint32_t pos) {
  auto result = std::make_shared<loop::Described>();
  if (stream != 0 || pos >= runs_.size()) {
    result->refusal = "no package frame at stream " + std::to_string(stream) + ", position " + std::to_string(pos);
    return result;
  }
  const auto frame = runs_[pos].first;
  result->name = "scene frame " + std::to_string(frame);
  auto refuse = [&](const std::string& why) {
    result->refusal = result->name + ": " + why;
    return result;
  };
  if (frame < 0 || frame >= workers_->scene->duration()) return refuse("outside package duration");

  const auto& settings = *preset_->table.settings;
  if (settings.output_transform != "sRGB")
    return refuse("FRAME_OUTPUT_TRANSFORM_UNAVAILABLE: output transform '" + settings.output_transform +
                  "'; the output kinds encode sRGB only");
  ir::Diagnostics diagnostics;
  auto description = workers_->describe(frame, eval::Shutter::of(settings), diagnostics);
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
  result->fault = !shaped.plan;  // every refusal of the lowering is a defect (graph/plan.h, Lowered)
  if (!shaped.plan) return refuse("graph lowering failed: " + shaped.error);

  regions::ResourceFn resources = resources_of(workers_->scene);
  regions::Producers data;
  try {
    for (const auto& node : built.graph->nodes()) {
      // Empty until the node's own preparation: a section already published is never built
      // (N5's may still have the input of its front passes laid out, which says which member would draw it).
      if (node.kind->id == "engine.overlay2d" && !data.overlay && !data.coverage) {
        if (outlines_)
          data.coverage = coverage2d::FrameData::make(description, outlines_, reuse_, paths_);
        else
          data.overlay = overlay2d::FrameData::make(*description);
      }
      if (node.kind->id == graph::kExprSurface && !data.expressions)
        data.expressions = exprnodes::FrameData::make(*description, workers_->formulas);
      if (node.kind->id == "engine.view3d" && !data.view)
        data.view = std::make_shared<const view3d::FrameData>(description, settings, resources, *store_);
    }
    if (data.view) result->residents = data.view->residents();
    // A held overlay folds with half the general fold's record per pixel. Without bounds a moving view folds whole.
    const auto bounds = data.view && bounds_ == ViewBounds::Swept ? view3d::footprint(data.view) : regions::Footprint{};
    result->context = std::make_shared<const regions::FrameContext>(description, settings, std::move(resources),
                                                                   std::move(data), bounds, true);
  } catch (const std::exception& e) {
    // The mesh's loader names the content. Add its package draw(s) to the
    // diagnostic only; never use diagnostic text to decide what to run.
    std::string why = e.what();
    const auto& draws = description->scene3->draws;
    for (std::size_t i = 0; i < draws.size(); ++i)
      if (draws[i].kind == scene::Draw3::Kind::Mesh && why.contains(draws[i].mesh.hex()))
        why += " (draw " + std::to_string(i) + ", entity " + std::to_string(draws[i].entity) + ")";
    // What the frame holds is refused by the first two and by std::runtime_error.
    result->fault = !dynamic_cast<const std::invalid_argument*>(&e) && !dynamic_cast<const std::length_error*>(&e) &&
                    !dynamic_cast<const std::runtime_error*>(&e);
    return refuse("frame preparation failed: " + why);
  }
  try {
    result->rows = rows_of(*built.graph, *result->context);
  } catch (const std::exception&) {  // the node meets the same, and names it
    result->rows = nullptr;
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
