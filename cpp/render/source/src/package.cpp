#include "palladion/render/source/package.h"

#include <algorithm>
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
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::source {

static regions::ResourceFn resources_of(std::shared_ptr<const scene::OpenedScene> scene) {
  return [scene = std::move(scene)](const ir::Hash& id) {
    return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{});
  };
}

std::shared_ptr<const exprnodes::Package> formulas_of(const std::shared_ptr<const scene::OpenedScene>& scene) {
  if (!scene) throw std::invalid_argument("scene workers require an opened scene");
  std::vector<exprnodes::SurfaceKey> keys;
  for (auto& f : scene->formulas()) keys.push_back({f.kernel, std::move(f.outputs)});
  return exprnodes::Package::open(resources_of(scene), std::move(keys));
}

SceneWorkers::SceneWorkers(std::shared_ptr<const scene::OpenedScene> opened,
                           std::shared_ptr<const exprnodes::Package> lowered)
    : scene(std::move(opened)), formulas(lowered ? std::move(lowered) : formulas_of(scene)) {}

bool has_3d(const scene::FrameDescription& d) { return d.scene3 && (!d.scene3->draws.empty() || !d.scene3->cards.empty()); }

Describer::Describer(std::shared_ptr<const scene::OpenedScene> scene, const scene::WorkerOptions& options)
    : scene_(std::move(scene)), worker_(scene_, options) {}

std::shared_ptr<const scene::FrameDescription> Describer::describe(std::int64_t frame, const Blur& blur, ir::Diagnostics& diagnostics) {
  if (!blur.only_3d) return worker_.describe(frame, blur.shutter, diagnostics);
  // What lies in the 3D pass is read at the frame's start under any shutter, so both descriptions answer alike.
  if (!scene_->draws_3d()) return worker_.describe(frame, {}, diagnostics);
  auto out = worker_.describe(frame, flat_ ? eval::Shutter{} : blur.shutter, diagnostics);
  if (!out || has_3d(*out) != flat_) return out;
  flat_ = !flat_;
  return worker_.describe(frame, flat_ ? eval::Shutter{} : blur.shutter, diagnostics);
}

std::shared_ptr<const scene::FrameDescription> SceneWorkers::describe(std::int64_t frame, const Blur& blur,
                                                                     ir::Diagnostics& diagnostics) {
  std::optional<Describer> worker;
  {
    std::lock_guard lock(mutex_);
    if (!idle_.empty()) {
      worker.emplace(std::move(idle_.back()));
      idle_.pop_back();
    }
  }
  if (!worker) worker.emplace(scene);
  // Don't return a worker that threw partway through advancing the scene.
  auto description = worker->describe(frame, blur, diagnostics);
  {
    std::lock_guard lock(mutex_);
    idle_.push_back(std::move(*worker));
  }
  return description;
}

OverlayStores OverlayStores::make() {
  return {std::make_shared<coverage2d::OutlineStore>(), std::make_shared<coverage2d::bin::PathStore>()};
}

// A frame before the scene or past its end is refused by name when it is described, so it joins no other.
static bool follows(std::int64_t a, std::int64_t b, std::int64_t duration) { return a >= 0 && b == a + 1 && b < duration; }

std::vector<scene::OpenedScene::Run> PackageSource::runs_of(std::span<const std::int64_t> frames, std::span<const ir::Hash> keys,
                                                            std::int64_t duration) {
  if (keys.size() != frames.size()) throw std::invalid_argument("package source: one key for each frame");
  std::vector<scene::OpenedScene::Run> out;
  for (std::size_t at = 0, end; at < frames.size(); at = end) {
    for (end = at + 1; end < frames.size() && follows(frames[end - 1], frames[end], duration) && keys[end] == keys[at];) ++end;
    out.push_back({frames[at], std::int64_t(end - at)});
  }
  return out;
}

