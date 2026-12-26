#include "palladion/render/source/package.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "palladion/eval/scene.h"
#include "palladion/graph/neighbours.h"
#include "palladion/graph/preset.h"
#include "palladion/ir/look.h"
#include "palladion/ir/output_transform.h"
#include "palladion/render/coverage2d/frame_parts.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/node.h"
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
#include "palladion/render/rays/rays.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shadows/placed.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/bodies.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lens.h"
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

namespace palladion::render::source {

// Whether a frame shows light that a look takes to the screen.
static bool shows_light(const scene::FrameDescription& d) {
  return d.scene3 && (d.scene3->lights_air() || std::ranges::any_of(d.scene3->runs, [](const auto& placed) { return placed.run->lit; }) ||
                      std::ranges::any_of(d.scene3->cards, [](const scene::Card& c) {
                        return c.domain == schema::RadiometricDomain::SceneReferred;
                      }));
}

static regions::ResourceFn resources_of(std::shared_ptr<const scene::OpenedScene> scene, std::shared_ptr<const ir::PictureSource> footage = nullptr) {
  return {[scene = std::move(scene)](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); }, std::move(footage)};
}

// The finish of a described frame, in its graph: `bits` of a sample of the outputs.
static graph::NodeRef finished(graph::GraphBuilder& b, const scene::FrameDescription& d, ir::OutputTransform output, std::uint32_t bits,
                               graph::NodeRef light, const std::function<graph::NodeRef(graph::NodeRef)>& effects,
                               const std::optional<graph::Seen>& seen) {
  loop::Finish f;
  std::optional<graph::NodeRef> fixed, source;
  if (d.finish) {
    const scene::Finish& s = *d.finish;
    f.exposure = s.exposure, f.bloom = s.bloom, f.bloom_from = s.bloom_from, f.halation = s.halation;
    f.contrast = s.contrast, f.pivot = s.contrast_around, f.saturation = s.saturation;
    f.shadows = s.tint_darks, f.lights = s.tint_lights, f.grain = s.grain;
    if (s.fixed && !s.fixed->draws.empty())
      fixed = b.add("engine.overlay2d", {graph::Value::of(s.fixed->hash), graph::Value::f32s(d.view->frame_size)}, {{}, {}});
    if (f.spreads()) {
      if (has_3d(d) && !seen) throw std::invalid_argument("FINISH_UNSUPPORTED: the glow of 3D that moves is drawn where engine.shutter.lookup is");
      source = seen ? view3d::add_glow_light(b, *seen, f, d.view->look) : loop::add_finish_source(b, light, f);
    }
  }
  return loop::add_finish(b, light, source, fixed, f, {loop::finish_seed(d.finish ? d.finish->time : 0), output, d.above_white, bits},
                          d.effects.empty() ? nullptr : effects);
}

Brought brought_by(const std::shared_ptr<const scene::OpenedScene>& scene) {
  if (!scene) throw std::invalid_argument("scene workers require an opened scene");
  std::vector<exprnodes::SurfaceKey> keys;
  for (auto& f : scene->formulas()) keys.push_back({f.kernel, std::move(f.outputs)});
  const auto asks = scene->row_asks();
  return {exprnodes::Package::open(resources_of(scene), std::move(keys)), package::Package::open(scene->container()),
          asks.empty() ? nullptr : rows::Package::open(asks), scene->has_world(), scene->may_finish(), scene->has_finish()};
}

Brought join(std::span<const Brought> all) {
  if (all.size() == 1) return all[0];
  std::vector<std::shared_ptr<const exprnodes::Package>> formulas;
  std::vector<std::shared_ptr<const package::Package>> shaders;
  std::vector<std::shared_ptr<const rows::Package>> tables;
  bool world = false;
  for (const Brought& b : all) {
    formulas.push_back(b.formulas), shaders.push_back(b.shaders);
    world = world || b.world;
    if (b.rows) tables.push_back(b.rows);
  }
  return {exprnodes::Package::join(formulas), package::Package::join(shaders), tables.empty() ? nullptr : rows::Package::join(tables), world, std::ranges::any_of(all, &Brought::finish), std::ranges::any_of(all, &Brought::glows)};
}

SceneWorkers::SceneWorkers(std::shared_ptr<const scene::OpenedScene> opened, Brought made, std::string named, Ahead ahead,
                           std::shared_ptr<const ir::PictureSource> videos)
    : scene(std::move(opened)), footage(std::move(videos)), name(!named.empty() || !scene ? std::move(named) : scene->container().package_hash.hex()),
      brought(made.formulas ? std::move(made) : brought_by(scene)), ahead_(std::move(ahead)) {}

