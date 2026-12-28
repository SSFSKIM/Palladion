#include "palladion/render/source/package.h"
#include "palladion/render/view3d/sent_grid.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <deque>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "palladion/eval/watch.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/timing.h"
#include "palladion/eval/view_scene.h"
#include "palladion/graph/preset.h"
#include "palladion/ir/look.h"
#include "palladion/ir/output_transform.h"
#include "palladion/media/pictures.h"
#include "palladion/render/clear/clear.h"
#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/frame_parts.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/on_processor.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/cuts/in_frame.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/expr/columns.h"
#include "palladion/render/expr/tape.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/overlay2d/frame_data.h"
#include "palladion/render/materials/materials.h"
#include "palladion/render/package/node.h"
#include "palladion/render/pictures/map.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shadows/placed.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/shapes/shapes.h"
#include "palladion/render/sky/mirror.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/traced/traced.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/bodies.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lines.h"
#include "palladion/render/view3d/crowd.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/mesh.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/glow.h"
#include "palladion/render/view3d/meter.h"
#include "palladion/render/view3d/view.h"
#include "palladion/render/world2d/node.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/cutting.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/moments.h"
#include "planned.h"
#include "views.h"

namespace palladion::render::source {

// Whether a frame shows light that a look takes to the screen.
static bool shows_light(const scene::FrameDescription& d) {
  return d.scene3 && (d.scene3->lights_air() || std::ranges::any_of(d.scene3->runs, [](const auto& placed) { return placed.run->lit; }) ||
                      std::ranges::any_of(d.scene3->cards, [](const scene::Card& c) {
                        return c.domain == schema::RadiometricDomain::SceneReferred;
                      }) || d.scene3->lights_air());
}

struct FrameMaker::Sizes {
  std::mutex mutex;
  std::deque<std::pair<std::size_t, std::shared_ptr<const FrameMaker>>> all;  // the latest last
};

// By name, of the scene or of a view that it shows.
static std::span<const std::uint8_t> resource_of(const scene::OpenedScene& scene, const ir::Hash& id) {
  if (const auto own = scene.evaluator().resource(id)) return *own;
  for (const auto& v : scene.views())
    if (const auto theirs = resource_of(*v.scene, id); !theirs.empty()) return theirs;
  return {};
}
static regions::ResourceFn resources_of(std::shared_ptr<const scene::OpenedScene> scene, std::shared_ptr<const ir::PictureSource> footage = nullptr) {
  return {[scene = std::move(scene)](const ir::Hash& id) { return resource_of(*scene, id); }, std::move(footage)};
}

// The finish of a described frame, in its graph: `bits` of a sample of the outputs. `past`: whether the picture may hold light above
// white, in any frame of the scene.
static graph::NodeRef finished(graph::GraphBuilder& b, const scene::FrameDescription& d, ir::OutputTransform output, std::uint32_t bits,
                               graph::NodeRef light, const std::function<graph::NodeRef(graph::NodeRef)>& effects,
                               const std::optional<graph::Seen>& seen, bool past, std::span<const graph::NodeRef> pictures, std::span<const graph::BlurredNode> soft) {
  loop::Finish f;
  std::optional<graph::NodeRef> fixed, source;
  const bool solid = has_3d(d) && !world2d::world_alone(d);  // not layers in the world alone, which are pictures
  if (d.finish) {
    const scene::Finish& s = *d.finish;
    f.exposure = s.exposure, f.bloom = s.bloom, f.bloom_from = s.bloom_from, f.halation = s.halation, f.glare = s.glare, f.vignette = s.vignette;
    f.contrast = s.contrast, f.pivot = s.contrast_around, f.saturation = s.saturation;
    f.shadows = s.tint_darks, f.lights = s.tint_lights, f.grain = s.grain;
    if (s.fixed && !s.fixed->draws.empty()) {
      std::vector<graph::Input> views;
      if (graph::shows_views(*s.fixed)) std::ranges::transform(pictures, std::back_inserter(views), graph::Input::of);
      fixed = b.add("engine.overlay2d", {graph::Value::of(s.fixed->hash), graph::Value::f32s(d.view->frame_size), graph::Value::f32s(d.view->middle)},
                    {{}, {}, {}, std::move(views), graph::blurred_nodes(b, soft)});
    }
    if (f.spreads() || f.veils()) {
      if (solid && !seen) throw std::invalid_argument("FINISH_UNSUPPORTED: the glow of 3D that moves is drawn where engine.shutter.lookup is");
      source = solid ? view3d::add_glow_light(b, *seen, f, d.view->look)
                         : loop::add_finish_source(b, light, f, seen && d.overlay_above ? seen->overlay : graph::Input::absent());
    }
  }
  loop::FinishFrame frame{loop::finish_seed(d.finish ? d.finish->time : 0), output, past, bits};
  if ((f.veils() || f.spreads()) && solid) frame.look = 1 + std::uint32_t(d.view->look);
  if (f.veils() && (has_3d(d) || !d.world.empty())) {
    const scene::CameraStep& eye = d.view->steps[d.view->steps.size() / 2];
    if (eye.projection == schema::Projection::Perspective) frame.half_height = std::tan(0.5f * eye.vertical_fov);
  }
  return loop::add_finish(b, light, source, fixed, f, frame,
                          d.effects.empty() ? nullptr : effects);
}

Brought brought_by(const std::shared_ptr<const scene::OpenedScene>& scene) {
  if (!scene) throw std::invalid_argument("scene workers require an opened scene");
  std::vector<exprnodes::SurfaceKey> keys;
  for (auto& f : scene->formulas()) keys.push_back({f.kernel, std::move(f.outputs)});
  const auto asks = scene->row_asks();
  std::vector<Brought> all{{exprnodes::Package::open(resources_of(scene), std::move(keys)), package::Package::open(scene->container()),
                            asks.empty() ? nullptr : rows::Package::open(asks), scene->has_world(), scene->may_finish(), scene->has_finish(), scene->may_layer(), false, {}, scene->has_planes()}};
  std::vector<const scene::OpenedScene*> seen;
  const auto views = [&](const auto& self, const scene::OpenedScene& of, std::shared_ptr<const package::Package> shaders) -> void {
    for (const auto& v : of.views())
      if (std::ranges::find(seen, v.scene.get()) == seen.end()) {
        seen.push_back(v.scene.get());
        std::vector<exprnodes::SurfaceKey> theirs;
        for (auto& f : v.scene->formulas()) theirs.push_back({f.kernel, std::move(f.outputs)});
        const auto rows = v.scene->row_asks();
        const schema::View& view = *eval::view_of(*of.container().package()->composition(), v.node);
        const auto own = view.shot() ? package::Package::open(v.scene->container()) : shaders;
        all.push_back({exprnodes::Package::open(resources_of(v.scene), std::move(theirs)), own,
                       rows.empty() ? nullptr : rows::Package::open(rows), v.scene->has_world(), v.scene->may_finish(), v.scene->has_finish(), v.scene->may_layer(), false, {}, v.scene->has_planes()});
        self(self, *v.scene, own);
      }
  };
  views(views, *scene, all[0].shaders);
  return join(all);
}

Brought join(std::span<const Brought> all) {
  if (all.size() == 1) return all[0];
  std::vector<std::shared_ptr<const exprnodes::Package>> formulas;
  std::vector<std::shared_ptr<const package::Package>> shaders;
  std::vector<std::shared_ptr<const rows::Package>> tables;
  std::shared_ptr<const ir::Blobs> blobs;  // one store for them all
  bool world = false;
  for (const Brought& b : all) {
    formulas.push_back(b.formulas), shaders.push_back(b.shaders);
    world = world || b.world;
    if (b.blobs) blobs = b.blobs;
    if (b.rows) tables.push_back(b.rows);
  }
  return {exprnodes::Package::join(formulas), package::Package::join(shaders), tables.empty() ? nullptr : rows::Package::join(tables), world, std::ranges::any_of(all, &Brought::finish), std::ranges::any_of(all, &Brought::glows),
          std::ranges::any_of(all, &Brought::layers), std::ranges::any_of(all, &Brought::measured), std::move(blobs), std::ranges::any_of(all, &Brought::planes)};
}

// What it was given, and what it was not: all but where its blobs lie follows from the scene.
static Brought whole(Brought made, const std::shared_ptr<const scene::OpenedScene>& scene) {
  if (made.formulas) return made;
  Brought out = brought_by(scene);
  out.blobs = std::move(made.blobs);
  return out;
}

// As OpenedScene::packages.
static std::vector<const ir::Container*> containers_of(const scene::OpenedScene& scene) {
  std::vector<const ir::Container*> out{&scene.container()};
  for (const auto& v : scene.views())
    for (const ir::Container* c : containers_of(*v.scene))
      if (std::ranges::find(out, c) == out.end()) out.push_back(c);
  return out;
}

SceneWorkers::SceneWorkers(std::shared_ptr<const scene::OpenedScene> opened, Brought made, std::string named, Ahead ahead,
                           std::shared_ptr<const ir::PictureSource> videos)
    : scene(std::move(opened)), footage(scene ? media::openPictures(containers_of(*scene), made.blobs, std::move(videos)) : std::move(videos)), name(!named.empty() || !scene ? std::move(named) : scene->container().package_hash.hex()),
      brought(whole(std::move(made), scene)), sets(*scene), ahead_(std::move(ahead)) {}

bool keeps_layers(const graph::ResolvedPreset& preset) {
  return reads_layers(preset) && preset.group(coverage2d::kPartsKind) == coverage2d::kGroup;
}
bool reads_layers(const graph::ResolvedPreset& preset) {
  return preset.group("engine.overlay2d") == coverage2d::kGroup && preset.group(coverage2d::kLayerKind) == coverage2d::kGroup;
}

bool has_3d(const scene::FrameDescription& d) { return d.scene3 && d.scene3->shows(); }

struct Describer::Views {
  Blur blur;  // that the frame is asked for under
  struct Of {
    std::uint32_t node = 0;
    Describer by;
    scene::Vec2 size{};
    // The last frame described: a frame asks more than once where it is described at more moments than the first it tries.
    std::int64_t frame = -1;
    Blur blur{};
    std::shared_ptr<const scene::FrameDescription> seen{};
  };
  std::vector<Of> all;
};

bool reads_beside(const scene::FrameDescription& d, const Blur& blur) { return blur.beside && has_3d(d); }
std::array<std::int64_t, graph::kRecordOffsets.size()> frames_beside(const scene::OpenedScene& scene, std::int64_t frame) {
  return graph::frames_beside(frame, scene.duration(), eval::jumps(*scene.container().package()));
}

RecordSets::RecordSets(const scene::OpenedScene& scene) : from_{0} {
  const auto begin = [&](std::int64_t frame) {
    if (frame > from_.back()) from_.push_back(frame);
  };
  for (const schema::SolvedInterval& item : eval::timeline_items(*scene.container().package()))
    if (item.end() - item.start() >= kCounted) begin(item.start()), begin(item.end());
}

std::uint32_t RecordSets::at(std::int64_t frame) const {
  if (frame < 0) return 0;  // outside the scene: nobody reads it
  return std::uint32_t((frame - *std::prev(std::ranges::upper_bound(from_, frame))) % graph::kRecordSets);
}

std::array<std::uint32_t, 5> RecordSets::around(std::int64_t frame) const {
  static_assert(graph::kRecordOffsets.size() == 4);
  std::array<std::uint32_t, 5> out{at(frame)};
  for (std::size_t k = 0; k < graph::kRecordOffsets.size(); ++k) out[k + 1] = at(frame + graph::kRecordOffsets[k]);
  return out;
}

Describer::Describer(std::shared_ptr<const scene::OpenedScene> scene, const scene::WorkerOptions& options)
    : scene_(std::move(scene)), worker_(scene_, options), flat_pictures_(std::make_shared<view3d::FlatPictures>()), spreads_(std::make_shared<MeshSpreads>()), all_light_(options.all_light) {
  if (!scene_ || scene_->views().empty()) return;
  views_ = std::make_shared<Views>();
  for (const auto& v : scene_->views()) {
    const auto& size = *v.scene->container().package()->composition()->frame_size();
    views_->all.push_back({v.node, Describer(v.scene, options), {float(size.x()), float(size.y())}});
  }
  worker_.show_views([views = views_](std::uint32_t node, std::int64_t frame, const eval::Shutter&, bool, ir::Diagnostics& diagnostics) {
    const auto at = std::ranges::find(views->all, node, &Views::Of::node);
    if (at == views->all.end()) return std::shared_ptr<const scene::FrameDescription>();
    if (at->seen && at->frame == frame && at->blur == views->blur) return at->seen;
    // As high as the whole picture is, whatever it is shown at: what it holds does not follow from where it stands.
    Blur blur = views->blur;
    if (blur.size[1]) blur.size[0] = std::uint32_t(std::clamp(std::round(blur.size[1] * double(at->size[0]) / at->size[1]), 1., double(blur.size[0])));
    at->seen = at->by.describe(frame, blur, diagnostics);
    at->frame = frame, at->blur = views->blur;
    return at->seen;
  });
}

Blur blur_of(const graph::ResolvedPreset& preset, const graph::RegistrySnapshot& registry, bool only_3d, Kept kept, bool two_views) {
  const auto& settings = *preset.table.settings;
  Blur out{eval::Shutter::of(settings), only_3d, kept};
  out.beside = !preset.group(graph::kRecord).empty();
  out.cards = !preset.group(coverage2d::kCardsKind).empty();
  if (!two_views || preset.group(view3d::kShutter).empty()) return out;
  out.size = {settings.output_width, settings.output_height};
  out.lit = registry.kind(view3d::kShutterLookup) != nullptr;
  out.middle = preset.group(view3d::kShutter) == view3d::kOneView && (!out.lit || preset.group(view3d::kShutterLookup) == view3d::kOneViewGiven);
  out.crowds = out.lit && registry.implementation(view3d::kCrowdList, view3d::kCrowdList) != nullptr;
  return out;
}

// Rays ask at every eighth of the shutter, and where a thing stands there two moments tell; not what shape it has. A small lit
// surface that changes its shape is worked out at every step, then, and has as many structures for rays. A dense one shows its two
// shapes, each for half of the shutter: at every step, 3.8 million triangles are 48 of a frame's 66 ms, and some 6 GB. Its light, which
// both views take as it is at one step, is the mean of all steps': a lantern on a ship goes a pixel or two meanwhile. Where some light
// shines between the two moments alone, a flash, the frame is asked at every step.
constexpr std::uint64_t kDense = std::uint64_t(1) << 17;  // points of all that change, in a frame

static std::uint64_t changing_points(const scene::FrameDescription& d) {
  std::uint64_t out = 0;
  for (const auto& placed : d.scene3->runs) {
    if (!(placed.run->formula || placed.run->sampled) || placed.run->steps < 2) continue;
    for (const scene::Draw3& w : placed.run->draws) {
      if (w.domain != schema::RadiometricDomain::SceneReferred) continue;
      if (w.kind == scene::Draw3::Kind::Shape && w.shape->at.size() > 1) out += w.shape->points;
      if (w.kind == scene::Draw3::Kind::Kernel && exprnodes::leaf_steps(w.kernel) > 1) out += std::uint64_t(w.kernel.u_samples) * w.kernel.v_samples;
    }
  }
  return out;
}

// How many copies move, each its own way; and a frame has too many for one view with more than one for so many pixels. Those of
// flat pictures that were set apart are not counted: the view's look-up meets the few of them alone that are too large to be laid over it.
constexpr std::uint32_t kCrowded = 1024;
static std::uint64_t moving_copies(const scene::Scene3& s) {
  std::uint64_t n = 0;
  for (const auto& placed : s.runs)
    for (const scene::Draw3& d : placed.run->draws)
      if (scene::rows_move(d) && !d.flat) n += view3d::DrawList::rows_of(d);
  return n;
}

// Sets the frame's copies of flat pictures apart, where one view in the middle of the shutter can have them laid over it: under a
// camera with perspective. Opaque ones only where they move and are many: a view has them right where they stand, and a few of them cost
// it little.
constexpr std::uint32_t kFewCards = 64;
bool Describer::crowd_apart(std::shared_ptr<const scene::FrameDescription>& d, const Blur& blur) {
  if (!d->view || std::ranges::any_of(d->view->steps, [](const auto& s) { return s.projection != schema::Projection::Perspective; })) return false;
  // Its targets are up to four pictures across, and textures have an end.
  if (std::max(blur.size[0], blur.size[1]) > 8192) return false;
  // One view has its cards from their paths, and not all that a card may show is drawn from those.
  if (std::ranges::any_of(d->scene3->cards, [](const scene::Card& c) { return view3d::only_as_picture(c.content->draws, c.content->groups); })) return false;
  const bool still = !view3d::crowd_moves(*d);
  auto apart = scene::with_crowds(*d, [&](const scene::Draw3& draw) -> std::shared_ptr<const scene::FlatPicture> {
    if (!draw.translucent && (still || rows::layout_of(*draw.copied->places).rows < kFewCards)) return nullptr;
    return flat_pictures_->of(draw, resources_of(scene_));
  });
  if (!apart || !view3d::shutter_draws(*apart, blur.size[0], blur.size[1])) return false;
  d = std::move(apart);
  return true;
}

// One view is asked where a thing was by the depth that the thing has in it. What turns far about an axis that points aside of the eye goes
// over the picture by its depth as well, and where a guess of that misses by a good part of the thing, another part of it is found or none.
// How far such a one turns from the middle of the shutter to its end, in degrees; 0: none does. Of a formula's surface and of one that
// bends no box is known here, and either is taken for as deep as it is wide.
static double turns_aslant(const scene::FrameDescription& two, std::uint32_t height, const regions::ResourceFn& resources, MeshSpreads& meshes) {
  constexpr double kFar = std::numbers::pi / 4, kPart = .35, kPixelsAt1080 = 8;
  using V = std::array<double, 3>;
  const auto dot = [](const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  const auto unit = [&](V a) { const double n = std::max(std::sqrt(dot(a, a)), 1e-30); return V{a[0] / n, a[1] / n, a[2] / n}; };
  std::optional<scene::Between::Place> eye;  // the world from the view, in the middle
  for (const auto& placed : two.scene3->runs) {
    if (placed.run->steps < 2) continue;
    for (const scene::Draw3& d : placed.run->draws) {
      if (d.apart() || d.model.size() != 2 || d.model[0].turn == d.model[1].turn) continue;
      const scene::Between between(d.model[0], d.model[1]);
      const double angle = between.turn() / 2;
      if (angle < kFar) continue;
      if (!eye) eye = scene::EyeBetween(two.view->steps).world_from_view(8);
      const bool boxed = d.kind == scene::Draw3::Kind::Mesh;
      const auto box = boxed ? meshes.of(d.mesh, 0, resources) : MeshSpreads::Spread{};
      const auto m = between.at(8), way = between.way(8, 16);
      V middle{m[12], m[13], m[14]};
      for (std::size_t axis = 0; axis < 3; ++axis)
        for (std::size_t k = 0; k < 3; ++k) middle[k] += m[4 * axis + k] * (box.lo[axis] + box.hi[axis]) / 2;
      const scene::CameraStep& lens = two.view->steps[0];
      const bool flat = lens.projection != schema::Projection::Perspective;
      const scene::Vec3d& origin = two.scene3->origin;  // which the camera is counted from, and a draw's pose not
      V to{middle[0] - origin[0] - (*eye)[12], middle[1] - origin[1] - (*eye)[13], middle[2] - origin[2] - (*eye)[14]};
      const double away = std::sqrt(dot(to, to));
      if (flat) to = {-(*eye)[8], -(*eye)[9], -(*eye)[10]};
      to = unit(to);
      V turned{};
      for (std::size_t k = 0; k < 3; ++k) turned[k] = way[k] * to[0] + way[4 + k] * to[1] + way[8 + k] * to[2];
      turned = unit(turned);
      double deep = 0, wide = 0;
      for (std::size_t axis = 0; axis < 3; ++axis) {
        V side{};
        for (std::size_t k = 0; k < 3; ++k) side[k] = m[4 * axis + k] * (box.hi[axis] - box.lo[axis]) / 2;
        const double in = dot(side, to);
        deep += std::abs(in), wide = std::max(wide, std::sqrt(std::max(dot(side, side) - in * in, 0.)));
      }
      const V off{turned[0] - to[0], turned[1] - to[1], turned[2] - to[2]};
      if (!boxed && std::sqrt(dot(off, off)) > kPart) return angle * 180 / std::numbers::pi;
      const double misses = deep * std::sqrt(dot(off, off));
      const double pixels = height / (flat ? double(lens.ortho_height) : 2 * std::tan(double(lens.vertical_fov) / 2) * std::max(away, 1e-9));
      if (misses > kPart * wide && misses * pixels > kPixelsAt1080 * height / 1080) return angle * 180 / std::numbers::pi;
    }
  }
  return 0;
}

// Whether it shows something clear, which only a lit view does (clear.h).
static bool clears(const scene::FrameDescription& d) {
  return std::ranges::any_of(d.scene3->runs, [](const auto& p) { return p.run->clear; });
}

std::shared_ptr<const scene::FrameDescription> Describer::at_two(std::int64_t frame, const Blur& blur, std::string& why) {
  const auto no = [&](std::string reason) { return why = std::move(reason), nullptr; };
  if (!blur.size[1] || blur.shutter.steps != scene::kMostMoments) return no("its shutter has another number of steps than a film's");
  if (scene_->shows_world(frame)) return no("it shows layers in the world");
  ir::Diagnostics later;  // what is wrong is said by the description at every step
  auto two = worker_.describe(frame, {2, blur.shutter.angle}, later, keeps(blur), blur.cards, drawn_,
                              blur.middle ? scene::Worker::Shade::AtMiddle : scene::Worker::Shade::AtSteps);
  if (!two || later.has_errors()) return nullptr;
  if (scene::cutters_slide(*two)) return no("what cuts a body moves while its shutter is open");  // each step has cut faces of its own
  // Why the views are still two where one is asked for.
  std::string pair;
  if (two->scene3 && !two->scene3->lines.empty()) pair = "it has lines in space, which ask two views what hides them";
  else if (two->scene3 && clears(*two)) pair = "it has clear solids, through which rays go from two views alone";
  // Between two moments of what a shader makes nothing is known, and a middle would be between them.
  else if (two->scene3 && std::ranges::any_of(two->scene3->runs, [](const auto& placed) {
             return placed.run->formula && std::ranges::any_of(placed.run->draws, [](const scene::Draw3& w) { return w.kernel.texture_count && w.kernel.steps() > 1; });
           })) pair = "a field that a surface is made from changes while its shutter is open";
  // A frame with copies of flat pictures has one view whatever the preset names, and that has its cards from their paths.
  const bool crowd = blur.crowds && two->scene3 && pair.empty() && crowd_apart(two, blur);
  if (!crowd && (keeps(blur) || blur.cards) && two->scene3 && !two->scene3->cards.empty()) pair = "its cards are read as pictures";
  const bool middle = (blur.middle || crowd) && pair.empty();
  // Its shaders gave their numbers of the middle, or each of two views shows its own instant's.
  if (blur.middle != middle && worker_.shading_varies(frame, blur.shutter)) {
    two = worker_.describe(frame, {2, blur.shutter.angle}, later, keeps(blur), blur.cards, drawn_, middle ? scene::Worker::Shade::AtMiddle : scene::Worker::Shade::AtSteps);
    if (!two || later.has_errors() || (crowd && !crowd_apart(two, blur))) return nullptr;
  }
  if (two->scene3 && scene::light_steps(*two->scene3) != 1 && scene::moving_steps(*two) == 1) {
    if (!middle || !(blur.still_too || crowd) || !has_3d(*two)) return no("nothing moves in it but its light");  // engine.view3d has it at every step, or the mean of all
    two = scene::under_mean_light(*two);
  }
  const bool still = scene::scene3_steps(*two) == 1;
  // Equal quarters cannot prove a shader held through the exposure. The single-view mode already
  // asked at its actual middle; a moving frame already has its two views.
  if (still && !middle && worker_.shading_varies(frame, blur.shutter)) return no("a shader's numbers may change while its shutter is open");
  if (std::string refused; !still && (scene::moving_steps(*two) != 2 || !(refused = view3d::shutter_refuses(*two, blur.size[0], blur.size[1])).empty())) return no(std::move(refused));
  if (!still && scene::comes_or_goes(*two->scene3)) return no("a thing comes or goes while its shutter is open");  // the two don't tell when
  if (!still && !blur.lit && view3d::has_lines(*two)) return nullptr;  // engine.shutter alone draws none
  if (const double far = !still && middle ? turns_aslant(*two, blur.size[1], resources_of(scene_), *spreads_) : 0; far > 0)
    return no("something in it turns by " + std::to_string(std::lround(2 * far)) + " degrees while its shutter is open, about an axis aslant to the camera");
  // One view asks for the copies' rows at its own moment too.
  const bool copied = !still && std::ranges::any_of(two->scene3->runs, [](const auto& placed) { return placed.run->copied && std::ranges::any_of(placed.run->draws, [](const scene::Draw3& w) { return w.copied && !w.apart(); }); });
  // Where a tile has more things that move than its list holds, nearly every pixel looks for them at every instant.
  if (const std::uint64_t rows = copied && middle ? moving_copies(*two->scene3) : 0; rows > std::uint64_t(blur.size[0]) * blur.size[1] / kCrowded)
    return no(std::to_string(rows) + " copies move in it, and one view has to look for each of so many longer than eight steps take to draw them");
  const bool changes = !still && scene::light_steps(*two->scene3).value_or(2) > 1;  // the light
  if (changes || (!still && (two->around || shadows::shadowed(*two) || view3d::needs_lit(*two->scene3) || clears(*two)))) {
    const std::uint64_t points = changing_points(*two);
    if (!blur.lit || (points && points < kDense)) return no("a small surface that the light's rays meet changes its shape");
    if (!points && changes && !middle) return no(std::move(pair));  // one view has the light's mean itself (with_middle)
    if (points) {
      const auto every = worker_.lights(*two, frame, blur.shutter);  // the things needn't stand at each step for that
      if (!every || !scene::same_lights(*two, *every)) return no("some light shines between its moments alone");
      two = scene::with_still_light(*two, *every);
    }
  }
  const scene::PathExtent extent = [&](const ir::Hash& path) {
    const auto [at, is_new] = extents_.try_emplace(path);
    if (is_new) at->second = scene::path_extent(resources_of(scene_)(path));
    return at->second;
  };
  auto steps = scene::overlay_moments(*two, double(blur.size[1]) / two->view->frame_size[1], extent);
  if (steps.empty() && !two->overlay.empty()) return no("the 2D over it shows other things at one moment than at another");
  std::shared_ptr<scene::Finish> finish;  // where what is fixed over it moves, as it is in the middle
  if (two->finish && two->finish->earlier) {
    finish = std::make_shared<scene::Finish>(*two->finish);
    finish->fixed = scene::overlay_middle(finish->earlier, finish->fixed, extent);
    if (!finish->fixed) return no("what is fixed over it shows other things at one moment than at another");
    finish->earlier = nullptr, finish->hash = scene::finish_hash(*finish);
  }
  // The composite takes one or every step; those that are the same are drawn once.
  if (still && steps.size() > 1) {
    std::vector<std::shared_ptr<const scene::OverlayStep>> every;
    for (std::size_t k = 0; k < blur.shutter.steps; ++k) every.push_back(steps[k * steps.size() / blur.shutter.steps]);
    steps = std::move(every);
  }
  if (finish || steps != two->overlay) {
    auto placed = std::make_shared<scene::FrameDescription>(*two);
    placed->overlay = std::move(steps);
    if (finish) placed->finish = std::move(finish);
    scene::seal(*placed);
    two = std::move(placed);
  }
  // Copies set apart are asked for in the middle too, which tells those that leap to another place from those that go there.
  const bool apart = crowd && !still && std::ranges::any_of(two->scene3->runs, [](const auto& placed) { return std::ranges::any_of(placed.run->draws, [](const scene::Draw3& d) { return d.apart() && scene::rows_move(d); }); });
  if (crowd && !copied && !apart) return still ? scene::middle_of_still(*two) : scene::with_middle(*two);
  if ((copied && middle) || apart) {
    const auto three = worker_.describe(frame, {3, blur.shutter.angle, true}, later, false);
    auto out = three && !later.has_errors() ? scene::with_middle(*two, three.get()) : nullptr;
    return out ? out : no("its copies are of other rows at one moment than at another");
  }
  if (!still) why = std::move(pair);
  if (!middle || (still && !(blur.still_too && has_3d(*two)))) return two;
  return still ? scene::middle_of_still(*two) : scene::with_middle(*two);
}

std::shared_ptr<const scene::FrameDescription> Describer::blurred(std::int64_t frame, const Blur& blur, ir::Diagnostics& diagnostics) {
  std::string why;
  auto out = at_two(frame, blur, why);
  if (!out) out = worker_.describe(frame, blur.shutter, diagnostics, keeps(blur), blur.cards, drawn_);
  if (why.empty() || !blur.middle || !out || !has_3d(*out) || scene::moving_steps(*out) == 1) return out;
  auto said = std::make_shared<scene::FrameDescription>(*out);
  said->not_one = std::move(why);
  return said;
}

std::shared_ptr<const scene::FrameDescription> Describer::describe(std::int64_t frame, const Blur& blur, ir::Diagnostics& diagnostics, std::span<const ir::Hash> drawn) {
  if (views_) views_->blur = blur;
  drawn_ = drawn;
  if (!blur.only_3d || scene_->shows_world(frame)) return blurred(frame, blur, diagnostics);
  // What lies in the 3D pass is read at the frame's start under any shutter, so both descriptions answer alike.
  if (!scene_->draws_3d()) return worker_.describe(frame, {}, diagnostics, keeps(blur), blur.cards, drawn_);
  if (!flat_) {
    ir::Diagnostics later;  // what is wrong at a later step than the first is nothing to a frame that has the first alone
    auto out = blurred(frame, blur, later);
    if (out && has_3d(*out)) {
      for (const ir::Diagnostic& i : later.items()) diagnostics.add(*i.code, i.message);
      return out;
    }
  }
  auto out = worker_.describe(frame, {}, diagnostics, keeps(blur), blur.cards, drawn_);
  flat_ = out && !has_3d(*out);
  if (!out || flat_) return out;
  return blurred(frame, blur, diagnostics);
}

std::shared_ptr<const scene::FrameDescription> SceneWorkers::describe(std::int64_t frame, const Blur& blur,
                                                                     ir::Diagnostics& diagnostics, std::span<const ir::Hash> drawn) {
  if (ahead_ && drawn.empty())
    if (auto made = ahead_(frame)) return made;
  std::optional<Describer> worker;
  {
    std::lock_guard lock(mutex_);
    if (const auto it = std::ranges::find(idle_, blur.all_light, &Describer::all_light); it != idle_.end()) {
      std::iter_swap(it, idle_.end() - 1);
      worker.emplace(std::move(idle_.back()));
      idle_.pop_back();
    }
  }
  if (!worker) {
    scene::WorkerOptions options;
    options.all_light = blur.all_light;
    worker.emplace(scene, options);
  }
  // Don't return a worker that threw partway through advancing the scene.
  auto description = worker->describe(frame, blur, diagnostics, drawn);
  {
    std::lock_guard lock(mutex_);
    idle_.push_back(std::move(*worker));
  }
  return description;
}

// A formula's points at a step of its values, on the CPU as the device works them out; none of one that has no tape.
static std::vector<float> points_of(const exprnodes::Package& formulas, const scene::Kernel& k, std::size_t step) {
  const exprnodes::Surface* s = formulas.find(k.kernel, k.outputs);
  if (!s || !s->error.empty() || !s->tape_error.empty() || !s->lowered) return {};
  std::vector<std::uint32_t> tape = s->tape;
  if (!s->columns.empty()) expr::put_samples(tape, s->tape_headers, *s->lowered);
  const std::span<const float> leaves = std::span(k.params).subspan(step * k.leaf_count, k.leaf_count);
  std::vector<float> out;
  out.reserve(std::size_t(k.u_samples) * k.v_samples * 3);
  // As the interpreter's grid has it: both ends of each range exactly.
  const auto at = [](float from, float to, std::uint32_t i, std::uint32_t n) { return i + 1 == n ? to : from + (to - from) * (float(i) / float(n - 1)); };
  for (std::uint32_t v = 0; v < k.v_samples; ++v)
    for (std::uint32_t u = 0; u < k.u_samples; ++u) {
      const auto p = expr::run_tape(tape, at(k.domain[0], k.domain[1], u, k.u_samples), at(k.domain[2], k.domain[3], v, k.v_samples), leaves).p;
      out.insert(out.end(), p.begin(), p.end());
    }
  return out;
}

OverlayStores OverlayStores::make() {
  return {std::make_shared<coverage2d::OutlineStore>(), std::make_shared<coverage2d::bin::PathStore>(),
          std::make_shared<coverage2d::SoftStore>(), std::make_shared<coverage2d::LayerStore>(), std::make_shared<cuts::Faced>(), nullptr};
}

std::size_t OverlayStores::bytes() const { return outlines->bytes() + paths->bytes() + soft->bytes() + soft->images().bytes() + cuts->bytes(); }

// The resident bytes that the pictures of a frame's overlay may take beside its 3D and its shaders' pictures: half of what that leaves, so that there is room
// for the staging of a copy, and beside one shot's for the next's. Without room they go with the frame.
static std::uint64_t room_beside(std::initializer_list<const loop::ResidentSet*> others, std::uint64_t limit) {
  std::uint64_t taken = 0, largest = 0;
  for (const loop::ResidentSet* set : others)
    for (std::uint32_t i = 0; set && i < set->size(); ++i) taken += set->layout(i).bytes, largest = std::max(largest, set->layout(i).bytes);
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

// `runs` of [first, end) of a scene, where a frame reads those beside it. Two frames are one picture only where all that both read is of
// their own run: of another, each brings the rays of its own place in its item (RecordSets), so the same contents at the same offsets are two pictures.
static std::vector<scene::OpenedScene::Run> runs_beside(std::span<const scene::OpenedScene::Run> runs, std::int64_t first, std::int64_t end,
                                                        const scene::OpenedScene& scene) {
  const auto run_of = [&](std::int64_t frame) {
    return std::ranges::upper_bound(runs, frame, {}, &scene::OpenedScene::Run::first) - runs.begin();
  };
  const auto alone = [&](std::int64_t frame) {  // reads nothing of another run
    return std::ranges::all_of(frames_beside(scene, frame), [&](std::int64_t at) { return at == graph::kNoFrame || run_of(at) == run_of(frame); });
  };
  std::vector<scene::OpenedScene::Run> out;
  for (std::int64_t f = first; f < end; ++f)
    if (f > first && run_of(f) == run_of(f - 1) && alone(f) && alone(f - 1)) ++out.back().length;
    else out.push_back({f, 1});
  return out;
}

PackageSource::PackageSource(std::shared_ptr<SceneWorkers> workers, std::vector<std::int64_t> frames,
                             std::shared_ptr<const graph::RegistrySnapshot> registry,
                             std::shared_ptr<const graph::ResolvedPreset> preset,
                             std::shared_ptr<loop::ResidentStore> store, graph::TodayRoots roots, ViewBounds bounds,
                             Positions positions, std::span<const ir::Hash> keys,
                             OverlayStores kept, std::shared_ptr<graph::PlanMemo> plans,
                             std::shared_ptr<const graph::ResolvedPreset> flat, Kept whose, std::shared_ptr<InSteps> in_steps)
    : workers_(std::move(workers)),
      maker_(std::move(registry), std::move(preset), std::move(store), std::move(roots), bounds, std::move(kept),
             std::move(plans), std::move(flat), whose, std::move(in_steps)) {
  if (!workers_) throw std::invalid_argument("package source requires an opened scene");
  maker_.tell_of(workers_->scene);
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
      const std::int64_t first = frames[at], last = frames[end - 1] + 1;
      const auto shutter = eval::Shutter::of(maker_.settings());
      constexpr std::int64_t kReach = std::max(-graph::kRecordOffsets.front(), graph::kRecordOffsets.back());
      const auto runs = maker_.blur().beside && first >= 0 && last <= duration
                            ? runs_beside(workers_->scene->runs(std::max<std::int64_t>(0, first - kReach), std::min(duration, last + kReach), shutter), first, last, *workers_->scene)
                            : workers_->scene->runs(first, last, shutter);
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
  const std::int64_t frame = runs_[pos].first;
  if (!maker_.blur().beside) return own(frame);
  const auto it = kept(frame);
  if (!it->refusal.empty() || !graph::has_record(*it->graph)) return it;
  std::vector<std::shared_ptr<const loop::Described>> frames;
  for (const std::int64_t at : frames_beside(*workers_->scene, frame)) {
    frames.push_back(at == graph::kNoFrame ? nullptr : kept(at));
    if (!frames.back() || frames.back()->refusal.empty()) continue;
    auto result = refused(it->name + " reads another: " + frames.back()->refusal);
    result->name = it->name, result->fault = frames.back()->fault;
    return result;
  }
  return maker_.beside(*it, frames, workers_->sets.around(frame));
}

std::shared_ptr<const loop::Described> PackageSource::kept(std::int64_t frame) {
  // Those that the frames being described read, for as many threads as describe at once.
  constexpr std::size_t kKept = 32;
  std::promise<std::shared_ptr<const loop::Described>> making;
  std::shared_future<std::shared_ptr<const loop::Described>> made;
  decltype(kept_)::value_type gone;  // let go outside the lock
  {
    std::lock_guard l(m_);
    if (const auto it = std::ranges::find(kept_, frame, &decltype(kept_)::value_type::first); it != kept_.end()) {
      made = it->second;
      std::rotate(it, it + 1, kept_.end());
    } else {
      kept_.emplace_back(frame, making.get_future().share());
      if (kept_.size() > kKept) gone = std::move(kept_.front()), kept_.pop_front();
    }
  }
  if (made.valid()) return made.get();
  try {
    auto out = own(frame);
    making.set_value(out);
    return out;
  } catch (...) {
    making.set_exception(std::current_exception());
    throw;
  }
}

std::shared_ptr<const loop::Described> PackageSource::own(std::int64_t frame) {
  auto refused = [](std::string why) {
    auto result = std::make_shared<loop::Described>();
    result->refusal = std::move(why);
    return result;
  };
  const std::string name = "scene frame " + std::to_string(frame);
  if (frame < 0 || frame >= workers_->scene->duration()) {
    auto result = refused(name + ": outside package duration");
    result->name = name;
    return result;
  }
  auto result = maker_.make(
      name,
      [&](ir::Diagnostics& diagnostics, std::span<const ir::Hash> drawn) {
        return workers_->describe(frame, maker_.blur(), diagnostics, drawn);
      },
      resources_of(workers_->scene, workers_->footage), workers_->brought, runs_.size() == 1);
  result->sizedAs = workers_->name;
  return result;
}

std::shared_ptr<loop::Described> FrameMaker::beside(const loop::Described& own,
                                                    std::span<const std::shared_ptr<const loop::Described>> frames,
                                                    const std::array<std::uint32_t, 5>& sets) const {
  auto out = std::make_shared<loop::Described>(own);
  std::array<graph::Neighbour, graph::kRecordOffsets.size()> near;
  for (std::size_t k = 0; k < near.size(); ++k) near[k] = {graph::kRecordOffsets[k], frames[k] ? frames[k]->graph.get() : nullptr, sets[k + 1]};
  const graph::ResolvedPreset& preset = own.preset ? *own.preset : *preset_;
  if (std::string why = plan_into(*out, graph::beside(*own.graph, *registry_, near, sets[0]), *plans_, preset, *registry_); !why.empty()) {
    out->refusal = out->name + ", with those beside it: " + why;
    return out;
  }
  std::vector<std::shared_ptr<const loop::ResidentSet>> residents{own.residents};
  auto& data = out->neighbours;
  for (std::size_t k = 0; k < near.size(); ++k) {
    if (std::ranges::none_of(out->graph->nodes(), [&](const graph::Node& n) { return n.frame == near[k].offset; })) continue;
    const auto& theirs = frames[k]->contexts;  // its own, and those of the views on its surfaces, which its record sees
    data.resize(std::max(data.size(), theirs.size()));
    for (std::size_t c = 0; c < theirs.size(); ++c) data[c].emplace(near[k].offset, theirs[c]);
    out->others.insert(frames[k]->others.begin(), frames[k]->others.end());
    if (std::ranges::find(residents, frames[k]->residents) == residents.end()) residents.push_back(frames[k]->residents);
  }
  if (residents.size() > 1) out->residents = store_->join(residents);
  return out;
}

void InSteps::add(const std::string& why, std::size_t steps, const std::string& frame) { add(why, steps, shot_, frame); }
void InSteps::add(const std::string& why, std::size_t steps, const std::string& shot, const std::string& frame) {
  if (of_) return of_->add(why, steps, shot, frame);
  const std::lock_guard l(mutex_);
  Frames& of = why_[why];
  of.steps = steps;
  of.names.emplace(shot, frame.size(), frame);
}

void InSteps::tell(ir::Diagnostics& d) {
  const std::lock_guard l(mutex_);
  for (const auto& [why, of] : why_) {
    const auto& [shot, length, frame] = *of.names.begin();
    d.add(ir::code("BLUR_IN_STEPS"), (shot.empty() ? "" : shot + ", ") + frame + (of.names.size() > 1 ? " and " + std::to_string(of.names.size() - 1) + " more were" : " was") +
                                         (of.steps ? " drawn now as " + std::to_string(of.steps) + " separate pictures over the open shutter: " : " drawn from two views of the open shutter, and not from one: ") + why);
  }
  why_.clear();
  for (const auto& [at, node] : white_) {
    const auto& [shot, file, line, id] = at;
    ir::Diagnostic& x = d.add(ir::code("VIEW_ENDS_AT_WHITE"), (shot.empty() ? "" : shot + ", ") + node + ": in a PQ video this view goes up to white and in sRGB's colours, and no further, as on an sRGB screen; its scene may hold more light than that");
    x.file = file, x.line = line, x.node_id = id;
  }
  white_.clear();
  for (const auto& [shot, scene] : scenes_) {
    const auto& nodes = *scene->container().package()->composition()->nodes();
    for (std::uint32_t i = 0; i < nodes.size(); ++i) {
      if (!held_.contains({shot, scene->evaluator().entity(i)})) continue;
      const schema::Provenance* from = nodes.Get(i)->provenance();
      ir::Diagnostic& x = d.add(ir::code("LIGHT_HELD"), (shot.empty() ? "" : shot + ", ") + "node " + std::to_string(i) + ": its colour is above 1, so it would send back more light than comes to it; it is seen as it is, and what it sends on to other things is held at all that comes");
      x.file = from && from->file() ? from->file()->str() : "", x.line = from ? from->line() : 0, x.node_id = nodes.Get(i)->id();
    }
  }
  held_.clear(), scenes_.clear();
}
void InSteps::held(std::span<const std::uint32_t> entities) { held(entities, shot_); }
void InSteps::held(std::span<const std::uint32_t> entities, const std::string& shot) {
  if (of_) return of_->held(entities, shot);
  const std::lock_guard l(mutex_);
  for (const std::uint32_t e : entities) held_.emplace(shot, e);
}
void InSteps::scene(std::shared_ptr<const scene::OpenedScene> of) { scene(std::move(of), shot_); }
void InSteps::scene(std::shared_ptr<const scene::OpenedScene> of, const std::string& shot) {
  if (of_) return of_->scene(std::move(of), shot);
  const std::lock_guard l(mutex_);
  scenes_[shot] = std::move(of);
}

void InSteps::white(const scene::OpenedScene& scene) { white(scene, shot_); }
void InSteps::white(const scene::OpenedScene& scene, const std::string& shot) {
  if (of_) return of_->white(scene, shot);
  const schema::ScenePackage& pkg = *scene.container().package();
  const std::lock_guard l(mutex_);
  std::vector<std::uint32_t> all = eval::views_past_white(pkg);
  for (const auto& v : scene.views())
    if (eval::view_of(*pkg.composition(), v.node)->shot() && eval::past_white(*v.scene->container().package())) all.push_back(v.node);
  for (const std::uint32_t i : all) {
    const schema::Node& n = *pkg.composition()->nodes()->Get(i);
    const schema::Provenance* from = n.provenance();
    white_.emplace(std::tuple<std::string, std::string, std::uint32_t, std::uint64_t>{shot, from && from->file() ? from->file()->str() : "", from ? from->line() : 0, n.id()}, "node " + std::to_string(i));
  }
}

FrameMaker::FrameMaker(std::shared_ptr<const graph::RegistrySnapshot> registry,
                       std::shared_ptr<const graph::ResolvedPreset> preset, std::shared_ptr<loop::ResidentStore> store,
                       graph::TodayRoots roots, ViewBounds bounds, OverlayStores kept, std::shared_ptr<graph::PlanMemo> plans,
                       std::shared_ptr<const graph::ResolvedPreset> flat, Kept whose, std::shared_ptr<InSteps> in_steps)
    : registry_(std::move(registry)), preset_(std::move(preset)), flat_(std::move(flat)), store_(std::move(store)),
      roots_(std::move(roots)), bounds_(bounds), whose_(whose == Kept::All && preset_ && !keeps_layers(*preset_) ? Kept::Worlds : whose),
      layer_bytes_(kept.layer_bytes), in_steps_(std::move(in_steps)), plans_(plans ? std::move(plans) : std::make_shared<graph::PlanMemo>()),
      sizes_(std::make_shared<Sizes>()), key_views_(std::make_shared<sky::KeptViews>()), draw_sets_(std::make_shared<view3d::DrawSets>()),
      cuts_(kept.cuts ? kept.cuts : std::make_shared<cuts::Faced>()), spreads_(std::make_shared<MeshSpreads>()) {
  if (!registry_ || !preset_ || !preset_->table.settings || !store_)
    throw std::invalid_argument("a frame is made with a registry, preset settings and a resident store");
  if (preset_->group("engine.overlay2d") == coverage2d::kGroup) {
    outlines_ = kept.outlines ? std::move(kept.outlines) : std::make_shared<coverage2d::OutlineStore>();
    paths_ = kept.paths ? std::move(kept.paths) : std::make_shared<coverage2d::bin::PathStore>();
    soft_ = kept.soft ? std::move(kept.soft) : std::make_shared<coverage2d::SoftStore>();
    reuse_ = std::make_shared<coverage2d::CpuReuse>();
    if (reads_layers(*preset_) && !roots_.ids)  // a kept picture has the ids of nothing in it
      layers_ = kept.layers ? std::move(kept.layers) : std::make_shared<coverage2d::LayerStore>();
    if (const auto c = graph::gpu_class(preset_->table.device_class); c && layers_) layers_->draw_on(*c);
    pictures_ = std::make_shared<coverage2d::PictureHistory>();
    refused_ = std::move(kept.refused);
  }
}

void FrameMaker::tell_of(const std::shared_ptr<const scene::OpenedScene>& scene) const {
  if (!in_steps_) return;
  if (ir::output_transform_of(settings().output_transform) == ir::OutputTransform::Pq) in_steps_->white(*scene);
  if (roots_.sums) in_steps_->scene(scene);
}

// Of the same frames at another size, kept, since the sizes that views are shown at are few; or many, while they grow, and
// then the oldest go.
std::shared_ptr<const FrameMaker> FrameMaker::sized(std::uint32_t width, std::uint32_t height, std::size_t nth) const {
  std::lock_guard lock(sizes_->mutex);
  auto& all = sizes_->all;
  if (const auto at = std::ranges::find_if(all, [&](const auto& m) { return m.first == nth && m.second->settings().output_width == width && m.second->settings().output_height == height; }); at != all.end())
    return at->second;
  const auto as = [&](const std::shared_ptr<const graph::ResolvedPreset>& of) -> std::shared_ptr<const graph::ResolvedPreset> {
    if (!of) return nullptr;
    auto out = std::make_shared<graph::ResolvedPreset>(*of);
    out->table.settings->output_width = width, out->table.settings->output_height = height;
    // As an sRGB screen shows it, whatever the film is for: it lies in the frame as a picture, and the frame's own output
    // takes it from there (InSteps::white tells what that leaves out).
    out->table.settings->output_transform = ir::name(ir::OutputTransform::Srgb);
    return out;
  };
  auto made = std::make_shared<FrameMaker>(registry_, as(preset_), store_, roots_, bounds_, OverlayStores{outlines_, paths_, soft_, layers_, cuts_, nullptr, layer_bytes_}, plans_, as(flat_), whose_);
  made->key_views_ = key_views_, made->draw_sets_ = draw_sets_, made->spreads_ = spreads_;
  all.emplace_back(nth, made);
  if (all.size() > 16) all.pop_front();
  return made;
}

std::shared_ptr<loop::Described> FrameMaker::make(
    std::string name, const std::function<std::shared_ptr<const scene::FrameDescription>(ir::Diagnostics&, std::span<const ir::Hash> drawn)>& describe,
    regions::ResourceFn resources, const Brought& brought, bool alone, std::uint32_t beside) const {
  // What this scene's frames read, by the decision that they are described by (Blur::kept).
  const std::shared_ptr<coverage2d::LayerStore> layers = whose_ == Kept::All || (whose_ == Kept::Worlds && brought.world) ? layers_ : nullptr;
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
  auto description = describe(diagnostics, {});
  if (!description || diagnostics.has_errors()) {
    std::string why = "frame description failed";
    for (const auto& item : diagnostics.items()) why += "\n" + item.to_json();
    return refuse(why);
  }
  // As it is drawn: with the faces of what is cut. And which entity is where depends on no light, so its passes are asked for
  // none; and what stands in the world is the overlay's.
  const auto drawn_as = [&](std::shared_ptr<const scene::FrameDescription> d) {
    cuts::Faced::Frame faced = cuts_->of(std::move(d), resources, preset_->table.settings->output_height,
                                         [&](const scene::Kernel& k, std::size_t step) { return points_of(*brought.formulas, k, step); });
    if (roots_.ids_alone) faced.description = scene::without_light(scene::laid_flat(std::move(faced.description)));
    // Metal's lit view runs no shader of a package yet: such a surface has its plain look there, and the job says so (the
    // daemon's tell_looks). The day it does, its preset has the group and this line goes.
    if (preset_->table.device_class == schema::DeviceClass::apple_tile && preset_->group(view3d::kMaterialLit).empty())
      faced.description = scene::without_materials(std::move(faced.description));
    return faced;
  };
  try {
    auto faced = drawn_as(std::move(description));
    description = std::move(faced.description), resources = std::move(faced.resources);
  } catch (const std::invalid_argument& e) {
    return refuse(e.what());
  }
  // The views that it shows, each made as a frame of its own size is; before anything is found by the description.
  const OnSurfaces on{resources, *spreads_, [&](const scene::Kernel& k, std::uint32_t step) { return brought.formulas ? exprnodes::about(*brought.formulas, k, step) : std::nullopt; }};
  std::vector<std::shared_ptr<loop::Described>> views;
  std::vector<std::uint32_t> maps;  // which of them is on surfaces, by FrameDescription::maps
  try {
    PlacedViews placed = place_views(description, preset_->table.settings->output_width, preset_->table.settings->output_height, on);
    maps = placed.maps;
    description = placed.frame;
    if (!placed.shown.empty() && roots_.ids) return refuse("a frame that shows views has no entity ids");
    beside *= std::uint32_t(1 + placed.shown.size());
    key_views_->beside(beside), draw_sets_->beside(beside);
    for (const auto& v : placed.shown) {
      views.push_back(sized(v.width, v.height, views.size())->make(result->name + ", a view", [&](ir::Diagnostics&, std::span<const ir::Hash>) { return v.seen; }, resources, brought, false, beside));
      if (!views.back()->refusal.empty()) return result->fault = views.back()->fault, result->refusal = views.back()->refusal, result;
    }
  } catch (const std::invalid_argument& e) {
    return refuse(e.what());
  }
  if (*output == ir::OutputTransform::Pq && shows_light(*description) &&
      !ir::shows_on_pq(ir::shown_by(preset_->table.settings->view_transform, description->view->look)))
    return no_output(std::string(ir::kNoPqSceneLight));
  // One preset for all of them: a flat one beside one in 3D is through the shutter too, as in a passage (film.cpp).
  if (flat_ && !has_3d(*description) && std::ranges::all_of(views, [](const auto& v) { return v->preset != nullptr; })) result->preset = flat_;
  const graph::ResolvedPreset& preset = result->preset ? *result->preset : *preset_;
  const auto& settings = *preset.table.settings;
  auto roots = roots_;
  if (roots.sums) {
    if (!registry_->kind(traced::kLightSum)) return refuse("ALL_LIGHT_UNSUPPORTED: all the light is followed on Vulkan with rays alone");
    if (roots.ids) return refuse("ALL_LIGHT_UNSUPPORTED: a picture with all its light has no entity ids yet");
    if (const std::string why = traced::refusal(*description); !why.empty()) return refuse(why);
    if (in_steps_)
      if (const auto held = traced::held(*description); !held.empty()) in_steps_->held(held);
    roots.two_views = roots.cards = false;
  }
  for (const auto& v : views) {
    const auto& of = v->contexts[0]->settings;
    const bool same = of.output_width == settings.output_width && of.output_height == settings.output_height;
    roots.views.push_back({v->graph.get(), std::uint32_t(v->contexts.size()), same ? std::array<std::uint32_t, 2>{} : std::array{of.output_width, of.output_height}, std::ranges::find(maps, std::uint32_t(roots.views.size())) != maps.end()});
  }
  if (!maps.empty())
    roots.maps = [&](graph::GraphBuilder& b, std::span<const graph::NodeRef> shown) {
      std::vector<graph::NodeRef> out;
      for (std::size_t k = 0; k < maps.size(); ++k) {
        const scene::ViewMap& m = description->maps[k];
        out.push_back(pictures::add_map(b, graph::Input::of(shown[maps[k]]), m.width, m.height, m.numbers));
      }
      return out;
    };
  const bool layers_only = world2d::world_alone(*description);  // layers there, and nothing else in 3D
  // Two views don't tell what lies between them where a cut goes through a body (Describer::at_two).
  const bool by_two = view3d::shutter_draws(*description, settings.output_width, settings.output_height) && !scene::cutters_slide(*description);
  roots.two_views = roots.two_views && !layers_only && by_two && !preset_->group(view3d::kShutter).empty();
  if (view3d::has_lines(*description) && !registry_->kind(view3d::kShutterLookup)) roots.two_views = false;  // engine.shutter alone draws none
  const bool two = by_two && looked_up(*description, roots) && registry_->kind(view3d::kShutterLookup);
  std::string wrong;  // what a shader asks for and is not made
  const graph::PassesOf passes = [&](const scene::ShaderCall& call) {
    if (!brought.shaders || !wrong.empty()) return graph::ShaderPasses{};
    try {
      const auto all = brought.shaders->passes(call, settings.output_width, settings.output_height, description->view->frame_size[1]);
      return all ? graph::ShaderPasses{std::uint32_t(all->each.size()), all->sized} : graph::ShaderPasses{};
    } catch (const std::runtime_error& e) {
      wrong = e.what();
      return graph::ShaderPasses{};
    }
  };
  const bool effects = !description->effects.empty() && !roots.ids_alone;  // nor any frame filter
  // Of all the scenes for rays, so that they cut what stands together in the same way and share its structures.
  const auto mesh_bytes = [&](const ir::Hash& mesh) { return resources(mesh).size(); };
  const auto mesh_reach = [&](const ir::Hash& mesh) {
    const MeshSpreads::Spread of = spreads_->of(mesh, 0, resources);
    double out = 0;
    for (std::size_t k = 0; k < 3; ++k) out = std::max({out, std::fabs(of.lo[k]), std::fabs(of.hi[k])});
    return out;
  };
  std::vector<rays::Scenes> casters;  // of each node of the lamps' shares
  std::vector<shadows::CastScenes> scenes;
  std::optional<graph::NodeRef> copied;  // of the frame's copies, once the graph has their node
  const auto add_casters = [&](graph::GraphBuilder& b) -> const std::vector<shadows::CastScenes>& {
    if (scenes.empty())
      for (const rays::Scenes& s : casters) scenes.push_back(shadows::add_scenes(b, s)), scenes.back().copies = copied;
    return scenes;
  };
  // Of shares that clouds have had their part of, those before that: what else is made of them is made of those.
  std::vector<std::pair<graph::NodeRef, graph::NodeRef>> before_clouds;
  const auto unclouded = [&](std::vector<graph::NodeRef> of) {
    for (graph::NodeRef& n : of)
      if (const auto at = std::ranges::find(before_clouds, n, &std::pair<graph::NodeRef, graph::NodeRef>::first); at != before_clouds.end()) n = at->second;
    return of;
  };
  // A registry without a kind draws the lamps without their shadows and the light from all round with nothing in its way,
  // and the job says so (the daemon's tell_shadows).
  std::optional<sky::Lit> lit;
  std::optional<traced::Things> things;
  if (roots.sums && has_3d(*description)) {
    things = traced::Things::of(description, mesh_bytes);
    if (!things->seen) things.reset();
    else roots.traced = [&](graph::GraphBuilder& b, const std::vector<graph::Input>& formulas, const std::vector<graph::Input>& textures) {
      return traced::add_view(b, *description, *things, formulas, textures, {std::uint32_t(settings.output_width), std::uint32_t(settings.output_height)}, settings.view_transform, roots.sums);
    };
  }
  if (!roots.sums && description->around && registry_->kind(sky::kSkyLight)) {
    roots.lit = true;
    try {
      lit = sky::Lit::of(description, preset, mesh_bytes, mesh_reach);
    } catch (const std::invalid_argument& e) {
      return refuse(e.what());
    }
    roots.around = [&](graph::GraphBuilder& b, graph::NodeRef surfaces, std::uint32_t step, bool whole, float opacity, bool nearest,
                       const graph::TodayRoots::FirstView* first) { return lit->add(b, surfaces, step, whole, opacity, nearest, first, copied); };
    if (registry_->kind(sky::kSkyMirror))
      roots.mirrored = [&](graph::GraphBuilder& b, const std::vector<graph::Input>& formulas, graph::NodeRef surfaces, const std::vector<graph::Input>& shares, graph::NodeRef around,
                           const std::vector<graph::Input>& sent, const std::vector<graph::Input>& materials, const std::vector<graph::Input>& hidden, std::uint32_t step, std::uint32_t light, bool whole) {
        std::vector<std::array<std::optional<graph::NodeRef>, 2>> by_node;
        for (const shadows::CastScenes& s : add_casters(b)) by_node.push_back({s.opaque, s.translucent});
        return lit->mirror(b, formulas, surfaces, shares, around, sent, materials, hidden, step, light, whole, by_node);
      };
  }
  if (!roots.sums && description->scene3 && view3d::sends(*description->scene3) && registry_->kind(view3d::kSentGrid))
    roots.sent = [&](graph::GraphBuilder& b, std::uint32_t light) { return view3d::add_sent_grid(b, *description->scene3, light); };
  // Of a shutter's own two views each knows a draw from the others, and only those that kernels shade a copy from another.
  const bool copies = roots.two_views && description->scene3 && std::ranges::any_of(description->scene3->runs, [](const auto& p) { return p.run->copied; });
  const bool apple = preset.table.device_class == schema::DeviceClass::apple_tile;  // where engine.lit3d alone asks what lies in the air
  if (!roots.sums && registry_->kind(view3d::kLit) && description->scene3 && (shadows::shadowed(*description) || view3d::needs_lit(*description->scene3) || copies || (apple && view3d::asks_air(*description)))) {
    roots.lit = true;
    if (shadows::casts(*description) && registry_->kind(shadows::kLampSharesKind)) {
      rays::Casters::Choice choice;
      choice.bytes = mesh_bytes, choice.reach = mesh_reach;
      choice.between = two;  // each view asks at every moment; one of a step's own asks at that
      casters = shadows::scenes_of(description, std::uint32_t(scene::scene3_steps(*description)), choice);
      if (std::ranges::none_of(casters, [](const rays::Scenes& s) { return s.opaque || s.translucent; })) casters.clear();
    }
    const bool clouds = registry_->kind(shadows::kLampSharesClouds) && shadows::clouds_cast(*description) && !preset.group(view3d::many_lamps(*description->scene3) ? shadows::kManyLampsClouds : shadows::kLampSharesClouds).empty();
    if (!casters.empty() || clouds)
      roots.shares = [&, clouds](graph::GraphBuilder& b, graph::NodeRef surfaces, std::uint32_t step, bool whole, float opacity,
                                 const graph::TodayRoots::FirstView* first) {
        std::vector<graph::NodeRef> out;
        if (!casters.empty()) {
          const auto& in_way = add_casters(b);
          out = first ? shadows::add_shares_from_first(b, *description, surfaces, step, first->surfaces, unclouded(first->shares), first->step, in_way, opacity)
                      : shadows::add_shares(b, *description, surfaces, in_way, step, whole, opacity);
        }
        if (!clouds) return out;
        std::vector<graph::NodeRef> taken = shadows::add_clouds(b, *description, surfaces, out, step);
        for (std::size_t k = 0; k < out.size(); ++k) before_clouds.emplace_back(taken[k], out[k]);
        return taken;
      };
    if (!casters.empty() && registry_->kind(shadows::kLampChanges) && !view3d::many_lamps(*description->scene3))
      roots.changes = [&](graph::GraphBuilder& b, graph::NodeRef surfaces, std::uint32_t step, std::span<const graph::Input> shares) {
        std::vector<graph::NodeRef> of;
        for (const graph::Input& i : shares) of.push_back(i.node);
        return shadows::add_changes(b, *description, surfaces, unclouded(of), scenes, step);
      };
  }
  std::shared_ptr<const clear::Solids> solids;
  if (!roots.sums && !roots.ids_alone && registry_->kind(clear::kClear)) {
    try {
      solids = clear::Solids::of(description, resources, mesh_bytes);
    } catch (const std::invalid_argument& e) {
      return refuse(e.what());
    }
    if (solids) {
      roots.lit = true, roots.hides = solids->whole;
      roots.clear = [&](graph::GraphBuilder& b, const std::vector<graph::Input>& formulas, graph::NodeRef front, graph::NodeRef seen, const std::vector<graph::Input>& shares, const std::vector<graph::Input>& around,
                        const std::vector<graph::Input>& mirrored, const std::vector<graph::Input>& thrown, std::uint32_t step, std::uint32_t light, bool whole) { return solids->add(b, *description, formulas, front, seen, shares, around, mirrored, thrown, step, light, whole); };
      if (solids->throws)
        roots.thrown = [&](graph::GraphBuilder& b, const std::vector<graph::Input>& formulas, graph::NodeRef seen, std::uint32_t step, std::uint32_t light) { return solids->add_thrown(b, *description, formulas, seen, step, light); };
    }
  }
  const bool worn = description->scene3 && std::ranges::any_of(description->scene3->runs, [](const auto& p) { return p.run->shaded; });
  const bool painted = !scene::paint_calls(*description).empty();
  if (worn) {
    if (preset.group(view3d::kMaterialLit).empty())
      return refuse("a surface wears a shader of the package (ShaderMaterial), which is drawn on Vulkan alone so far, and there by a registry that has "
                    "the package's shaders (add_shaders)");
    // A body that a Cutter misses wears its inside's shader nowhere.
    if (!scene::material_calls(*description->scene3).empty()) roots.lit = true;
  }
  // Whether one that is worn states where its light is asked: so it is with the frame's lamps then, if they cast.
  const bool places = worn && brought.shaders && std::ranges::any_of(scene::material_calls(*description->scene3), [&](const auto& c) {
    const std::int64_t at = brought.shaders->find(*c);
    return at >= 0 && brought.shaders->shaders()[std::size_t(at)].place;
  });
  if (places)
    roots.placed = [&](graph::GraphBuilder& b, std::uint32_t step, bool whole) {
      graph::TodayRoots::Placed out;
      out.how = view3d::PlacesStated;
      const auto& s = *description->scene3;
      const bool shaded = !casters.empty() && view3d::nodes_hold(s);
      // Per-step views agree on the middle sample's geometry and lights. A wide pair
      // already integrates one shutter with its motion tables, not a set of sharp steps.
      const auto steps = scene::scene3_steps(*description);
      if (!whole && steps > 1) {
        step = std::uint32_t(steps / 2);
        out.how |= view3d::PlacesMiddle;
        out.once = shaded && steps <= 128;
        if (out.once) out.how |= view3d::PlacesOnce;
      }
      if (!shaded) return out;  // no shadow, or as the pixel has it
      const auto how = shadows::placed::how_of(*description, add_casters(b), step, whole);
      out.how |= view3d::PlacesInShadow | (how.moves ? view3d::PlacesMove : 0u) | (whole ? view3d::PlacesWhole : 0u);
      std::vector<graph::NodeRef> each;
      const auto named = [&](const std::optional<graph::NodeRef>& n) {
        if (!n) return view3d::kNoScene;
        const auto at = std::ranges::find(each, *n);
        if (at == each.end()) return each.push_back(*n), out.casts.push_back(graph::Input::of(*n)), std::uint32_t(each.size() - 1);
        return std::uint32_t(at - each.begin());
      };
      out.opaque = out.sheer = 0;
      // What casts lies by the lamps that a node of the pixels' shares takes, which are more where it takes many.
      const auto sets = view3d::share_nodes(s, view3d::many_lamps(s) ? 64 : view3d::kNodeLamps), nodes = view3d::share_nodes(s);
      for (std::size_t k = 0; k < nodes.size(); ++k) {
        const auto& of = scenes.at(std::size_t(std::ranges::find_if(sets, [&](const auto& set) { return std::ranges::contains(set, nodes[k][0]); }) - sets.begin()));
        out.opaque |= named(of.opaque) << 4 * k, out.sheer |= named(of.translucent) << 4 * k;
      }
      return out;
    };
  if (description->scene3 && !scene::space_calls(*description->scene3).empty() && preset.group(view3d::kSpace).empty())
    return refuse("a shader of the package draws in space (ShaderVolume), which this engine draws on Vulkan alone so far");
  if (painted && !outlines_) return refuse("a shape is painted by a shader of the package (ShaderPaint), which this preset does not draw");
  if (painted && !brought.shaders) return refuse("a shape is painted by a shader, and the package brought none");
  // What its shapes are read from: its own, and those of the views from other times that light it. For rays the first sample of
  // each, too.
  std::shared_ptr<const shapes::Residents> samples;
  if (description->scene3 && std::ranges::any_of(description->scene3->runs, [](const auto& p) { return p.run->sampled; })) {
    const bool asked = lit || solids || things || std::ranges::any_of(casters, [](const rays::Scenes& s) { return s.opaque || s.translucent; });
    if (const std::string why = shapes::refusal(*description, brought.blobs != nullptr); !why.empty()) return refuse("SHAPE_UNSUPPORTED: " + why);
    std::vector<const scene::Scene3*> scenes{description->scene3.get()};
    if (description->around)
      for (const scene::KeyView& k : description->around->keys) scenes.push_back(k.seen->scene3.get());
    try {
      samples = shapes::Residents::of(*store_, scenes, resources, brought.blobs, asked);
    } catch (const std::exception& e) {
      result->fault = !dynamic_cast<const std::invalid_argument*>(&e) && !dynamic_cast<const std::runtime_error*>(&e);
      return refuse(std::string("frame preparation failed: ") + e.what());
    }
  }
  regions::Producers data;
  const auto failed = [&](const std::exception& e) {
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
  };
  // The world's layers come first: what they leave, the flat ones may take.
  const std::uint64_t most = coverage2d::most_layer_bytes(store_->shared_limit());
  coverage2d::FrameReads kept;  // null: no step reads any
  world2d::WorldReads world;
  std::optional<graph::WorldInputs> in_world;
  std::vector<graph::LayeredStep> read;
  const bool on_planes = description->scene3 && std::ranges::any_of(description->scene3->cards, [](const scene::Card& c) { return c.layer.has_value(); });
  if ((layers_only || !description->world.empty()) && (!layers || preset.group(on_planes ? graph::kWorld2dPlanes : graph::kWorld2d).empty()))
    return refuse("LAYER_UNSUPPORTED: a layer stands in the world, which only the frame loop draws, with layers kept and without entity ids");
  if (!layers_only && on_planes)
    return refuse("LAYER_UNSUPPORTED: a layer lies on a plane beside things in 3D, which no pass draws yet");
  // How far a moving frame's two views reach past it is known before they are nodes. Those of a scene with a finish are nodes
  // in all its frames: its glow reads one. And those of a frame with lines, which are laid against what two such views show, and the one
  // view of a frame with copies, or with something transparent: engine.shutter alone draws no copies in its one view, and would leave a pale
  // rim where a solid thing goes by before what is transparent.
  const auto by_itself = [](const scene::Scene3& s) {
    return s.middle && std::ranges::any_of(s.runs, [](const auto& placed) { return std::ranges::any_of(placed.run->draws, [](const scene::Draw3& d) { return d.translucent || d.copied; }); });
  };
  const bool wide = two && (roots.lit || roots.wide[0] || brought.glows || view3d::has_lines(*description) || by_itself(*description->scene3));
  view3d::CardFrames pictures;
  std::vector<graph::Params> card_parts;
  std::vector<graph::Params> drawn;
  // The frame's 2D before its graph, where some of its blurred pictures are drawn by nodes of their own.
  std::shared_ptr<coverage2d::FrameData> coverage;
  std::vector<graph::BlurredNode> soft;
  const auto keep_with = [&](std::uint64_t room) {
    return coverage2d::KeepPictures{*store_, *pictures_, int(settings.output_width), int(settings.output_height), resources, room};
  };
  const auto open_coverage = [&](bool device) {
    const auto keep = keep_with(0);
    const std::uint64_t slot = preset.tuning("slot_bytes_limit").value_or(0);  // 0: no limit
    coverage = coverage2d::FrameData::open(description, outlines_, reuse_, paths_, soft_, &keep, kept.layers, world.world ? world.world->drawn : nullptr, device,
                                             slot ? slot : UINT64_MAX);
  };
  try {
    if (layers_only || !description->world.empty()) {
      world = world2d::read_world(*description, int(settings.output_width), int(settings.output_height), resources, layers, paths_, soft_, most);
      in_world = world2d::world_inputs(*world.world);
    }
    const std::uint64_t flat = layer_bytes_ ? layer_bytes_ : most;
    for (std::vector<ir::Hash> over; layers;) {
      kept = coverage2d::read_layers(*description, int(settings.output_width), int(settings.output_height), resources, layers, paths_, soft_,
                                     flat - std::min(flat, world.bytes), alone && !preset.group(coverage2d::kPartsKind).empty());
      // Layers that take too much together: the frame is described with the draws of the lowest in their place.
      const std::size_t before = over.size();
      for (const ir::Hash& h : kept.drawn)
        if (std::ranges::find(over, h) == over.end()) over.push_back(h);
      if (over.size() == before) break;
      ir::Diagnostics said;  // what it says was said of the first
      auto again = describe(said, over);
      if (!again || said.has_errors()) break;
      again = place_views(drawn_as(std::move(again)).description, settings.output_width, settings.output_height, on).frame;
      if (again->digest == description->digest) break;
      description = std::move(again);
    }
    if (painted) read = coverage2d::shaded_steps(*description, kept.layers.get(), kept.parts.get(), int(settings.output_width), int(settings.output_height), resources);
    else if (kept.layers) read = coverage2d::layered_steps(*kept.layers, kept.parts.get());
    const graph::Views views = wide ? graph::Views::Two : graph::views_of(*description, roots);  // its roots know that below
    // One view has its cards from their paths (Describer::at_two).
    const bool middle = description->scene3 && description->scene3->middle;
    if (roots.cards && !middle && !on_planes && layers_ && !roots.ids && !preset.group(coverage2d::kCardsKind).empty() && !roots.traced)
      pictures = view3d::card_frames(*description, settings.output_width, settings.output_height, resources, layers_->cells(), paths_, soft_, true, views, store_.get(),
                                       [&](const scene::Kernel& k, std::uint32_t step) { return brought.formulas ? exprnodes::about(*brought.formulas, k, step) : std::nullopt; });
    pictures.inputs(roots, card_parts, drawn);
    if (description->scene3) roots.cards_in_views = view3d::cards_in_views(*description->scene3, pictures.at(0));
    if (outlines_ && !preset.group(coverage2d::kSoftKind).empty() && (!description->overlay.empty() || world.world)) {
      open_coverage(true);
      if (coverage->soft()) soft = coverage2d::soft2d_nodes(*coverage->soft());
    }
  } catch (const std::exception& e) {
    return failed(e);
  }
  const std::uint32_t bits = roots.outputs.contains(graph::OutputKind::Surface10) ? 10 : 8;
  graph::FinishBy finish;
  if (roots.measured)
    finish = [](graph::GraphBuilder& b, graph::NodeRef light, const auto&, const std::optional<graph::Seen>& seen, auto) { return view3d::add_meter(b, light, seen); };
  // 3D light goes past white by itself where the screen does, and a finish that comes in later would begin its bend with a jump.
  else if (const bool past = description->above_white || (brought.finish && *output == ir::OutputTransform::Pq && has_3d(*description) && !layers_only); description->finish || past)
    finish = [&, past](graph::GraphBuilder& b, graph::NodeRef light, const std::function<graph::NodeRef(graph::NodeRef)>& effects,
                 const std::optional<graph::Seen>& seen, std::span<const graph::NodeRef> pictures) {
      return finished(b, *description, *output, bits, light, effects, seen, past, pictures, soft);
    };
  // Its shaders' pictures are asked for with its meshes, and after them what the tables of its copies hold.
  const auto reads_fields = [](const scene::FrameDescription& of) {
    return of.scene3 && std::ranges::any_of(of.scene3->runs, [](const auto& p) { return p.run->formula && std::ranges::any_of(p.run->draws, [](const auto& d) { return d.kernel.texture_count > 0; }); });
  };
  bool fields = reads_fields(*description);
  if (description->around)
    for (const scene::KeyView& k : description->around->keys) fields = fields || reads_fields(*k.seen);
  // Formulas may read stored fields where the package has no shader.
  static const auto kNoShaders = std::make_shared<const package::Package>();
  const auto shaders = brought.shaders || !fields ? brought.shaders : kNoShaders;
  const bool asks_shaders = worn || painted || fields || effects || (description->scene3 && !scene::space_calls(*description->scene3).empty());
  std::vector<loop::ResidentRequest> also;
  std::shared_ptr<rows::Residents> tables;
  std::size_t before_tables = 0, before_skins = 0;
  auto works = description->scene3 ? rows::works_of(*description->scene3) : std::vector<std::shared_ptr<const eval::RowWork>>{};
  if (description->around)  // and what the views from other times show (sky.h)
    for (const scene::KeyView& k : description->around->keys)
      for (const auto& w : rows::works_of(*k.seen->scene3))
        if (std::ranges::none_of(works, [&](const auto& x) { return x->hash == w->hash; })) works.push_back(w);
  try {
    if (asks_shaders && shaders) also = package::pictures(*description, *shaders, resources);
    for (const auto& r : also) before_tables += r.contents.size();
    if (!works.empty()) {
      tables = std::make_shared<rows::Residents>(works, description);
      also.insert(also.end(), tables->requests().begin(), tables->requests().end());
    }
    if (description->around) {  // what a cut leaves of a body at a view's time is a mesh that the frame itself need not have
      std::vector<ir::Hash> own, others;
      const auto faces = [](const scene::Scene3& in, std::vector<ir::Hash>& to) {
        if (!in.cutters.empty() && in.runs.back().run->draws[0].fleeting) to.insert(to.end(), in.runs.back().run->meshes.begin(), in.runs.back().run->meshes.end());
      };
      faces(*description->scene3, own);
      for (const scene::KeyView& k : description->around->keys) faces(*k.seen->scene3, others);
      std::ranges::sort(others);
      others.erase(std::ranges::unique(others).begin(), others.end());
      std::erase_if(others, [&](const ir::Hash& m) { return std::ranges::binary_search(own, m); });
      if (!others.empty()) also.push_back(view3d::mesh_request(std::move(others), resources));
    }
    if (auto skins = worn ? materials::skins_of(*description) : std::vector<ir::Hash>{}; !skins.empty()) {
      for (const auto& r : also) before_skins += r.contents.size();
      also.push_back(materials::skins_request(std::move(skins), resources));
    }
  } catch (const std::exception& e) {
    return failed(e);
  }
  std::size_t asked = 0;
  for (const auto& r : also) asked += r.contents.size();
  // A view whose edges are cleaned reads which triangles lie beside each.
  roots.edges = has_3d(*description) && (graph::views_of(*description, roots) == graph::Views::One || (description->scene3->middle && roots.lit)) && view3d::edge_contrast(preset, roots.lit) > 0;
  if (roots.edges) {
    auto more = view3d::edge_requests(*description->scene3, resources);
    also.insert(also.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
  }
  const auto view_of = [&] {
    if (!data.view) data.view = std::make_shared<const view3d::FrameData>(description, settings, resources, *store_, also, pictures, draw_sets_.get());
    return data.view;
  };
  if (wide) {
    try {
      data.shutter = std::make_shared<const view3d::ShutterData>(view_of(), true, description->finish && (description->finish->bloom > 0 || description->finish->halation > 0 || description->finish->glare > 0));
      roots.wide = {settings.output_width + 2 * data.shutter->margin, settings.output_height + 2 * data.shutter->margin}, roots.margin = data.shutter->margin;
    } catch (const std::exception& e) {
      return failed(e);
    }
  } else {
    roots.wide = {};
  }
  if (in_steps_ && !layers_only && roots_.two_views && !roots_.ids && graph::views_of(*description, roots) == graph::Views::Each && scene::moving_steps(*description) > 1) {
    std::string why = preset_->group(view3d::kShutter).empty() ? "this device or preset draws every step" : view3d::shutter_refuses(*description, settings.output_width, settings.output_height);
    if (why.empty() && scene::cutters_slide(*description)) why = "a cut goes through a solid, and leaves another face at each step";
    if (why.empty() && !graph::looked_up(*description, roots))
      why = "a shutter of " + std::to_string(scene::scene3_steps(*description)) + " steps under 2D of " + std::to_string(description->overlay.size()) + " is not looked up in two views";
    if (why.empty()) why = "this renderer lights no view for a whole shutter";
    in_steps_->add(why, scene::scene3_steps(*description), result->name);
  }
  if (in_steps_ && !description->not_one.empty() && graph::looked_up(*description, roots)) in_steps_->add(description->not_one, 0, result->name);
  // How far past the picture's edges its views reach: known where it was asked above, else the most.
  const std::uint32_t margin = data.shutter ? data.shutter->margin : scene::moving_steps(*description) > 1 ? view3d::most_margin(settings.output_height) : 0;
  const view3d::CrowdView hides{margin, 1};
  if (view3d::has_crowd(*description))
    roots.crowd = [&](graph::GraphBuilder& b, graph::NodeRef tiles, graph::NodeRef solids, bool parted) {
      view3d::CrowdShares shares;
      if (!casters.empty() && registry_->kind(shadows::kPlacedLight))
        shares = [&](graph::GraphBuilder& of, graph::NodeRef list) { return shadows::add_crowd_light(of, *description, list, add_casters(of), hides.step); };
      const view3d::CrowdNodes n = view3d::add_crowd(b, *description, settings.output_width, settings.output_height, hides, view3d::CrowdBehind{tiles, solids}, parted, shares, roots.sent);
      graph::TodayRoots::Crowd out{{graph::Input::of(n.list)}, {graph::Input::of(n.crowd)}, {}, {}};
      if (n.low) out.coarse.push_back(graph::Input::of(*n.low));
      if (n.cards) out.cards.push_back(graph::Input::of(*n.cards));
      return out;
    };
  roots.crowd_asks = [&](graph::GraphBuilder& b, graph::NodeRef tiles) { return view3d::add_crowd_asks(b, *description, hides, tiles); };
  roots.copies = [&](graph::GraphBuilder& b) {
    // Of opaque cards the small ones are the crowd's, which says which they are.
    const bool shared = std::ranges::any_of(description->scene3->runs, [](const auto& p) { return p.run->crowd && std::ranges::any_of(p.run->draws, [](const scene::Draw3& w) { return w.flat && !w.apart(); }); });
    return *(copied = view3d::add_copies(b, *description, settings.output_width, settings.output_height, margin, shared ? std::optional(view3d::add_crowd_list(b, *description, hides)) : std::nullopt));
  };
  const bool whole = view3d::has_lines(*description) && graph::views_of(*description, roots) == graph::Views::Two;  // no view has its lines then
  roots.lines = [&](graph::GraphBuilder& b) { return view3d::add_lines(b, *description, settings.output_width, settings.output_height, 0, whole); };
  roots.bodies = [&](graph::GraphBuilder& b, std::uint32_t step) { return view3d::add_bodies(b, *description, step); };
  roots.walk_of = [&](std::uint32_t body, std::uint32_t step) { return view3d::walk_of(*description, body, step); };
  try {
    auto built = graph::build_today(*description, *registry_, roots, read, card_parts, drawn, passes, in_world ? &*in_world : nullptr, finish, soft);
    if (!wrong.empty()) return refuse(wrong);
    if (const std::string why = plan_into(*result, std::move(built), *plans_, preset, *registry_); !why.empty()) return refuse(why);
    if (graph::has_record(*result->graph) && !reads_beside(*description, blur()))
      return refuse("it has a record to share its light by, and is named as one that has none");
  } catch (const std::invalid_argument& e) {
    return refuse(e.what());
  }

  data.parts = kept.parts;
  if (refused_) data.on_processor = std::make_shared<coverage2d::ProcessorFrame>(refused_);
  const auto& nodes = result->graph->nodes();
  // Of its own nodes: those of a view that it shows (of another context) were prepared with the view, whose scene may have what this
  // one has nothing of.
  const bool in_3d = std::ranges::any_of(
      nodes, [](const auto& n) { return n.context == 0 && (view3d::reads_view(n.kind->id) || traced::is_sum(n.kind->id)); });
  // An overlay that moves within the shutter is several to the processors, and one submission's passes to the GPU.
  const bool moving = std::ranges::any_of(description->overlay, [&](const auto& step) { return step->hash != description->overlay[0]->hash; });
  const auto light = in_3d && !moving ? coverage2d::LightSteps::Cpu : coverage2d::LightSteps::Gpu;
  try {
    // A frame's 3D and its shaders read one set, its overlay another, its kept layers a third, and the loop them all as one.
    std::shared_ptr<const loop::ResidentSet> first;
    if (in_3d) first = view_of()->residents();
    else if (asked) first = store_->request(also);
    if (tables) {
      tables->found(first, (data.view ? data.view->first_also() : 0) + before_tables);
      data.rows = std::make_shared<const rows::FrameData>(rows::FrameData{brought.rows, works, tables});
    }
    std::vector<coverage2d::LayerName> parts;  // of kept layers
    for (const auto& node : nodes) {
      if (node.context != 0) continue;
      // Empty until the node's own preparation: a section already published is never built
      // (N5's may still have the input of its front passes laid out, which says which member would draw it).
      if ((node.kind->id == "engine.overlay2d" || node.kind->id == coverage2d::kLayersKind) && !data.overlay && !data.coverage) {
        if (outlines_) {
          if (!coverage) open_coverage(false);
          const auto keep = keep_with(room_beside({first.get(), samples ? samples->set().get() : nullptr}, store_->limit() / beside));
          coverage->settle(light, &keep);
          data.coverage = std::move(coverage);
        } else {
          data.overlay = overlay2d::FrameData::make(*description);
        }
      }
      if (node.kind->id == coverage2d::kLayerKind) parts.push_back(coverage2d::layer_name(node.params));
      if (node.kind->id == coverage2d::kCardsKind && !data.drawn && data.drawn_steps.empty()) {
        if (world.world) data.drawn = world.world->planes.cards;
        else
          for (const auto& step : pictures.steps)
            if (step && step->drawn) data.drawn_steps.push_back(step->drawn);
      }
      if (node.kind->id == view3d::kLines) data.lines = view3d::ViewLines::of(*description, settings.output_width, settings.output_height, 0, whole);
      if (node.kind->id == view3d::kCrowdList) data.crowd = view3d::Crowd::of(data.view, hides);
      if (node.kind->id == view3d::kCopies) data.copies = view3d::Copies::of(data.view, margin, !node.inputs[1].empty());
      if (node.kind->id == graph::kWorld2d || node.kind->id == graph::kWorld2dPlanes) data.world = world.world;
      if (node.kind->id == graph::kExprSurface && !data.expressions)
        data.expressions = exprnodes::FrameData::make(*description, brought.formulas);
      if (node.kind->id == shapes::kKind && !data.shapes) data.shapes = shapes::FrameData::make(*description->scene3, samples);
      if (node.kind->id == view3d::kShutter) data.shutter = std::make_shared<const view3d::ShutterData>(data.view);
    }
    if (!parts.empty()) {
      auto all = pictures.contents();
      if (world.world) all.insert(all.end(), world.world->contents.begin(), world.world->contents.end());
      if (kept.layers) all.insert(all.end(), kept.layers->contents.begin(), kept.layers->contents.end());
      const std::shared_ptr<const coverage2d::LayerData> laid_out[] = {world.data, kept.data};
      const coverage2d::LayerResidents lie{*store_, room_beside({first.get(), data.coverage ? data.coverage->residents().get() : nullptr, samples ? samples->set().get() : nullptr}, store_->limit() / beside), parts};
      data.layers = coverage2d::LayerData::make(std::move(all), layers_, paths_, soft_, laid_out, &lie);
    }
    if (things || !casters.empty() || solids) {
      std::vector<std::shared_ptr<const rays::Casters>> all;
      if (things) all = things->all();
      for (const rays::Scenes& s : casters)
        for (const auto& c : s.all())
          if (std::ranges::find(all, c) == all.end()) all.push_back(c);
      if (solids) all.push_back(solids->seen);
      data.rays = std::make_shared<const rays::FrameData>(std::move(all), data.view->residents(), [&](std::uint32_t draw) {
        const auto& m = data.view->mesh(draw);
        return rays::FrameData::Mesh{m, m.place};
      });
    }
    data.clear = solids;
    if (lit) data.around = lit->around(data.view);
    if (asks_shaders)
      data.shaders = std::make_shared<const package::FrameData>(*description, shaders, first, data.view ? data.view->first_also() : 0, *store_,
                                                                std::array{std::uint32_t(settings.output_width), std::uint32_t(settings.output_height)});
    if (worn) data.materials = std::make_shared<const materials::FrameData>(data.view, data.shaders, before_skins);
    const std::array read_by{first, data.coverage ? data.coverage->residents() : nullptr, data.layers ? data.layers->residents() : nullptr, samples ? samples->set() : nullptr};
    result->residents = store_->join(read_by);
    if (lit) result->others = lit->contexts(*result->graph, data.view, resources, brought.formulas, data.rows, data.shaders, samples, *key_views_);
    // A held overlay folds with half the general fold's record per pixel. Without bounds a moving view folds whole.
    const auto bounds = data.view && bounds_ == ViewBounds::Swept ? view3d::footprint(data.view) : regions::Footprint{};
    result->contexts = {std::make_shared<const regions::FrameContext>(description, settings, std::move(resources),
                                                                     std::move(data), bounds, true)};
    if (!views.empty()) {
      std::vector<std::shared_ptr<const loop::ResidentSet>> all{result->residents};
      for (const auto& v : views) {
        const std::size_t first = result->contexts.size();
        for (const auto& c : v->contexts) {
          result->contexts.push_back(c->settings.shutter_steps == settings.shutter_steps ? c : through_shutter(c, settings));
        }
        for (const auto& n : nodes)  // by the hashes that a view's nodes have here, which say its size
          if (n.context >= first && n.context < result->contexts.size())
            if (const auto it = v->others.find(n.was); it != v->others.end()) result->others.emplace(n.hash, it->second);
        all.push_back(v->residents);
      }
      result->residents = store_->join(all);
    }
  } catch (const std::exception& e) {
    return failed(e);
  }
  return result;
}

}  // namespace palladion::render::source
