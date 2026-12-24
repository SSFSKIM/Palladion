#include "palladion/render/source/package.h"

#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "palladion/eval/scene.h"
#include "palladion/graph/preset.h"
#include "palladion/ir/output_transform.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/overlay2d/frame_data.h"
#include "palladion/render/package/node.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/view.h"
#include "palladion/render/world2d/node.h"
#include "planned.h"

namespace palladion::render::source {

// Whether a frame shows light that a look takes to the screen.
static bool shows_light(const scene::FrameDescription& d) {
  return d.scene3 && (std::ranges::any_of(d.scene3->runs, [](const auto& placed) { return placed.run->lit; }) ||
                      std::ranges::any_of(d.scene3->cards, [](const scene::Card& c) {
                        return c.domain == schema::RadiometricDomain::SceneReferred;
                      }));
}

static regions::ResourceFn resources_of(std::shared_ptr<const scene::OpenedScene> scene) {
  return [scene = std::move(scene)](const ir::Hash& id) {
    return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{});
  };
}

Brought brought_by(const std::shared_ptr<const scene::OpenedScene>& scene) {
  if (!scene) throw std::invalid_argument("scene workers require an opened scene");
  std::vector<exprnodes::SurfaceKey> keys;
  for (auto& f : scene->formulas()) keys.push_back({f.kernel, std::move(f.outputs)});
  return {exprnodes::Package::open(resources_of(scene), std::move(keys)), package::Package::open(scene->container()), scene->has_world()};
}

Brought join(std::span<const Brought> all) {
  if (all.size() == 1) return all[0];
  std::vector<std::shared_ptr<const exprnodes::Package>> formulas;
  std::vector<std::shared_ptr<const package::Package>> shaders;
  bool world = false;
  for (const Brought& b : all) formulas.push_back(b.formulas), shaders.push_back(b.shaders), world = world || b.world;
  return {exprnodes::Package::join(formulas), package::Package::join(shaders), world};
}

SceneWorkers::SceneWorkers(std::shared_ptr<const scene::OpenedScene> opened, Brought made)
    : scene(std::move(opened)), brought(made.formulas ? std::move(made) : brought_by(scene)) {}

bool keeps_layers(const graph::ResolvedPreset& preset) {
  return preset.group("engine.overlay2d") == coverage2d::kGroup && preset.group(coverage2d::kLayerKind) == coverage2d::kGroup;
}

bool has_3d(const scene::FrameDescription& d) { return d.scene3 && (!d.scene3->runs.empty() || !d.scene3->cards.empty()); }

Describer::Describer(std::shared_ptr<const scene::OpenedScene> scene, const scene::WorkerOptions& options)
    : scene_(std::move(scene)), worker_(scene_, options) {}

namespace {
/// Whether the light of `d`, or of what a picture in it shows, is not 1. A tinted picture shows none of its content's.
bool has_light(const scene::Draw2& d) {
  if (d.brightness != 1) return true;
  if (!d.picture || !d.picture->soft || d.picture->tinted || !d.picture->soft->content) return false;
  const auto& below = d.picture->soft->content->draws;
  return std::any_of(below.begin(), below.end(), has_light);
}
}  // namespace

std::shared_ptr<const scene::FrameDescription> Describer::describe(std::int64_t frame, const Blur& blur, ir::Diagnostics& diagnostics) {
  auto out = under(frame, blur, diagnostics);
  if (!out) return out;
  // Until the paints have it. A layer's own, on its whole picture, they have (engine.world2d).
  bool light = false;
  if (scene_->has_brightness()) {
    const auto lit = [](const scene::Draw2* d) { return has_light(*d); };
    for (const auto& step : out->overlay)
      if (std::ranges::any_of(step->draws, lit)) light = true;
    for (const scene::SeenLayer& l : out->world)
      if (std::ranges::any_of(l.content->draws, lit)) light = true;
    if (out->scene3)
      for (const scene::Card& c : out->scene3->cards)
        if (c.content && std::ranges::any_of(c.content->draws, has_light)) light = true;
  }
  if (!light) return out;
  diagnostics.add(ir::code("LAYER_UNSUPPORTED"), "frame " + std::to_string(frame) + ": a drawing has a brightness of its own, which no pass draws yet");
  return nullptr;
}