PackageSource::PackageSource(std::shared_ptr<SceneWorkers> workers, std::vector<std::int64_t> frames,
                             std::shared_ptr<const graph::RegistrySnapshot> registry,
                             std::shared_ptr<const graph::ResolvedPreset> preset,
                             std::shared_ptr<loop::ResidentStore> store, graph::TodayRoots roots, ViewBounds bounds,
                             Positions positions, std::span<const ir::Hash> keys, Rows rows,
                             OverlayStores kept, std::shared_ptr<graph::PlanMemo> plans,
                             std::shared_ptr<const graph::ResolvedPreset> flat)
    : workers_(std::move(workers)), registry_(std::move(registry)), preset_(std::move(preset)), flat_(std::move(flat)),
      store_(std::move(store)), roots_(std::move(roots)), bounds_(bounds), rows_(rows),
      plans_(plans ? std::move(plans) : std::make_shared<graph::PlanMemo>()) {
  if (!workers_ || !registry_ || !preset_ || !preset_->table.settings || !store_)
    throw std::invalid_argument("package source requires an opened scene, registry, preset settings and resident store");
  if (preset_->group("engine.overlay2d") == coverage2d::kGroup) {
    outlines_ = kept.outlines ? std::move(kept.outlines) : std::make_shared<coverage2d::OutlineStore>();
    paths_ = kept.paths ? std::move(kept.paths) : std::make_shared<coverage2d::bin::PathStore>();
    reuse_ = std::make_shared<coverage2d::CpuReuse>();
  }
  if (!keys.empty() && keys.size() != frames.size()) throw std::invalid_argument("package source: one key for each frame");
  const std::int64_t duration = workers_->scene->duration();
  if (positions == Positions::Runs && !keys.empty() && !roots_.ids) {
    runs_ = runs_of(frames, keys, duration);
    return;
  }
  for (std::size_t at = 0; at < frames.size();) {
    std::size_t end = at + 1;
    if (positions == Positions::Frames) {
      runs_.push_back({frames[at], 1});
    } else {
      while (end < frames.size() && follows(frames[end - 1], frames[end], duration)) ++end;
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

  if (const std::string& transform = preset_->table.settings->output_transform; transform != "sRGB")
    return refuse("FRAME_OUTPUT_TRANSFORM_UNAVAILABLE: output transform '" + transform +
                  "'; the output kinds encode sRGB only");
  ir::Diagnostics diagnostics;
  auto description = workers_->describe(frame, {eval::Shutter::of(*preset_->table.settings), flat_ != nullptr}, diagnostics);
  if (!description || diagnostics.has_errors()) {
    std::string why = "frame description failed";
    for (const auto& item : diagnostics.items()) why += "\n" + item.to_json();
    return refuse(why);
  }
  if (flat_ && !has_3d(*description)) result->preset = flat_;
  const graph::ResolvedPreset& preset = result->preset ? *result->preset : *preset_;
  const auto& settings = *preset.table.settings;
  auto roots = roots_;
  roots.two_views = roots.two_views && !preset_->group(view3d::kShutter).empty() &&
                    view3d::shutter_draws(*description, settings.output_width, settings.output_height);
  auto built = graph::build_today(*description, *registry_, roots);
  if (!built.graph) {
    std::string why = "graph construction failed";
    for (const auto& error : built.errors) why += "\n" + error.to_string();
    return refuse(why);
  }
  auto shaped = plans_->get(*built.graph, preset, *registry_);
  result->fault = !shaped.plan;  // every refusal of the lowering is a defect (graph/plan.h, Lowered)
  if (!shaped.plan) return refuse("graph lowering failed: " + shaped.error);

  regions::ResourceFn resources = resources_of(workers_->scene);
  regions::Producers data;
  const auto& nodes = built.graph->nodes();
  const bool in_3d = std::ranges::any_of(
      nodes, [](const auto& n) { return n.kind->id == "engine.view3d" || n.kind->id == view3d::kShutter; });
  const auto light = in_3d || rows_ != Rows::None ? coverage2d::LightSteps::Cpu : coverage2d::LightSteps::Gpu;
  try {
    for (const auto& node : nodes) {
      // Empty until the node's own preparation: a section already published is never built
      // (N5's may still have the input of its front passes laid out, which says which member would draw it).
      if (node.kind->id == "engine.overlay2d" && !data.overlay && !data.coverage) {
        if (outlines_)
          data.coverage = coverage2d::FrameData::make(description, outlines_, reuse_, paths_, light);
        else
          data.overlay = overlay2d::FrameData::make(*description);
      }
      if (node.kind->id == graph::kExprSurface && !data.expressions)
        data.expressions = exprnodes::FrameData::make(*description, workers_->formulas);
      if ((node.kind->id == "engine.view3d" || node.kind->id == view3d::kShutter) && !data.view)
        data.view = std::make_shared<const view3d::FrameData>(description, settings, resources, *store_);
      if (node.kind->id == view3d::kShutter) data.shutter = std::make_shared<const view3d::ShutterData>(data.view);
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