bool keeps_layers(const graph::ResolvedPreset& preset) {
  return reads_layers(preset) && preset.group(coverage2d::kPartsKind) == coverage2d::kGroup;
}
bool reads_layers(const graph::ResolvedPreset& preset) {
  return preset.group("engine.overlay2d") == coverage2d::kGroup && preset.group(coverage2d::kLayerKind) == coverage2d::kGroup;
}

bool has_3d(const scene::FrameDescription& d) { return d.scene3 && d.scene3->shows(); }

bool reads_beside(const scene::FrameDescription& d, const Blur& blur) { return blur.beside && has_3d(d); }

Describer::Describer(std::shared_ptr<const scene::OpenedScene> scene, const scene::WorkerOptions& options)
    : scene_(std::move(scene)), worker_(scene_, options) {}

Blur blur_of(const graph::ResolvedPreset& preset, const graph::RegistrySnapshot& registry, bool only_3d, Kept kept, bool two_views) {
  const auto& settings = *preset.table.settings;
  Blur out{eval::Shutter::of(settings), only_3d, kept};
  out.beside = !preset.group(graph::kRecord).empty();
  out.cards = !preset.group(coverage2d::kCardsKind).empty();
  if (!two_views || preset.group(view3d::kShutter).empty()) return out;
  out.size = {settings.output_width, settings.output_height};
  out.lit = registry.kind(view3d::kShutterLookup) != nullptr;
  out.middle = preset.group(view3d::kShutter) == view3d::kOneView && (!out.lit || preset.group(view3d::kShutterLookup) == view3d::kOneViewGiven);
  return out;
}

// Whether a lit frame's light can be drawn from two moments: rays ask at every eighth of the shutter, and where a thing
// stands there the two tell; not what shape it has. A small surface that changes its shape is worked out at every step, then, and has
// as many structures for rays. A dense one shows its two shapes, each for half of the shutter: at every step, 3.8 million triangles
// are 48 of a frame's 66 ms, and some 6 GB.
constexpr std::uint64_t kDense = std::uint64_t(1) << 17;  // points of all that change, in a frame

static bool light_of_two(const scene::FrameDescription& d) {
  std::uint64_t changing = 0;
  for (const auto& placed : d.scene3->runs) {
    if (!placed.run->formula || placed.run->steps < 2) continue;
    for (const scene::Draw3& w : placed.run->draws)
      if (w.domain == schema::RadiometricDomain::SceneReferred && w.kind == scene::Draw3::Kind::Kernel && exprnodes::leaf_steps(w.kernel) > 1)
        changing += std::uint64_t(w.kernel.u_samples) * w.kernel.v_samples;
  }
  return !changing || changing >= kDense;
}

// Trial: PLD_LENS=radius,focus opens the lens of a camera that has none. Of a frame of many steps, each seen from a pinhole at a
// point of the lens of its own, so that their mean is the exact picture; the next frame described takes other points.
static std::shared_ptr<const scene::FrameDescription> trial_lens(std::shared_ptr<const scene::FrameDescription> d, bool each) {
  static const char* const lens = std::getenv("PLD_LENS");
  float radius = 0, focus = 0;
  if (!lens || !d || !d->view || d->view->steps.empty() || d->view->steps.front().projection != schema::Projection::Perspective || std::sscanf(lens, "%f,%f", &radius, &focus) != 2) return d;
  auto seen = std::make_shared<scene::View>(*d->view);
  if (each) {
    const std::size_t n = scene::scene3_steps(*d);
    const std::uint32_t mine = eval::trial_turn;
    if (seen->steps.size() == 1) seen->steps.resize(n, seen->steps.front());
    for (std::size_t k = 0; k < n; ++k) {
      scene::CameraStep& c = seen->steps[k];
      // The points of all turns together are an even set, and those of one lie all over the lens in no order of time.
      const double i = double((k * 37 % n) * 4096 + mine), r = std::sqrt(std::fmod(.5 + i * .7548776662466927, 1.)), a = 2 * std::numbers::pi * std::fmod(.5 + i * .5698402909980532, 1.);
      const double x = radius * r * std::cos(a), y = radius * r * std::sin(a), half = std::tan(double(c.vertical_fov) / 2);  // right and up
      // The matrix's rows are the camera's axes, by columns; the eye goes by (x, y) in the scene's units, so the view by as much of its own the other way.
      const double unit = std::sqrt(double(c.view_from_world[0]) * c.view_from_world[0] + double(c.view_from_world[4]) * c.view_from_world[4] + double(c.view_from_world[8]) * c.view_from_world[8]);
      c.view_from_world[12] -= float(x * unit), c.view_from_world[13] -= float(y * unit);
      c.shift[0] += float(x / (2 * half * focus)), c.shift[1] += float(y / (2 * half * focus));
      c.aperture = c.focus = 0;
    }
  } else if (seen->steps.front().aperture == 0) {
    for (scene::CameraStep& c : seen->steps) c.aperture = 2 * radius, c.focus = focus;
  }
  seen->hash = scene::view_hash(*seen);
  auto placed = std::make_shared<scene::FrameDescription>(*d);
  placed->view = std::move(seen);
  if (each && std::getenv("PLD_LINEAR")) placed->finish = nullptr, placed->overlay.clear();
  scene::seal(*placed);
  return placed;
}

