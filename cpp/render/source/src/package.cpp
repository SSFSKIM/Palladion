#include "palladion/render/source/package.h"

#include <algorithm>
#include <array>
#include <bit>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "palladion/eval/scene.h"
#include "palladion/graph/key.h"
#include "palladion/graph/preset.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/soft.h"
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

bool keeps_layers(const graph::ResolvedPreset& preset) {
  return preset.group("engine.overlay2d") == coverage2d::kGroup && preset.group(coverage2d::kLayerKind) == coverage2d::kGroup;
}

bool has_3d(const scene::FrameDescription& d) { return d.scene3 && (!d.scene3->runs.empty() || !d.scene3->cards.empty()); }

Describer::Describer(std::shared_ptr<const scene::OpenedScene> scene, const scene::WorkerOptions& options)
    : scene_(std::move(scene)), worker_(scene_, options) {}

std::shared_ptr<const scene::FrameDescription> Describer::describe(std::int64_t frame, const Blur& blur, ir::Diagnostics& diagnostics) {
  if (!blur.only_3d) return worker_.describe(frame, blur.shutter, diagnostics, blur.layers);
  // What lies in the 3D pass is read at the frame's start under any shutter, so both descriptions answer alike.
  if (!scene_->draws_3d()) return worker_.describe(frame, {}, diagnostics, blur.layers);
  if (!flat_) {
    ir::Diagnostics later;  // what is wrong at a later step than the first is nothing to a frame that has the first alone
    auto out = worker_.describe(frame, blur.shutter, later, blur.layers);
    if (out && has_3d(*out)) {
      for (const ir::Diagnostic& i : later.items()) diagnostics.add(*i.code, i.message);
      return out;
    }
  }
  auto out = worker_.describe(frame, {}, diagnostics, blur.layers);
  flat_ = out && !has_3d(*out);
  if (!out || flat_) return out;
  return worker_.describe(frame, blur.shutter, diagnostics, blur.layers);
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
  return {std::make_shared<coverage2d::OutlineStore>(), std::make_shared<coverage2d::bin::PathStore>(),
          std::make_shared<coverage2d::SoftStore>(), std::make_shared<coverage2d::LayerStore>()};
}

std::size_t OverlayStores::bytes() const { return outlines->bytes() + paths->bytes() + soft->bytes() + soft->images().bytes(); }