std::shared_ptr<const scene::FrameDescription> Describer::under(std::int64_t frame, const Blur& blur, ir::Diagnostics& diagnostics) {
  const bool layers = blur.kept == Kept::All || (blur.kept == Kept::Worlds && scene_->has_world());
  if (!blur.only_3d || scene_->shows_world(frame)) return worker_.describe(frame, blur.shutter, diagnostics, layers);
  // What lies in the 3D pass is read at the frame's start under any shutter, so both descriptions answer alike.
  if (!scene_->draws_3d()) return worker_.describe(frame, {}, diagnostics, layers);
  if (!flat_) {
    ir::Diagnostics later;  // what is wrong at a later step than the first is nothing to a frame that has the first alone
    auto out = worker_.describe(frame, blur.shutter, later, layers);
    if (out && has_3d(*out)) {
      for (const ir::Diagnostic& i : later.items()) diagnostics.add(*i.code, i.message);
      return out;
    }
  }
  auto out = worker_.describe(frame, {}, diagnostics, layers);
  flat_ = out && !has_3d(*out);
  if (!out || flat_) return out;
  return worker_.describe(frame, blur.shutter, diagnostics, layers);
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

// The resident bytes that the pictures of a frame's overlay may take beside its 3D and its shaders' pictures: half of what that leaves, so that there is room
// for the staging of a copy, and beside one shot's for the next's. Without room they go with the frame.
static std::uint64_t room_beside(const loop::ResidentSet* first, std::uint64_t limit) {
  std::uint64_t taken = 0, largest = 0;
  for (std::uint32_t i = 0; first && i < first->size(); ++i) taken += first->layout(i).bytes, largest = std::max(largest, first->layout(i).bytes);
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
                             std::shared_ptr<const graph::ResolvedPreset> flat, Kept whose)
    : workers_(std::move(workers)),
      maker_(std::move(registry), std::move(preset), std::move(store), std::move(roots), bounds, std::move(kept),
             std::move(plans), std::move(flat), whose) {
  if (!workers_) throw std::invalid_argument("package source requires an opened scene");
  if (!keys.empty() && keys.size() != frames.size()) throw std::invalid_argument("package source: one key for each frame");
  const std::int64_t duration = workers_->scene->duration();
  if (positions == Positions::Runs && !keys.empty() && !maker_.roots().ids) {
    runs_ = runs_of(frames, keys, duration);
    return;
  }
  for (std::size_t at = 0; at < frames.size();) {
    std::size_t end = at + 1;
    if (positions == Positions::Frames) {
      runs_.push_back({frames[at], 1});
    } else {
      while (end < frames.size() && follows(frames[end - 1], frames[end], duration)) ++end;
      const auto runs = workers_->scene->runs(frames[at], frames[end - 1] + 1, eval::Shutter::of(maker_.settings()));
      runs_.insert(runs_.end(), runs.begin(), runs.end());
    }
    at = end;
  }
}

std::uint32_t PackageSource::frames(std::uint32_t stream, std::uint32_t pos) const {
  return stream == 0 && pos < runs_.size() ? std::uint32_t(runs_[pos].length) : 1;
}

std::shared_ptr<const loop::Described> PackageSource::describe(std::uint32_t stream, std::uint32_t pos) {
  auto refused = [](std::string why) {
    auto result = std::make_shared<loop::Described>();
    result->refusal = std::move(why);
    return result;
  };
  if (stream != 0 || pos >= runs_.size())
    return refused("no package frame at stream " + std::to_string(stream) + ", position " + std::to_string(pos));
  const auto frame = runs_[pos].first;
  const std::string name = "scene frame " + std::to_string(frame);
  if (frame < 0 || frame >= workers_->scene->duration()) {
    auto result = refused(name + ": outside package duration");
    result->name = name;
    return result;
  }
  return maker_.make(
      name,
      [&](ir::Diagnostics& diagnostics) {
        return workers_->describe(frame, maker_.blur(), diagnostics);
      },
      resources_of(workers_->scene), workers_->brought);
}

FrameMaker::FrameMaker(std::shared_ptr<const graph::RegistrySnapshot> registry,
                       std::shared_ptr<const graph::ResolvedPreset> preset, std::shared_ptr<loop::ResidentStore> store,
                       graph::TodayRoots roots, ViewBounds bounds, OverlayStores kept, std::shared_ptr<graph::PlanMemo> plans,
                       std::shared_ptr<const graph::ResolvedPreset> flat, Kept whose)
    : registry_(std::move(registry)), preset_(std::move(preset)), flat_(std::move(flat)), store_(std::move(store)),
      roots_(std::move(roots)), bounds_(bounds), whose_(whose), plans_(plans ? std::move(plans) : std::make_shared<graph::PlanMemo>()) {
  if (!registry_ || !preset_ || !preset_->table.settings || !store_)
    throw std::invalid_argument("a frame is made with a registry, preset settings and a resident store");
  if (preset_->group("engine.overlay2d") == coverage2d::kGroup) {
    outlines_ = kept.outlines ? std::move(kept.outlines) : std::make_shared<coverage2d::OutlineStore>();
    paths_ = kept.paths ? std::move(kept.paths) : std::make_shared<coverage2d::bin::PathStore>();
    soft_ = kept.soft ? std::move(kept.soft) : std::make_shared<coverage2d::SoftStore>();
    reuse_ = std::make_shared<coverage2d::CpuReuse>();
    if (whose != Kept::None && keeps_layers(*preset_) && !roots_.ids)  // a kept picture has the ids of nothing in it
      layers_ = kept.layers ? std::move(kept.layers) : std::make_shared<coverage2d::LayerStore>();
    pictures_ = std::make_shared<coverage2d::PictureHistory>();
  }
}

std::shared_ptr<loop::Described> FrameMaker::make(
    std::string name, const std::function<std::shared_ptr<const scene::FrameDescription>(ir::Diagnostics&)>& describe,
    regions::ResourceFn resources, const Brought& brought) const {
  // What this scene's frames read, by the decision that they are described by (Blur::kept).
  const std::shared_ptr<coverage2d::LayerStore> layers = whose_ == Kept::All || brought.world ? layers_ : nullptr;
  auto result = std::make_shared<loop::Described>();
  result->name = std::move(name);
  auto refuse = [&](const std::string& why) {
    result->refusal = result->name + ": " + why;
    return result;
  };
  const std::string& transform = preset_->table.settings->output_transform;
  const auto no_output = [&](const std::string& why) {
    return refuse("FRAME_OUTPUT_TRANSFORM_UNAVAILABLE: output transform '" + transform + "': " + why);
  };
  const auto output = ir::output_transform_of(transform);
  if (!output) return no_output("there are " + std::string(ir::kOutputTransformNames));
  if (*output != ir::OutputTransform::Srgb) {
    // Only engine.out.surface10 encodes them, by the group that loop::choose_output names. Another would draw sRGB.
    if (roots_.cache_write || roots_.outputs != std::set{graph::OutputKind::Surface10})
      return no_output("only a video of 10 bits a sample has it");
    if (const auto group = preset_->group(graph::output_kind_id(graph::OutputKind::Surface10));
        group != loop::kWideSurface10Implementation && group != loop::kWideLinearSurface10Implementation)
      return no_output("the preset names no output kind for it");
  }
  ir::Diagnostics diagnostics;
  auto description = describe(diagnostics);
  if (!description || diagnostics.has_errors()) {
    std::string why = "frame description failed";
    for (const auto& item : diagnostics.items()) why += "\n" + item.to_json();
    return refuse(why);
  }
  if (*output == ir::OutputTransform::Pq && shows_light(*description)) return no_output(std::string(ir::kNoPqSceneLight));
  if (flat_ && !has_3d(*description)) result->preset = flat_;
  const graph::ResolvedPreset& preset = result->preset ? *result->preset : *preset_;
  const auto& settings = *preset.table.settings;
  auto roots = roots_;
  roots.two_views = roots.two_views && !preset_->group(view3d::kShutter).empty() &&
                    view3d::shutter_draws(*description, settings.output_width, settings.output_height);
  coverage2d::FrameReads kept;  // null: no step reads any
  world2d::WorldReads world;
  std::optional<graph::WorldInputs> in_world;
  std::vector<graph::LayeredStep> read;
  if (!description->world.empty() && (!layers || preset.group(graph::kWorld2d).empty()))
    return refuse("LAYER_UNSUPPORTED: a layer stands in the world, which only the frame loop on Vulkan draws, with layers kept and without entity ids");
  try {
    if (!description->world.empty()) {
      world = world2d::read_world(*description, int(settings.output_width), int(settings.output_height), resources, layers, paths_, soft_);
      in_world = world2d::world_inputs(*world.world);
    }
    if (layers) kept = coverage2d::read_layers(*description, int(settings.output_width), int(settings.output_height), resources, layers, paths_, soft_);
    if (kept.layers) read = coverage2d::layered_steps(*kept.layers);
  } catch (const std::exception& e) {
    return refuse(std::string("frame preparation failed: ") + e.what());
  }
  std::shared_ptr<const view3d::CardPictures> pictures;
  std::vector<graph::Params> card_parts;
  std::optional<graph::Params> drawn;
  try {
    if (roots.cards && layers && !roots.lit && !roots.ids && !preset.group(coverage2d::kCardsKind).empty())
      pictures = view3d::card_pictures(*description, settings.output_width, settings.output_height, resources, layers->cells(), paths_, soft_);
    if (pictures) std::ranges::transform(pictures->layers.names, std::back_inserter(card_parts), coverage2d::layer_params);
    if (pictures && pictures->drawn) drawn = pictures->drawn->params();
  } catch (const std::exception& e) {
    return refuse(std::string("frame preparation failed: ") + e.what());
  }
  if (const std::string why = plan_into(*result, graph::build_today(*description, *registry_, roots, read, card_parts, drawn ? &*drawn : nullptr,
                                                                        in_world ? &*in_world : nullptr), *plans_,
                                        preset, *registry_);
      !why.empty())
    return refuse(why);

  regions::Producers data;
  const auto& nodes = result->graph->nodes();
  const bool in_3d = std::ranges::any_of(
      nodes, [](const auto& n) { return view3d::reads_view(n.kind->id); });
  const auto light = in_3d ? coverage2d::LightSteps::Cpu : coverage2d::LightSteps::Gpu;
  try {
    // Its shaders' pictures are asked for with its meshes.
    const auto& shaders = brought.shaders;
    std::vector<loop::ResidentRequest> also;
    if (!description->effects.empty() && shaders) also = package::pictures(*description, *shaders, resources);
    std::size_t asked = 0;
    for (const auto& r : also) asked += r.contents.size();
    // A frame's 3D and its shaders read one set, its overlay another, and the loop the two as one.
    std::shared_ptr<const loop::ResidentSet> first;
    if (in_3d) {
      data.view = std::make_shared<const view3d::FrameData>(description, settings, resources, *store_, also, pictures);
      first = data.view->residents();
    } else if (asked) {
      first = store_->request(also);
    }
    for (const auto& node : nodes) {
      // Empty until the node's own preparation: a section already published is never built
      // (N5's may still have the input of its front passes laid out, which says which member would draw it).
      if ((node.kind->id == "engine.overlay2d" || node.kind->id == coverage2d::kLayersKind) && !data.overlay && !data.coverage) {
        if (outlines_) {
          const coverage2d::KeepPictures keep{*store_, *pictures_, int(settings.output_width), int(settings.output_height), resources,
                                              room_beside(first.get(), store_->limit())};
          data.coverage = coverage2d::FrameData::make(description, outlines_, reuse_, paths_, light, soft_, &keep, kept.layers,
                                                       world.world ? world.world->drawn : nullptr);
        } else {
          data.overlay = overlay2d::FrameData::make(*description);
        }
      }
      if (node.kind->id == coverage2d::kLayerKind && !data.layers) {
        data.layers = kept.data;
        if (pictures || world.world) {
          auto all = pictures ? pictures->contents : world.world->contents;
          if (kept.layers) all.insert(all.end(), kept.layers->contents.begin(), kept.layers->contents.end());
          const std::shared_ptr<const coverage2d::LayerData> laid_out[] = {world.data, kept.data};
          data.layers = coverage2d::LayerData::make(std::move(all), layers, paths_, soft_, laid_out);
        }
      }
      if (node.kind->id == coverage2d::kCardsKind) data.drawn = pictures->drawn;
      if (node.kind->id == graph::kWorld2d) data.world = world.world;
      if (node.kind->id == graph::kExprSurface && !data.expressions)
        data.expressions = exprnodes::FrameData::make(*description, brought.formulas);
      if (node.kind->id == view3d::kShutter) data.shutter = std::make_shared<const view3d::ShutterData>(data.view);
    }
    if (!description->effects.empty())
      data.shaders = std::make_shared<const package::FrameData>(*description, shaders, first, data.view ? data.view->first_also() : 0, *store_);
    const std::array both{first, data.coverage ? data.coverage->residents() : nullptr};
    result->residents = store_->join(both);
    // A held overlay folds with half the general fold's record per pixel. Without bounds a moving view folds whole.
    const auto bounds = data.view && bounds_ == ViewBounds::Swept ? view3d::footprint(data.view) : regions::Footprint{};
    result->contexts = {std::make_shared<const regions::FrameContext>(description, settings, std::move(resources),
                                                                     std::move(data), bounds, true)};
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
  return result;
}

}  // namespace palladion::render::source