std::shared_ptr<const scene::FrameDescription> Describer::at_two(std::int64_t frame, const Blur& blur, std::string& why) {
  const auto no = [&](std::string reason) { return why = std::move(reason), nullptr; };
  if (!blur.size[1] || blur.shutter.steps != scene::kMostMoments) return no("its shutter has another number of steps than a film's");
  if (scene_->shows_world(frame)) return no("it shows layers in the world");
  ir::Diagnostics later;  // what is wrong is said by the description at every step
  auto two = worker_.describe(frame, {2, blur.shutter.angle}, later, keeps(blur), blur.cards);
  if (!two || later.has_errors()) return nullptr;
  if (scene::cutters_slide(*two)) return no("what cuts a body moves while its shutter is open");  // each step has cut faces of its own
  bool pictures = (keeps(blur) || blur.cards) && two->scene3 && !two->scene3->cards.empty();  // among which the views are still two
  // Where a card is read as a picture its pixels ask it at every moment, and none of them through a lens that is open: drawn from its
  // paths it lies in the view's transparent layer, which the lens looks through.
  const bool lens = blur.middle && has_3d(*two) && view3d::lens_shows(*trial_lens(two, false)->view, blur.size[1]);
  if (pictures && lens) {
    two = worker_.describe(frame, {2, blur.shutter.angle}, later, false);
    pictures = false;
    if (!two || later.has_errors()) return nullptr;
  }
  if (two->scene3 && scene::light_steps(*two->scene3) != 1) {  // two views are lit as at one step, and one view by the light's mean
    if (!blur.middle || pictures) return no("its cards are read as pictures");
    if (scene::moving_steps(*two) == 1) {
      if ((!blur.still_too && !lens) || !has_3d(*two)) return no("nothing moves in it but its light");  // engine.view3d has it at every step, or the mean of all
      two = scene::under_mean_light(*two);
    }
  }
  const bool still = scene::scene3_steps(*two) == 1;
  if (std::string refused; !still && (scene::moving_steps(*two) != 2 || !(refused = view3d::shutter_refuses(*two, blur.size[0], blur.size[1])).empty())) return no(std::move(refused));
  if (!still && scene::comes_or_goes(*two->scene3)) return no("a thing comes or goes while its shutter is open");  // the two don't tell when
  // Where a row is between the two, no renderer works out yet; one view asks for its middle too.
  const bool copied = !still && std::ranges::any_of(two->scene3->runs, [](const auto& placed) { return placed.run->copied; });
  if (copied && !blur.middle) return nullptr;
  if (copied && shadows::casts(*two) && std::ranges::any_of(two->scene3->runs, [](const auto& placed) { return placed.run->copied && placed.run->casts; }))
    return no("its copies cast shadows and move, and one view has their places at three moments alone");
  if (!still && (two->around || shadows::shadowed(*two) || view3d::needs_lit(*two->scene3)) && !(blur.lit && light_of_two(*two)))
    return no("a small surface that the light's rays meet changes its shape");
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
  two = trial_lens(two, false);
  if (copied) {
    if (pictures) return no("its cards are read as pictures");
    const auto three = worker_.describe(frame, {3, blur.shutter.angle, true}, later, false);
    auto out = three && !later.has_errors() ? scene::with_middle(*two, three.get()) : nullptr;
    return out ? out : no("its copies are of other rows at one moment than at another");
  }
  if (pictures && !still) why = "its cards are read as pictures";
  if (!blur.middle || pictures || (still && !(has_3d(*two) && (blur.still_too || lens)))) return two;
  return still ? scene::middle_of_still(*two) : scene::with_middle(*two);
}

std::shared_ptr<const scene::FrameDescription> Describer::blurred(std::int64_t frame, const Blur& blur, ir::Diagnostics& diagnostics) {
  std::string why;
  auto out = at_two(frame, blur, why);
  if (!out) {
    static const bool parts = std::getenv("PLD_PARTS") != nullptr;  // trial
    if (parts) eval::trial_part = std::fmod(.5 + eval::trial_turn * .6180339887498949, 1.);
    out = worker_.describe(frame, blur.shutter, diagnostics, keeps(blur), blur.cards);
    eval::trial_part = -1;
    if (blur.shutter.steps >= 2 && !diagnostics.has_errors()) out = trial_lens(std::move(out), true);
  }
  // Without a shutter a frame is seen at one moment, and through an open lens as one view alone draws it.
  if (blur.middle && blur.shutter.steps == 1 && out && !diagnostics.has_errors() && has_3d(*out) && scene::scene3_steps(*out) == 1) {
    out = trial_lens(std::move(out), false);
    if (view3d::lens_shows(*out->view, blur.size[1])) return scene::middle_of_still(*out);
  }
  if (why.empty() || !blur.middle || !out || !has_3d(*out) || (scene::moving_steps(*out) == 1 && !view3d::lens_shows(*out->view, blur.size[1]))) return out;
  auto said = std::make_shared<scene::FrameDescription>(*out);
  said->not_one = std::move(why);
  return said;
}

