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
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/overlay2d/frame_data.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/lit.h"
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
  if (!flat_) {
    ir::Diagnostics later;  // what is wrong at a later step than the first is nothing to a frame that has the first alone
    auto out = worker_.describe(frame, blur.shutter, later);
    if (out && has_3d(*out)) {
      for (const ir::Diagnostic& i : later.items()) diagnostics.add(*i.code, i.message);
      return out;
    }
  }
  auto out = worker_.describe(frame, {}, diagnostics);
  flat_ = out && !has_3d(*out);
  if (!out || flat_) return out;
  return worker_.describe(frame, blur.shutter, diagnostics);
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
                             Positions positions, std::span<const ir::Hash> keys,
                             OverlayStores kept, std::shared_ptr<graph::PlanMemo> plans,
                             std::shared_ptr<const graph::ResolvedPreset> flat)
    : workers_(std::move(workers)), registry_(std::move(registry)), preset_(std::move(preset)), flat_(std::move(flat)),
      store_(std::move(store)), roots_(std::move(roots)), bounds_(bounds),
      plans_(plans ? std::move(plans) : std::make_shared<graph::PlanMemo>()), key_views_(std::make_shared<sky::KeptViews>()) {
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
  std::vector<std::shared_ptr<const rays::Casters>> casters;
  std::vector<graph::NodeRef> scenes;
  // A registry without a kind draws the lamps without their shadows and the light from all round with nothing in its way,
  // and the job says so (the daemon's tell_shadows).
  std::optional<sky::Lit> lit;
  if (description->around && registry_->kind(sky::kSkyLight)) {
    roots.lit = true;
    try {
      lit = sky::Lit::of(description, preset);
    } catch (const std::invalid_argument& e) {
      return refuse(e.what());
    }
    roots.around = [&](graph::GraphBuilder& b, graph::NodeRef surfaces, std::uint32_t step, bool whole) { return lit->add(b, surfaces, step, whole); };
  }
  if (registry_->kind(view3d::kLit) && description->scene3 && (shadows::shadowed(*description) || view3d::needs_lit(*description->scene3))) {
    roots.lit = true;
    if (shadows::casts(*description)) {
      if (!registry_->kind(shadows::kLampSharesKind))
        return refuse(std::string(kNoShadows) + ": a lamp casts shadows, which this device does not draw yet; "
                      "the lamp's casts_shadows=False leaves them out");
      rays::Casters::Choice choice;
      choice.bytes = [resources = resources_of(workers_->scene)](const ir::Hash& mesh) { return resources(mesh).size(); };
      casters = rays::Scenes::of(description, settings.shutter_steps, choice).all();
    }
    if (!casters.empty())
      roots.shares = [&](graph::GraphBuilder& b, graph::NodeRef surfaces, std::uint32_t step, bool whole, const graph::TodayRoots::FirstView* first) {
        if (scenes.empty())
          for (const auto& c : casters) scenes.push_back(rays::add_scene(b, *c));
        if (first) return shadows::add_shares_from_first(b, *description, surfaces, step, first->surfaces, first->shares, first->step, scenes);
        return shadows::add_shares(b, *description, surfaces, scenes, step, whole);
      };
  }
  regions::ResourceFn resources = resources_of(workers_->scene);
  regions::Producers data;
  const auto failed = [&](const std::exception& e) {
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
  };
  const auto view_of = [&] {
    if (!data.view) data.view = std::make_shared<const view3d::FrameData>(description, settings, resources, *store_);
    return data.view;
  };
  // How far a moving frame's two views reach past it is known before they are nodes.
  if (looked_up(*description, roots) && (roots.lit || roots.wide[0]) && registry_->kind(view3d::kShutterLookup) &&
      view3d::shutter_draws(*description, settings.output_width, settings.output_height)) {
    try {
      data.shutter = std::make_shared<const view3d::ShutterData>(view_of(), true);
      roots.wide = {settings.output_width + 2 * data.shutter->margin, settings.output_height + 2 * data.shutter->margin};
    } catch (const std::exception& e) {
      return failed(e);
    }
  } else {
    roots.wide = {};
  }
  graph::BuildResult built;
  try {
    built = graph::build_today(*description, *registry_, roots);
  } catch (const std::invalid_argument& e) {
    return refuse(e.what());
  }
  if (!built.graph) {
    std::string why = "graph construction failed";
    for (const auto& error : built.errors) why += "\n" + error.to_string();
    return refuse(why);
  }
  auto shaped = plans_->get(*built.graph, preset, *registry_);
  result->fault = !shaped.plan;  // every refusal of the lowering is a defect (graph/plan.h, Lowered)
  if (!shaped.plan) return refuse("graph lowering failed: " + shaped.error);

  const auto& nodes = built.graph->nodes();
  const bool in_3d = std::ranges::any_of(
      nodes, [](const auto& n) { return view3d::reads_view(n.kind->id); });
  const auto light = in_3d ? coverage2d::LightSteps::Cpu : coverage2d::LightSteps::Gpu;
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
      if (view3d::reads_view(node.kind->id)) view_of();
      if (node.kind->id == view3d::kShutter) data.shutter = std::make_shared<const view3d::ShutterData>(data.view);
    }
    if (!casters.empty())
      data.rays = std::make_shared<const rays::FrameData>(casters, data.view->residents(), [&](std::uint32_t draw) {
        const auto& m = data.view->mesh(draw);
        return rays::FrameData::Mesh{m, m.place};
      });
    if (data.view) result->residents = data.view->residents();
    if (lit) result->others = lit->contexts(*built.graph, data.view, resources, *key_views_);
    // A held overlay folds with half the general fold's record per pixel. Without bounds a moving view folds whole.
    const auto bounds = data.view && bounds_ == ViewBounds::Swept ? view3d::footprint(data.view) : regions::Footprint{};
    result->context = std::make_shared<const regions::FrameContext>(description, settings, std::move(resources),
                                                                   std::move(data), bounds, true);
  } catch (const std::exception& e) {
    return failed(e);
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