// The resident bytes that the pictures of a frame may take beside its 3D: half of what that leaves, so that there is room
// for the staging of a copy, and beside one shot's for the next's. Without room they go with the frame.
static std::uint64_t room_beside(const loop::ResidentSet* view, std::uint64_t limit) {
  std::uint64_t taken = 0, largest = 0;
  for (std::uint32_t i = 0; view && i < view->size(); ++i) taken += view->layout(i).bytes, largest = std::max(largest, view->layout(i).bytes);
  const std::uint64_t left = limit > taken ? limit - taken : 0;
  return std::min({left / 2, left > largest ? left - largest : 0, std::uint64_t{1} << 30});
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
                             Positions positions, std::span<const ir::Hash> keys,
                             OverlayStores kept, std::shared_ptr<graph::PlanMemo> plans,
                             std::shared_ptr<const graph::ResolvedPreset> flat)
    : workers_(std::move(workers)), registry_(std::move(registry)), preset_(std::move(preset)), flat_(std::move(flat)),
      store_(std::move(store)), roots_(std::move(roots)), bounds_(bounds),
      plans_(plans ? std::move(plans) : std::make_shared<graph::PlanMemo>()) {
  if (!workers_ || !registry_ || !preset_ || !preset_->table.settings || !store_)
    throw std::invalid_argument("package source requires an opened scene, registry, preset settings and resident store");
  if (preset_->group("engine.overlay2d") == coverage2d::kGroup) {
    outlines_ = kept.outlines ? std::move(kept.outlines) : std::make_shared<coverage2d::OutlineStore>();
    paths_ = kept.paths ? std::move(kept.paths) : std::make_shared<coverage2d::bin::PathStore>();
    soft_ = kept.soft ? std::move(kept.soft) : std::make_shared<coverage2d::SoftStore>();
    reuse_ = std::make_shared<coverage2d::CpuReuse>();
    if (keeps_layers(*preset_) && !roots_.ids)  // a kept picture has the ids of nothing in it
      layers_ = kept.layers ? std::move(kept.layers) : std::make_shared<coverage2d::LayerStore>();
    pictures_ = std::make_shared<coverage2d::PictureHistory>();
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
  auto description = workers_->describe(frame, {eval::Shutter::of(*preset_->table.settings), flat_ != nullptr, layers_ != nullptr}, diagnostics);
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
  regions::ResourceFn resources = resources_of(workers_->scene);
  std::shared_ptr<const std::vector<coverage2d::StepLayers>> layers;  // null: no step reads any
  std::vector<std::vector<graph::Params>> read;
  try {
    if (layers_) layers = coverage2d::frame_layers(*description, int(settings.output_width), int(settings.output_height), resources, layers_->cells());
    if (layers)
      for (const auto& step : *layers) std::ranges::transform(step.names, std::back_inserter(read.emplace_back()), coverage2d::layer_params);
  } catch (const std::exception& e) {
    return refuse(std::string("frame preparation failed: ") + e.what());
  }
  auto built = graph::build_today(*description, *registry_, roots, read);
  if (!built.graph) {
    std::string why = "graph construction failed";
    for (const auto& error : built.errors) why += "\n" + error.to_string();
    return refuse(why);
  }
  auto shaped = plans_->get(*built.graph, preset, *registry_);
  result->fault = !shaped.plan;  // every refusal of the lowering is a defect (graph/plan.h, Lowered)
  if (!shaped.plan) return refuse("graph lowering failed: " + shaped.error);

  regions::Producers data;
  const auto& nodes = built.graph->nodes();
  const bool in_3d = std::ranges::any_of(
      nodes, [](const auto& n) { return view3d::reads_view(n.kind->id); });
  const auto light = in_3d ? coverage2d::LightSteps::Cpu : coverage2d::LightSteps::Gpu;
  try {
    if (in_3d) data.view = std::make_shared<const view3d::FrameData>(description, settings, resources, *store_);
    for (const auto& node : nodes) {
      // Empty until the node's own preparation: a section already published is never built
      // (N5's may still have the input of its front passes laid out, which says which member would draw it).
      if (node.kind->id == "engine.overlay2d" && !data.overlay && !data.coverage) {
        if (outlines_) {
          const coverage2d::KeepPictures keep{*store_, *pictures_, int(settings.output_width), int(settings.output_height), resources,
                                             room_beside(data.view ? data.view->residents().get() : nullptr, store_->limit())};
          data.coverage = coverage2d::FrameData::make(description, outlines_, reuse_, paths_, light, soft_, &keep, layers);
        } else {
          data.overlay = overlay2d::FrameData::make(*description);
        }
      }
      if (node.kind->id == coverage2d::kLayerKind && !data.layers) data.layers = coverage2d::LayerData::make(coverage2d::contents_of(*layers), layers_, paths_, soft_);
      if (node.kind->id == graph::kExprSurface && !data.expressions)
        data.expressions = exprnodes::FrameData::make(*description, workers_->formulas);
      if (node.kind->id == view3d::kShutter) data.shutter = std::make_shared<const view3d::ShutterData>(data.view);
    }
    // Each reads its own set, and the loop the two as one.
    const std::array both{data.view ? data.view->residents() : nullptr, data.coverage ? data.coverage->residents() : nullptr};
    result->residents = store_->join(both);
    // A held overlay folds with half the general fold's record per pixel. Without bounds a moving view folds whole.
    const auto bounds = data.view && bounds_ == ViewBounds::Swept ? view3d::footprint(data.view) : regions::Footprint{};
    result->context = std::make_shared<const regions::FrameContext>(description, settings, std::move(resources),
                                                                   std::move(data), bounds, true);
  } catch (const std::exception& e) {
    // The mesh's loader names the content. Add its package draw(s) to the
    // diagnostic only; never use diagnostic text to decide what to run.
    std::string why = e.what();
    description->scene3->each_draw([&](std::uint32_t i, const scene::Draw3& draw) {
      if (draw.kind == scene::Draw3::Kind::Mesh && why.contains(draw.mesh.hex()))
        why += " (draw " + std::to_string(i) + ", entity " + std::to_string(draw.entity) + ")";
    });
    // What the frame holds is refused by the first two and by std::runtime_error.
    result->fault = !dynamic_cast<const std::invalid_argument*>(&e) && !dynamic_cast<const std::length_error*>(&e) &&
                    !dynamic_cast<const std::runtime_error*>(&e);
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