std::shared_ptr<const scene::FrameDescription> Describer::describe(std::int64_t frame, const Blur& blur, ir::Diagnostics& diagnostics) {
  if (!blur.only_3d || scene_->shows_world(frame)) return blurred(frame, blur, diagnostics);
  // What lies in the 3D pass is read at the frame's start under any shutter, so both descriptions answer alike.
  if (!scene_->draws_3d()) return worker_.describe(frame, {}, diagnostics, keeps(blur), blur.cards);
  if (!flat_) {
    ir::Diagnostics later;  // what is wrong at a later step than the first is nothing to a frame that has the first alone
    auto out = blurred(frame, blur, later);
    if (out && has_3d(*out)) {
      for (const ir::Diagnostic& i : later.items()) diagnostics.add(*i.code, i.message);
      return out;
    }
  }
  auto out = worker_.describe(frame, {}, diagnostics, keeps(blur), blur.cards);
  flat_ = out && !has_3d(*out);
  if (!out || flat_) return out;
  return blurred(frame, blur, diagnostics);
}

std::shared_ptr<const scene::FrameDescription> SceneWorkers::describe(std::int64_t frame, const Blur& blur,
                                                                     ir::Diagnostics& diagnostics) {
  if (ahead_)
    if (auto made = ahead_(frame)) return made;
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
          std::make_shared<coverage2d::SoftStore>(), std::make_shared<coverage2d::LayerStore>(), std::make_shared<cuts::Faced>()};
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

// `runs` of [first, end), of a scene of `duration` frames, where a frame reads those beside it: equal only where those are too.
static std::vector<scene::OpenedScene::Run> runs_beside(std::span<const scene::OpenedScene::Run> runs, std::int64_t first, std::int64_t end,
                                                        std::int64_t duration) {
  const auto run_of = [&](std::int64_t frame) {
    return std::ranges::upper_bound(runs, frame, {}, &scene::OpenedScene::Run::first) - runs.begin();
  };
  const auto same = [&](std::int64_t frame) {  // as the one before
    if (run_of(frame) != run_of(frame - 1)) return false;
    return std::ranges::all_of(graph::kRecordOffsets, [&](std::int32_t o) {
      const auto at = [&](std::int64_t f) { return f + o >= 0 && f + o < duration ? f + o : f; };
      return run_of(at(frame)) == run_of(at(frame - 1));
    });
  };
  std::vector<scene::OpenedScene::Run> out;
  for (std::int64_t f = first; f < end; ++f)
    if (f > first && same(f)) ++out.back().length;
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
                            ? runs_beside(workers_->scene->runs(std::max<std::int64_t>(0, first - kReach), std::min(duration, last + kReach), shutter), first, last, duration)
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
  eval::trial_turn = pos;
  if (stream != 0 || pos >= runs_.size())
    return refused("no package frame at stream " + std::to_string(stream) + ", position " + std::to_string(pos));
  const std::int64_t frame = runs_[pos].first;
  if (!maker_.blur().beside) return own(frame);
  const auto it = kept(frame);
  if (!it->refusal.empty() || !graph::has_record(*it->graph)) return it;
  std::vector<std::shared_ptr<const loop::Described>> frames;
  for (const std::int32_t o : graph::kRecordOffsets) {
    const std::int64_t at = frame + o;
    frames.push_back(at >= 0 && at < workers_->scene->duration() ? kept(at) : nullptr);
    if (!frames.back() || frames.back()->refusal.empty()) continue;
    auto result = refused(it->name + " reads another: " + frames.back()->refusal);
    result->name = it->name, result->fault = frames.back()->fault;
    return result;
  }
  return maker_.beside(*it, frames);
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
      [&](ir::Diagnostics& diagnostics) {
        return workers_->describe(frame, maker_.blur(), diagnostics);
      },
      resources_of(workers_->scene, workers_->footage), workers_->brought, runs_.size() == 1);
  result->sizedAs = workers_->name;
  return result;
}

std::shared_ptr<loop::Described> FrameMaker::beside(const loop::Described& own,
                                                    std::span<const std::shared_ptr<const loop::Described>> frames) const {
  auto out = std::make_shared<loop::Described>(own);
  std::array<graph::Neighbour, graph::kRecordOffsets.size()> near;
  for (std::size_t k = 0; k < near.size(); ++k) near[k] = {graph::kRecordOffsets[k], frames[k] ? frames[k]->graph.get() : nullptr};
  const graph::ResolvedPreset& preset = own.preset ? *own.preset : *preset_;
  if (std::string why = plan_into(*out, graph::beside(*own.graph, *registry_, near), *plans_, preset, *registry_); !why.empty()) {
    out->refusal = out->name + ", with those beside it: " + why;
    return out;
  }
  std::vector<std::shared_ptr<const loop::ResidentSet>> residents{own.residents};
  auto& data = out->neighbours.emplace_back();
  for (std::size_t k = 0; k < near.size(); ++k) {
    if (std::ranges::none_of(out->graph->nodes(), [&](const graph::Node& n) { return n.frame == near[k].offset; })) continue;
    data.emplace(near[k].offset, frames[k]->contexts.at(0));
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
}

FrameMaker::FrameMaker(std::shared_ptr<const graph::RegistrySnapshot> registry,
                       std::shared_ptr<const graph::ResolvedPreset> preset, std::shared_ptr<loop::ResidentStore> store,
                       graph::TodayRoots roots, ViewBounds bounds, OverlayStores kept, std::shared_ptr<graph::PlanMemo> plans,
                       std::shared_ptr<const graph::ResolvedPreset> flat, Kept whose, std::shared_ptr<InSteps> in_steps)
    : registry_(std::move(registry)), preset_(std::move(preset)), flat_(std::move(flat)), store_(std::move(store)),
      roots_(std::move(roots)), bounds_(bounds), whose_(whose == Kept::All && preset_ && !keeps_layers(*preset_) ? Kept::Worlds : whose),
      in_steps_(std::move(in_steps)), plans_(plans ? std::move(plans) : std::make_shared<graph::PlanMemo>()),
      key_views_(std::make_shared<sky::KeptViews>()), draw_sets_(std::make_shared<view3d::DrawSets>()),
      cuts_(kept.cuts ? kept.cuts : std::make_shared<cuts::Faced>()) {
  if (!registry_ || !preset_ || !preset_->table.settings || !store_)
    throw std::invalid_argument("a frame is made with a registry, preset settings and a resident store");
  if (preset_->group("engine.overlay2d") == coverage2d::kGroup) {
    outlines_ = kept.outlines ? std::move(kept.outlines) : std::make_shared<coverage2d::OutlineStore>();
    paths_ = kept.paths ? std::move(kept.paths) : std::make_shared<coverage2d::bin::PathStore>();
    soft_ = kept.soft ? std::move(kept.soft) : std::make_shared<coverage2d::SoftStore>();
    reuse_ = std::make_shared<coverage2d::CpuReuse>();
    if (reads_layers(*preset_) && !roots_.ids)  // a kept picture has the ids of nothing in it
      layers_ = kept.layers ? std::move(kept.layers) : std::make_shared<coverage2d::LayerStore>();
    pictures_ = std::make_shared<coverage2d::PictureHistory>();
  }
}

std::shared_ptr<loop::Described> FrameMaker::make(
    std::string name, const std::function<std::shared_ptr<const scene::FrameDescription>(ir::Diagnostics&)>& describe,
    regions::ResourceFn resources, const Brought& brought, bool alone) const {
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
  auto description = describe(diagnostics);
  if (!description || diagnostics.has_errors()) {
    std::string why = "frame description failed";
    for (const auto& item : diagnostics.items()) why += "\n" + item.to_json();
    return refuse(why);
  }
  try {
    auto faced = cuts_->of(std::move(description), std::move(resources), preset_->table.settings->output_height,
                           [&](const scene::Kernel& k, std::size_t step) { return points_of(*brought.formulas, k, step); });
    description = std::move(faced.description), resources = std::move(faced.resources);
  } catch (const std::invalid_argument& e) {
    return refuse(e.what());
  }
  // Which entity is where depends on no light, so its passes are asked for none; and what stands in the world is the overlay's.
  if (roots_.ids_alone) description = scene::without_light(scene::laid_flat(std::move(description)));
  if (*output == ir::OutputTransform::Pq && shows_light(*description) &&
      !ir::shows_on_pq(ir::shown_by(preset_->table.settings->view_transform, description->view->look)))
    return no_output(std::string(ir::kNoPqSceneLight));
  if (flat_ && !has_3d(*description)) result->preset = flat_;
  const graph::ResolvedPreset& preset = result->preset ? *result->preset : *preset_;
  const auto& settings = *preset.table.settings;
  auto roots = roots_;
  // Two views don't tell what lies between them where a cut goes through a body (Describer::at_two).
  const bool by_two = view3d::shutter_draws(*description, settings.output_width, settings.output_height) && !scene::cutters_slide(*description);
  roots.two_views = roots.two_views && by_two && !preset_->group(view3d::kShutter).empty();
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
  std::vector<rays::Scenes> casters;  // of each node of the lamps' shares
  std::vector<shadows::CastScenes> scenes;
  std::optional<graph::NodeRef> copied;  // of the frame's copies, once the graph has their node
  const auto add_casters = [&](graph::GraphBuilder& b) -> const std::vector<shadows::CastScenes>& {
    if (scenes.empty())
      for (const rays::Scenes& s : casters) scenes.push_back(shadows::add_scenes(b, s)), scenes.back().copies = copied;
    return scenes;
  };
  // A registry without a kind draws the lamps without their shadows and the light from all round with nothing in its way,
  // and the job says so (the daemon's tell_shadows).
  std::optional<sky::Lit> lit;
  if (description->around && registry_->kind(sky::kSkyLight)) {
    roots.lit = true;
    try {
      lit = sky::Lit::of(description, preset, mesh_bytes);
    } catch (const std::invalid_argument& e) {
      return refuse(e.what());
    }
    roots.around = [&](graph::GraphBuilder& b, graph::NodeRef surfaces, std::uint32_t step, bool whole, float opacity, bool nearest,
                       const graph::TodayRoots::FirstView* first) { return lit->add(b, surfaces, step, whole, opacity, nearest, first, copied); };
  }
  // Of a shutter's own two views each knows a draw from the others, and only those that kernels shade a copy from another.
  const bool copies = roots.two_views && description->scene3 && std::ranges::any_of(description->scene3->runs, [](const auto& p) { return p.run->copied; });
  roots.lens = two && registry_->kind(view3d::kLens) && scene::scene3_steps(*description) == 3 && view3d::lens_shows(*description->view, settings.output_height);
  if (!roots.lens && !roots.ids_alone && has_3d(*description) && view3d::lens_shows(*description->view, settings.output_height))
    return refuse("LENS_UNAVAILABLE: the camera's lens is open, and what it shows is worked out of one view of the frame, which this frame has not: " +
                  (description->not_one.empty() ? std::string("the preset or the machine draws none") : description->not_one));
  static const bool given = std::getenv("PLD_GIVEN") != nullptr;  // trial: every frame's views by the nodes that light them
  if (registry_->kind(view3d::kLit) && description->scene3 && (given || roots.lens || shadows::shadowed(*description) || view3d::needs_lit(*description->scene3) || copies)) {
    roots.lit = true;
    static const bool behind = std::getenv("PLD_BEHIND") != nullptr;  // trial: with what lies behind the nearest surfaces
    if (behind) roots.behind = 0.f;
    if (roots.lens) roots.behind = view3d::lens_apart(*description->view, settings.output_height);
    if (shadows::casts(*description) && registry_->kind(shadows::kLampSharesKind)) {
      rays::Casters::Choice choice;
      choice.bytes = mesh_bytes;
      choice.between = two;  // each view asks at every moment; one of a step's own asks at that
      casters = shadows::scenes_of(description, std::uint32_t(scene::scene3_steps(*description)), choice);
      if (std::ranges::none_of(casters, [](const rays::Scenes& s) { return s.opaque || s.translucent; })) casters.clear();
    }
    if (!casters.empty())
      roots.shares = [&](graph::GraphBuilder& b, graph::NodeRef surfaces, std::uint32_t step, bool whole, float opacity,
                          const graph::TodayRoots::FirstView* first) {
        const auto& in_way = add_casters(b);
        if (first) return shadows::add_shares_from_first(b, *description, surfaces, step, first->surfaces, first->shares, first->step, in_way, opacity);
        return shadows::add_shares(b, *description, surfaces, in_way, step, whole, opacity);
      };
    if (!casters.empty() && registry_->kind(shadows::kLampChanges))
      roots.changes = [&](graph::GraphBuilder& b, graph::NodeRef surfaces, std::uint32_t step, std::span<const graph::Input> shares) {
        std::vector<graph::NodeRef> of;
        for (const graph::Input& i : shares) of.push_back(i.node);
        return shadows::add_changes(b, *description, surfaces, of, scenes, step);
      };
  }
  const bool worn = description->scene3 && std::ranges::any_of(description->scene3->runs, [](const auto& p) { return p.run->shaded; });
  const bool asks_shaders = worn || effects || (description->scene3 && !scene::space_calls(*description->scene3).empty());
  if (worn) {
    if (preset.group(view3d::kMaterialLit).empty())
      return refuse("a surface wears a shader of the package (ShaderMaterial), which this engine draws on Vulkan alone so far");
    roots.lit = true;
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
      if (!roots.shares) return out;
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
      for (std::size_t k = 0; k < scenes.size(); ++k) out.opaque |= named(scenes[k].opaque) << 4 * k, out.sheer |= named(scenes[k].translucent) << 4 * k;
      return out;
    };
  if (description->scene3 && !scene::space_calls(*description->scene3).empty() && preset.group(view3d::kSpace).empty())
    return refuse("a shader of the package draws in space (ShaderVolume), which this engine draws on Vulkan alone so far");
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
  if (!description->world.empty() && (!layers || preset.group(graph::kWorld2d).empty()))
    return refuse("LAYER_UNSUPPORTED: a layer stands in the world, which only the frame loop on Vulkan draws, with layers kept and without entity ids");
  // How far a moving frame's two views reach past it is known before they are nodes. Those of a scene with a finish are nodes
  // in all its frames: its glow reads one.
  const bool wide = two && (roots.lit || roots.wide[0] || brought.glows);
  std::shared_ptr<const view3d::CardPictures> pictures;
  std::vector<graph::Params> card_parts;
  std::optional<graph::Params> drawn;
  try {
    if (!description->world.empty()) {
      world = world2d::read_world(*description, int(settings.output_width), int(settings.output_height), resources, layers, paths_, soft_, most);
      in_world = world2d::world_inputs(*world.world);
    }
    if (layers) kept = coverage2d::read_layers(*description, int(settings.output_width), int(settings.output_height), resources, layers, paths_, soft_,
                                                 most - std::min(most, world.bytes), alone && !preset.group(coverage2d::kPartsKind).empty());
    if (kept.layers) read = coverage2d::layered_steps(*kept.layers, kept.parts.get());
    // What draws and lights its two views as nodes of their own takes cards from their paths alone.
    const graph::Views views = graph::views_of(*description, roots);
    if (roots.cards && layers_ && !roots.lit && !roots.ids && !preset.group(coverage2d::kCardsKind).empty() && views != graph::Views::Each &&
        !(views == graph::Views::Two && wide))
      pictures = view3d::card_pictures(*description, settings.output_width, settings.output_height, resources, layers_->cells(), paths_, soft_, true, views == graph::Views::Two, store_.get(),
                                       [&](const scene::Kernel& k, std::uint32_t step) { return brought.formulas ? exprnodes::about(*brought.formulas, k, step) : std::nullopt; });
    if (pictures) std::ranges::transform(pictures->layers.names, std::back_inserter(card_parts), coverage2d::layer_params);
    if (pictures && pictures->drawn) drawn = pictures->drawn->params();
  } catch (const std::exception& e) {
    return failed(e);
  }
  const std::uint32_t bits = roots.outputs.contains(graph::OutputKind::Surface10) ? 10 : 8;
  graph::FinishBy finish;
  if (roots.measured)
    finish = [](graph::GraphBuilder& b, graph::NodeRef light, const auto&, const std::optional<graph::Seen>& seen) { return view3d::add_meter(b, light, seen); };
  else if (description->finish || description->above_white)
    finish = [&](graph::GraphBuilder& b, graph::NodeRef light, const std::function<graph::NodeRef(graph::NodeRef)>& effects,
                 const std::optional<graph::Seen>& seen) {
      return finished(b, *description, *output, bits, light, effects, seen);
    };
  // Its shaders' pictures are asked for with its meshes, and after them what the tables of its copies hold.
  const auto& shaders = brought.shaders;
  std::vector<loop::ResidentRequest> also;
  std::shared_ptr<rows::Residents> tables;
  std::size_t before_tables = 0;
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
  } catch (const std::exception& e) {
    return failed(e);
  }
  std::size_t asked = 0;
  for (const auto& r : also) asked += r.contents.size();
  // A view whose edges are cleaned reads which triangles lie beside each.
  static const bool sampled = std::getenv("PLD_SAMPLED") != nullptr;  // trial: a lens's view without its edges by area
  roots.edges = !(sampled && roots.lens) && has_3d(*description) && (graph::views_of(*description, roots) == graph::Views::One || (description->scene3->middle && roots.lit)) && view3d::edge_contrast(preset, roots.lit) > 0;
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
      data.shutter = std::make_shared<const view3d::ShutterData>(view_of(), true, description->finish && (description->finish->bloom > 0 || description->finish->halation > 0),
                                                                 roots.lens ? std::uint32_t(std::ceil(view3d::lens_reach(*description->view, settings.output_height))) : 0);
      roots.wide = {settings.output_width + 2 * data.shutter->margin, settings.output_height + 2 * data.shutter->margin};
    } catch (const std::exception& e) {
      return failed(e);
    }
  } else {
    roots.wide = {};
  }
  if (in_steps_ && roots_.two_views && !roots_.ids && graph::views_of(*description, roots) == graph::Views::Each && scene::moving_steps(*description) > 1) {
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
  roots.copies = [&](graph::GraphBuilder& b) {
    return *(copied = view3d::add_copies(b, *description, settings.output_width, settings.output_height, margin));
  };
  roots.bodies = [&](graph::GraphBuilder& b, std::uint32_t step) { return view3d::add_bodies(b, *description, step); };
  roots.walk_of = [&](std::uint32_t body, std::uint32_t step) { return view3d::walk_of(*description, body, step); };
  try {
    auto built = graph::build_today(*description, *registry_, roots, read, card_parts, drawn ? &*drawn : nullptr, passes, in_world ? &*in_world : nullptr, finish);
    if (!wrong.empty()) return refuse(wrong);
    if (const std::string why = plan_into(*result, std::move(built), *plans_, preset, *registry_); !why.empty()) return refuse(why);
    if (graph::has_record(*result->graph) && !reads_beside(*description, blur()))
      return refuse("it has a record to share its light by, and is named as one that has none");
  } catch (const std::invalid_argument& e) {
    return refuse(e.what());
  }

  data.parts = kept.parts;
  const auto& nodes = result->graph->nodes();
  const bool in_3d = std::ranges::any_of(
      nodes, [](const auto& n) { return view3d::reads_view(n.kind->id); });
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
      // Empty until the node's own preparation: a section already published is never built
      // (N5's may still have the input of its front passes laid out, which says which member would draw it).
      if ((node.kind->id == "engine.overlay2d" || node.kind->id == coverage2d::kLayersKind) && !data.overlay && !data.coverage) {
        if (outlines_) {
          const coverage2d::KeepPictures keep{*store_, *pictures_, int(settings.output_width), int(settings.output_height), resources,
                                              room_beside({first.get()}, store_->limit())};
          data.coverage = coverage2d::FrameData::make(description, outlines_, reuse_, paths_, light, soft_, &keep, kept.layers,
                                                       world.world ? world.world->drawn : nullptr);
        } else {
          data.overlay = overlay2d::FrameData::make(*description);
        }
      }
      if (node.kind->id == coverage2d::kLayerKind) parts.push_back(coverage2d::layer_name(node.params));
      if (node.kind->id == coverage2d::kCardsKind) data.drawn = pictures->drawn;
      if (node.kind->id == view3d::kCopies) data.copies = view3d::Copies::of(data.view, margin);
      if (node.kind->id == graph::kWorld2d) data.world = world.world;
      if (node.kind->id == graph::kExprSurface && !data.expressions)
        data.expressions = exprnodes::FrameData::make(*description, brought.formulas);
      if (node.kind->id == view3d::kShutter) data.shutter = std::make_shared<const view3d::ShutterData>(data.view);
    }
    if (!parts.empty()) {
      std::vector<std::shared_ptr<const scene::PictureContent>> all;
      if (pictures) all = pictures->contents;
      if (world.world) all.insert(all.end(), world.world->contents.begin(), world.world->contents.end());
      if (kept.layers) all.insert(all.end(), kept.layers->contents.begin(), kept.layers->contents.end());
      const std::shared_ptr<const coverage2d::LayerData> laid_out[] = {world.data, kept.data};
      const coverage2d::LayerResidents lie{*store_, room_beside({first.get(), data.coverage ? data.coverage->residents().get() : nullptr}, store_->limit()), parts};
      data.layers = coverage2d::LayerData::make(std::move(all), layers_, paths_, soft_, laid_out, &lie);
    }
    if (!casters.empty()) {
      std::vector<std::shared_ptr<const rays::Casters>> all;
      for (const rays::Scenes& s : casters)
        for (const auto& c : s.all())
          if (std::ranges::find(all, c) == all.end()) all.push_back(c);
      data.rays = std::make_shared<const rays::FrameData>(std::move(all), data.view->residents(), [&](std::uint32_t draw) {
        const auto& m = data.view->mesh(draw);
        return rays::FrameData::Mesh{m, m.place};
      });
    }
    if (asks_shaders)
      data.shaders = std::make_shared<const package::FrameData>(*description, shaders, first, data.view ? data.view->first_also() : 0, *store_,
                                                                std::array{std::uint32_t(settings.output_width), std::uint32_t(settings.output_height)});
    if (worn) data.materials = std::make_shared<const materials::FrameData>(data.view, data.shaders);
    const std::array read_by{first, data.coverage ? data.coverage->residents() : nullptr, data.layers ? data.layers->residents() : nullptr};
    result->residents = store_->join(read_by);
    if (lit) result->others = lit->contexts(*result->graph, data.view, resources, brought.formulas, data.rows, *key_views_);
    // A held overlay folds with half the general fold's record per pixel. Without bounds a moving view folds whole.
    const auto bounds = data.view && bounds_ == ViewBounds::Swept ? view3d::footprint(data.view) : regions::Footprint{};
    result->contexts = {std::make_shared<const regions::FrameContext>(description, settings, std::move(resources),
                                                                     std::move(data), bounds, true)};
  } catch (const std::exception& e) {
    return failed(e);
  }
  return result;
}

}  // namespace palladion::render::source
