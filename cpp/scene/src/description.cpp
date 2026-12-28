#include "palladion/scene/description.h"

#include <set>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <numeric>
#include <string>
#include <utility>

#include "palladion/eval/shaders.h"
#include "palladion/eval/tables.h"
#include "palladion/ir/snapshot.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/hashes.h"
#include "path_hasher.h"
#include "palladion/scene/rest.h"

namespace palladion::scene {

std::shared_ptr<const Path32> make_path32(const std::vector<std::uint8_t>& verbs, const std::vector<Vec2>& points,
                                          const std::vector<float>& widths) {
  auto p = std::make_shared<Path32>();
  p->verbs.assign(verbs.begin(), verbs.end());
  p->points.assign(points.begin(), points.end());
  p->widths.assign(widths.begin(), widths.end());
  p->hash = path32_hash(p->verbs, p->points, nullptr, p->widths);
  return p;
}

Path32* place_path32(FrameBlock& block, const schema::InlinePathT& path) {
  static_assert(sizeof(schema::Vec2f) == sizeof(Vec2));
  // Never destroyed: its arrays are the block's, and it owns nothing else.
  Path32* p = new (block.array<Path32>(1))
      Path32{BlockArray<std::uint8_t>(path.verbs.begin(), path.verbs.end(), BlockAllocator<std::uint8_t>(&block)),
             BlockArray<Vec2>(path.points.size(), BlockAllocator<Vec2>(&block)), {},
             BlockArray<float>(path.widths.begin(), path.widths.end(), BlockAllocator<float>(&block))};
  if (!path.points.empty()) std::memcpy(p->points.data(), path.points.data(), path.points.size() * sizeof(Vec2));
  return p;
}

std::shared_ptr<const StopList> make_stop_list(std::vector<GradientStop> stops, schema::Interpolation interpolation,
                                               bool premultiplied) {
  auto l = std::make_shared<StopList>();
  l->stops = std::move(stops);
  l->interpolation = interpolation;
  l->premultiplied = premultiplied;
  l->hash = stop_list_hash(*l);
  return l;
}

const Hash& sky_box() {
  static const Hash name = list_root("palladion.scene.sky_box.v1", 0, {});
  return name;
}

std::shared_ptr<const Run3> make_run3(BlockArray<Draw3> draws, BlockArray<Hash> leaves, FrameBlock* block, std::uint64_t serial) {
  Run3 r;
  r.serial = serial;
  r.draws = std::move(draws);
  if (leaves.empty()) {
    detail::PathHasher hasher;
    leaves.resize(r.draws.size());
    for (std::size_t k = 0; k < leaves.size(); ++k) hasher.add(r.draws[k], &leaves[k]);
    hasher.finish();
  }
  r.leaves.leaves = std::move(leaves);
  if (serial) make_pieces(r.leaves);
  const auto largest = [&](double x) { r.reach = std::isfinite(x) ? std::max(r.reach, std::fabs(x)) : HUGE_VAL; };
  for (const Draw3& d : r.draws) {
    r.opaque += !d.translucent;
    r.places = std::max(r.places, std::uint32_t(d.model.size()));
    if (d.shader) r.steps = std::max(r.steps, std::uint32_t(d.shader->moments()));
    if (d.cut_shader) r.steps = std::max(r.steps, std::uint32_t(d.cut_shader->moments()));
    const bool scene = d.domain == schema::RadiometricDomain::SceneReferred || shows_sky(d);
    r.casts |= d.casts_shadows, r.lit |= scene, r.display |= !scene, r.coloured |= d.color_by.has_value(), r.shaded |= d.shader || d.cut_shader, r.clear |= d.clear.has_value();
    r.layers |= d.layers != nullptr;
    r.images |= !d.maps.empty() || !d.marks.empty() || d.layers || d.lines || d.vertex_colors || (d.color_by && (d.color_by->scale || d.color_by->value > schema::SurfaceValue::Z));
    r.cut |= !d.cut_by.empty();
    for (const DrawMark& m : d.marks) r.places = std::max(r.places, std::uint32_t(m.into.size()));
    if (d.copied) r.copied = true, r.places = std::max({r.places, std::uint32_t(d.copied->below.size()), d.copied->places->steps});
    if (d.kind == Draw3::Kind::Shape) {
      r.sampled = true, r.places = std::max(r.places, shape_steps(*d.shape));
    } else if (d.kind == Draw3::Kind::Kernel) {
      r.formula = true;
      r.places = std::max(r.places, leaf_steps(d.kernel));
    } else if (r.meshes.empty() || r.meshes.back() != d.mesh) {
      r.meshes.push_back(d.mesh);
    }
    for (const Pose& p : d.model) {
      // One not finite makes the sum so, but for two infinities, which make it a NaN.
      if (!std::isfinite(std::accumulate(p.turn.begin(), p.turn.end(), 0.0))) r.reach = HUGE_VAL;
      for (const double x : p.at) largest(x);
    }
  }
  r.steps = std::max(r.steps, r.places);
  std::sort(r.meshes.begin(), r.meshes.end());
  r.meshes.erase(std::unique(r.meshes.begin(), r.meshes.end()), r.meshes.end());
  r.hash = run3_hash(r.leaves.leaves);
  if (block) return block->make(std::move(r));
  return std::make_shared<const Run3>(std::move(r));
}

float clear_takes(const Draw3& d) {
  if (!d.clear) return 0;
  const float n = d.clear->ior, once = (n - 1) * (n - 1) / ((n + 1) * (n + 1)), less = std::min(n - 1, .3f);
  // Fresnel's over a cosine: by Schlick within .01 up to a diamond, and near air's index, where his rule leaves a twentieth, as little as it is.
  const float even = once + (1 - once) * .0481f * less * (5.4f - 7 * less);
  const auto& c = d.material.base_color;
  // By the colour that it lets through best: what lies under it is mostly seen through it too, which takes the others.
  const float keeps = std::clamp(std::max({c[0], c[1], c[2]}), 0.f, 1.f);
  if (d.clear->thin) return c[3] * (1 - (1 - even) / (1 + even) * keeps);  // both of its faces
  return c[3] * (1 - (1 - even) * std::sqrt(keeps));
}

const Draw3& Scene3::draw(std::uint32_t number) const {
  const auto after = std::upper_bound(runs.begin(), runs.end(), number, [](std::uint32_t n, const Placed& p) { return n < p.first; });
  const Placed& p = *std::prev(after);
  return p.run->draws[number - p.first];
}

void seal(ShaderCall& c) { c.hash = shader_call_hash(c); }
void seal(FrameDescription& d) {
  std::vector<Hash> steps;
  for (const auto& s : d.overlay) steps.push_back(s->hash);
  d.digest = sections_digest(d.view->hash, d.scene3->hash, steps, nullptr, d.view->look, d.effects, d.world, d.finish.get(), d.above_white);
  if (d.around) d.digest = digest_with(d.digest, *d.around);
}

std::shared_ptr<const OverlayStep> make_overlay_step(std::vector<const Draw2*> draws,
                                                     std::vector<std::shared_ptr<const void>> blocks,
                                                     std::optional<OverlayHeader> header) {
  auto order = std::make_shared<const std::vector<const Draw2*>>(std::move(draws));
  const std::span<const Draw2* const> listed = *order;
  blocks.push_back(std::move(order));
  return make_overlay_step(listed, std::move(blocks), header, overlay_list_hash(listed));
}

std::shared_ptr<const OverlayStep> make_overlay_step(std::span<const Draw2* const> draws,
                                                     std::vector<std::shared_ptr<const void>> blocks,
                                                     std::optional<OverlayHeader> header, const Hash& list) {
  auto s = std::make_shared<OverlayStep>();
  s->header = header;
  s->draws = draws;
  s->blocks = std::move(blocks);
  s->list = list;
  s->hash = overlay_step_hash(s->header, s->list);
  return s;
}

std::shared_ptr<const OverlayStep> own_overlay_step(std::vector<Draw2> draws, std::vector<DrawGroup> groups,
                                                    std::optional<OverlayHeader> header) {
  auto block = std::make_shared<std::vector<Draw2>>(std::move(draws));
  std::vector<const Draw2*> order;
  order.reserve(block->size());
  for (const Draw2& d : *block) order.push_back(&d);
  auto step = make_overlay_step(std::move(order), {std::shared_ptr<const void>(std::move(block))}, header);
  return groups.empty() ? step : with_groups(std::move(step), std::move(groups));
}

bool may_mirror(const Scene3& s, bool shaders, bool metals) {
  // What is alone has only itself to mirror, which shows on a metal; a graph's surface or a solid by itself pays for no rays.
  std::uint32_t things = 0;
  s.each_draw([&](std::uint32_t, const Draw3& d) { things += d.copied ? 2 : 1; });
  bool some = false;
  s.each_draw([&](std::uint32_t, const Draw3& d) {
    if (some || d.domain != schema::RadiometricDomain::SceneReferred || d.translucent || answers_light(d)) return;
    if (d.shader) {
      some = shaders;
      return;
    }
    const auto& m = d.material;
    if (m.metalness == 0 && d.maps.empty() && (things == 1 || metals)) return;
    // A map's own words, or a row's, are known on the GPU alone.
    some = m.roughness * m.roughness < (m.metalness > 0 ? kWideMirror : kWideMirrorPlain) ||
           std::ranges::any_of(d.maps, [](const SurfaceMap& map) { return map.kind == schema::SurfaceMapKind::MetalRoughness; }) ||
           (d.copied && d.copied->looks && (d.copied->own[1] != eval::kNone || d.copied->own[2] != eval::kNone));
  });
  return some;
}

std::shared_ptr<const OverlayStep> take_over_finish(std::vector<std::shared_ptr<const OverlayStep>>& steps,
                                                    const std::function<bool(std::uint32_t)>& fixed,
                                                    std::shared_ptr<const OverlayStep>* earlier) {
  std::shared_ptr<const OverlayStep> over, first;
  const std::size_t middle = steps.size() / 2;
  bool taken = false;
  for (std::size_t k = 0; k < steps.size(); ++k) {
    const std::shared_ptr<const OverlayStep> whole = steps[k];
    const std::size_t count = whole->draws.size();
    const std::size_t from = eval::over_finish(count, [&](std::size_t i) { return fixed(whole->draws[i]->entity); }, [&](const auto& group) {
      for (const DrawGroup& g : whole->groups) group(g.first, g.last);
    });
    if (from == count) continue;
    taken = true;
    const auto part = [&](std::size_t first, std::size_t last, bool on_top) {
      std::vector<const Draw2*> draws(whole->draws.begin() + std::ptrdiff_t(first), whole->draws.begin() + std::ptrdiff_t(last));
      std::vector<std::shared_ptr<const void>> held{whole};
      if (on_top)  // over the finish nothing is above white
        for (const Draw2*& d : draws)
          if (d->brightness > 1) {
            auto dimmed = std::make_shared<Draw2>(*d);
            dimmed->brightness = 1;
            held.push_back(dimmed), d = dimmed.get();
          }
      std::vector<DrawGroup> groups;
      for (DrawGroup g : whole->groups)
        if (g.first >= first && g.last <= last && g.first < g.last) {
          g.first -= std::uint32_t(first), g.last -= std::uint32_t(first);
          if (g.mask != MaskKind::None) g.mask_first -= std::uint32_t(first);
          groups.push_back(g);
        }
      const bool in_view = std::ranges::any_of(draws, [](const Draw2* d) { return d->place == Place::InView; });
      auto step = make_overlay_step(std::move(draws), std::move(held), in_view ? whole->header : std::nullopt);
      return groups.empty() ? step : with_groups(std::move(step), std::move(groups));
    };
    steps[k] = part(0, from, false);
    if (k == middle) over = part(from, count, true);
    else if (earlier && steps.size() == 2) first = part(from, count, true);
  }
  if (earlier && first && over && first->hash != over->hash) *earlier = std::move(first);
  if (taken && std::ranges::all_of(steps, [&](const auto& s) { return s->hash == steps[0]->hash; })) steps.resize(1);
  return over;
}

SeenLayer make_seen_layer(SeenLayer l) {
  l.hash = seen_layer_hash(l);
  return l;
}

std::shared_ptr<const CardContent> make_card_content(std::vector<Draw2> draws, std::vector<DrawGroup> groups) {
  auto c = std::make_shared<CardContent>();
  c->draws = std::move(draws);
  c->groups = std::move(groups);
  c->hash = card_content_hash(c->draws, c->groups);
  return c;
}

namespace {
Hash step_hash(const OverlayStep& s) { return overlay_step_hash(s.header, s.list, nullptr, s.base, s.groups, s.over_scene, s.above); }

// `step` but for what `change` does to it, its order shared and not copied.
std::shared_ptr<const OverlayStep> changed(std::shared_ptr<const OverlayStep> step, auto&& change) {
  auto s = std::make_shared<OverlayStep>();
  s->header = step->header;
  s->base = step->base;
  s->over_scene = step->over_scene, s->above = step->above;
  s->groups = step->groups;
  s->draws = step->draws;
  s->list = step->list;
  change(*s);
  s->hash = step_hash(*s);
  s->blocks.push_back(std::move(step));
  return s;
}
bool has_scene(const FrameDescription& d) { return d.scene3 && d.scene3->shows(); }
bool shows_blurs(const OverlayStep& s) {
  return std::ranges::any_of(s.draws, [](const Draw2* d) { return d && d->picture && d->picture->soft; });
}
}  // namespace

std::shared_ptr<const OverlayStep> with_header(std::shared_ptr<const OverlayStep> step,
                                               std::optional<OverlayHeader> header) {
  return changed(std::move(step), [&](OverlayStep& s) { s.header = header; });
}
std::shared_ptr<const OverlayStep> with_base(std::shared_ptr<const OverlayStep> step, const Vec3& base) {
  return changed(std::move(step), [&](OverlayStep& s) { s.base = base; });
}
std::shared_ptr<const OverlayStep> with_groups(std::shared_ptr<const OverlayStep> step, std::vector<DrawGroup> groups) {
  return changed(std::move(step), [&](OverlayStep& s) { s.groups = std::move(groups); });
}
std::shared_ptr<const OverlayStep> with_over_scene(std::shared_ptr<const OverlayStep> step) {
  return changed(std::move(step), [&](OverlayStep& s) { s.over_scene = true; });
}
void mark_over_scene(FrameDescription& d) {
  if (!has_scene(d)) return;
  for (auto& s : d.overlay)
    if (s && !s->over_scene && shows_blurs(*s)) s = with_over_scene(std::move(s));
}

std::shared_ptr<const OverlayStep> with_above(std::shared_ptr<const OverlayStep> step) {
  return changed(std::move(step), [&](OverlayStep& s) { s.above = true; });
}
void mark_above(FrameDescription& d) {
  if (!d.overlay_above) return;
  for (auto& s : d.overlay)
    if (s && !s->above) s = with_above(std::move(s));
}

std::vector<Section> sections(const FrameDescription& d) {
  std::vector<Section> out;
  out.push_back({SectionKind::View, d.view ? d.view->hash : Hash{}});
  out.push_back({SectionKind::Scene3, d.scene3 ? d.scene3->hash : Hash{}});
  if (d.scene3)
    for (const Card& c : d.scene3->cards) out.push_back({SectionKind::CardContent, c.content ? c.content->hash : Hash{}});
  for (const SeenLayer& l : d.world) out.push_back({SectionKind::World, l.hash});
  for (const auto& s : d.overlay) out.push_back({SectionKind::Overlay, s ? s->hash : Hash{}});
  return out;
}

bool says_numbers(schema::SurfaceMapKind k) {
  using K = schema::SurfaceMapKind;
  return k != K::Color && k != K::Emission && k != K::Sheen;
}
static void each_texture(const ShaderCall& c, const std::function<void(const ShaderCall::Texture&)>& take) {
  for (const ShaderCall::Texture& t : c.textures) {
    take(t);
    if (t.maker()) each_texture(*t.maker(), take);
  }
}
static void each_texture(const Scene3& s, const std::function<void(const ShaderCall::Texture&)>& take) {
  for (const auto& all : {material_calls(s), space_calls(s)})
    for (const auto& c : all) each_texture(*c, take);
  for (const FrameTexture& t : kernel_fields(s))
    if (t.maker()) each_texture(*t.maker(), take);
}
void each_texture(const FrameDescription& d, const std::function<void(const ShaderCall::Texture&)>& take) {
  if (d.scene3) each_texture(*d.scene3, take);
  for (const auto& c : paint_calls(d)) each_texture(*c, take);
  for (const auto& c : d.effects) each_texture(*c, take);
}
bool shows_views(const Scene3& s) {
  for (const Scene3::Placed& p : s.runs)
    for (const Draw3& d : p.run->draws)
      if (std::ranges::any_of(d.maps, [](const SurfaceMap& m) { return m.view != nullptr; })) return true;
  bool any = false;
  each_texture(s, [&](const ShaderCall::Texture& t) { any = any || t.view; });
  return any;
}
std::uint32_t map_of(const FrameDescription& d, const SurfaceMap& m) { return map_of(d, m.image, says_numbers(m.kind)); }
std::uint32_t map_of(const FrameDescription& d, const Hash& image, bool numbers) {
  const auto at = std::ranges::find_if(d.maps, [&](const ViewMap& v) { return v.image == image && v.numbers == numbers; });
  if (at == d.maps.end()) throw std::invalid_argument("a surface or a shader shows a view that nobody has placed (render/source/views.h)");
  return std::uint32_t(at - d.maps.begin());
}

bool lit(const Scene3& s) { return !s.lamps.empty() || !s.sky.dark() || !s.fill.dark() || !s.sent.places.empty() || s.picture; }

std::uint32_t forms_of(const Shape& s) { return s.forms ? s.forms->count : 1; }
std::uint32_t shape_steps(const Shape& s) { return std::max({std::uint32_t(s.at.size()), bent(s) ? leaf_steps(s.bend) : 1u, told_steps(s)}); }
std::uint32_t told_steps(const Shape& s) { return s.told ? s.told->steps : 1; }
bool shape_changes(const Draw3& d) {
  if (d.kind == Draw3::Kind::Shape && told_steps(*d.shape) > 1) return true;
  if (d.kind == Draw3::Kind::Shape && std::ranges::any_of(d.shape->at, [&](const auto& a) { return !(a == d.shape->at.front()); })) return true;
  if (d.kind == Draw3::Kind::Mesh || (d.kind == Draw3::Kind::Shape && !bent(*d.shape))) return false;
  const Kernel& k = d.kind == Draw3::Kind::Shape ? d.shape->bend : d.kernel;
  for (std::size_t i = k.leaf_count; i < k.params.size(); ++i)
    if (std::memcmp(&k.params[i], &k.params[i - k.leaf_count], sizeof k.params[i])) return true;
  for (std::size_t i = k.texture_count; i < k.textures.size(); ++i)
    if (!(texture_hash(k.textures[i]) == texture_hash(k.textures[i - k.texture_count]))) return true;
  return false;
}
bool rows_move(const Draw3& d) { return d.copied && (d.copied->places->steps > 1 || d.copied->below.size() > 1); }
bool coarsens(const Draw3& d) {
  return d.kind == Draw3::Kind::Mesh && d.copied && d.copied->triangles >= kCoarserFrom && !d.translucent && !has_holes(d) && !d.inside_of;
}
bool has_coarser(const FrameDescription& d) {
  return d.picture_height && d.view && d.scene3 &&
         std::ranges::any_of(d.scene3->runs, [](const Scene3::Placed& p) { return p.run->copied && std::ranges::any_of(p.run->draws, coarsens); });
}
bool paint_changes(const Draw3& d) {
  return (d.shader && d.shader->moments() > 1) || (d.cut_shader && d.cut_shader->moments() > 1) || std::ranges::any_of(d.marks, [](const DrawMark& m) { return m.into.size() > 1; });
}

// `paint`: with their shaders' numbers.
static std::size_t steps_of(const FrameDescription& d, bool paint) {
  std::size_t n = d.view ? std::max<std::size_t>(d.view->steps.size(), 1) : 1;
  if (d.scene3) {
    for (const Scene3::Placed& p : d.scene3->runs) {
      n = std::max<std::size_t>(n, paint ? p.run->steps : p.run->places);
      if (!p.run->cut) continue;
      for (const Draw3& w : p.run->draws)
        for (const std::uint32_t c : w.cut_by) n = std::max(n, d.scene3->cutters.at(c).place.size());
    }
    for (const Card& c : d.scene3->cards) n = std::max(n, c.plane.size());
    for (const Density& a : d.scene3->densities) {
      n = std::max(n, a.pose.size());
      if (a.shader && paint) n = std::max(n, a.shader->moments());
    }
    for (const Lines& l : d.scene3->lines) {
      n = std::max({n, l.pose.size(), l.part.size(), l.places ? std::size_t(l.places->steps) : 1});
      if (l.copied) n = std::max({n, l.copied->below.size(), l.copied->places ? std::size_t(l.copied->places->steps) : 1});
    }
  }
  return n;
}

std::size_t moving_steps(const FrameDescription& d) { return steps_of(d, true); }
std::size_t placing_steps(const FrameDescription& d) { return steps_of(d, false); }

std::size_t scene3_steps(const FrameDescription& d) {
  return std::max(moving_steps(d), d.scene3 ? light_steps(*d.scene3).value_or(1) : 1);
}

std::optional<std::size_t> light_steps(const Scene3& s) {
  std::size_t n = 0;  // none names its steps yet
  const auto add = [&](const auto& light) {
    const auto& at = light.steps;
    if (light.values.empty()) return false;
    if (at.empty()) return true;
    if (n && n != at.size()) return false;
    n = at.size();
    return std::all_of(at.begin(), at.end(), [&](std::uint16_t k) { return k < light.values.size(); });
  };
  bool whole = add(s.sky) && add(s.fill) && add(s.sent.light) && (!s.picture || add(s.picture->value));
  for (const Lamp& l : s.lamps) whole = whole && add(l.value);
  return whole ? std::optional(std::max<std::size_t>(n, 1)) : std::nullopt;
}

bool only_dims(const Scene3& s) {
  return std::all_of(s.lamps.begin(), s.lamps.end(), [](const Lamp& l) {
    const LampValue* first = nullptr;
    for (const LampValue& v : l.value.values) {
      if (ir::same_light(v, LampValue{})) continue;
      if (!first) first = &v;
      if (v.direction != first->direction || v.place != first->place || v.at != first->at || v.radius != first->radius || v.angle != first->angle || v.softness != first->softness ||
          v.specular != first->specular || v.diffuse != first->diffuse) return false;
    }
    return true;
  });
}

// ---- DescriptionBuilder ------------------------------------------------------------------------

void DescriptionBuilder::view(View v) {
  v.hash = view_hash(v);
  view_ = std::make_shared<View>(std::move(v));
}

void DescriptionBuilder::lamp(Lamp l) { scene3_->lamps.push_back(std::move(l)); }

void DescriptionBuilder::light(const Light& l) {
  Lamp lamp;
  lamp.value.values = {{l.direction, {}, l.color, l.illuminance}};
  scene3_->lamps.push_back(std::move(lamp));
}

void DescriptionBuilder::sky(Within<SkyValue> s) { scene3_->sky = std::move(s); }

void DescriptionBuilder::sky(SkyPicture p) { scene3_->picture = std::move(p); }

void DescriptionBuilder::environment(const Vec3& e) { scene3_->sky = {{{e, e, e}}, {}}; }

void DescriptionBuilder::fill(Within<FillValue> f) { scene3_->fill = std::move(f); }

void DescriptionBuilder::sent(ir::SentAround s) { scene3_->sent = std::move(s); }
void DescriptionBuilder::draw_lamps(std::vector<ir::DrawLamps> rows, std::vector<std::uint16_t> of) { scene3_->draw_lamps = std::move(rows), scene3_->lamps_of = std::move(of); }

void DescriptionBuilder::draw3(Draw3 d) { run3_.push_back(std::move(d)); }

void DescriptionBuilder::close_run() {
  if (!run3_.empty()) scene3_->add(make_run3(std::exchange(run3_, {})));
}

void DescriptionBuilder::run3(std::shared_ptr<const Run3> run) {
  close_run();
  scene3_->add(std::move(run));
}

void DescriptionBuilder::cutters(std::vector<Cutter> c) { scene3_->cutters = std::move(c); }

void DescriptionBuilder::origin(const Vec3d& at) { origin_ = at; }

void DescriptionBuilder::card(std::vector<Mat4> plane, schema::RadiometricDomain domain, std::vector<Draw2> content,
                              std::uint32_t entity, bool still) {
  Card c;
  c.plane = std::move(plane);
  c.domain = domain;
  c.still = still;
  c.entity = entity;
  card(std::move(c), std::move(content));
}

void DescriptionBuilder::card(Card card, std::vector<Draw2> content, std::vector<DrawGroup> groups) {
  card.content = make_card_content(std::move(content), std::move(groups));
  card.leaf = card_leaf(card);
  scene3_->cards.push_back(std::move(card));
}

void DescriptionBuilder::density(Density d) { scene3_->densities.push_back(std::move(d)); }
void DescriptionBuilder::lines(Lines l) { scene3_->lines.push_back(std::move(l)); }
void DescriptionBuilder::world_layer(SeenLayer l) { world_.push_back(make_seen_layer(std::move(l))); }

void DescriptionBuilder::world_layer(SeenLayer l, std::vector<Draw2> content, std::vector<DrawGroup> groups) {
  l.content = own_overlay_step(std::move(content), std::move(groups));
  world_layer(std::move(l));
}

void DescriptionBuilder::overlay_step(std::vector<Draw2> draws, std::optional<OverlayHeader> header,
                                      std::optional<Vec3> base, std::vector<DrawGroup> groups, bool over_scene) {
  overlay_.push_back(own_overlay_step(std::move(draws), std::move(groups), header));
  if (base) overlay_.back() = with_base(std::move(overlay_.back()), *base);
  if (over_scene) overlay_.back() = with_over_scene(std::move(overlay_.back()));
}

void DescriptionBuilder::effect(ShaderCall c) {
  seal(c);
  effects_.push_back(std::make_shared<const ShaderCall>(std::move(c)));
}

void DescriptionBuilder::finished(Finish f) {
  f.hash = finish_hash(f);
  finish_ = std::make_shared<const Finish>(std::move(f));
}

void DescriptionBuilder::pin(std::shared_ptr<const void> p) { pins_.push_back(std::move(p)); }

std::shared_ptr<const FrameDescription> DescriptionBuilder::finish() {
  auto d = std::make_shared<FrameDescription>();
  if (!view_) view(View{});
  close_run();
  if (!scene3_->runs.empty() || !scene3_->densities.empty() || !scene3_->lines.empty()) scene3_->origin = origin_;
  if (scene3_->runs.empty()) scene3_->cutters.clear();
  if (scene3_->develops()) scene3_->air_look = view_->look, scene3_->air_exposure = finish_ ? finish_->exposure : 1;
  scene3_->hash = scene3_hash(*scene3_);
  d->view = std::move(view_);
  d->scene3 = std::move(scene3_);
  d->world = std::move(world_);
  d->overlay = std::move(overlay_);
  d->pins = std::move(pins_);
  d->effects = std::move(effects_);
  d->finish = std::move(finish_), d->above_white = above_white_, d->overlay_above = overlay_above_;
  mark_over_scene(*d), mark_above(*d);
  seal(*d);
  *this = DescriptionBuilder{};
  return d;
}

bool needs_base(const FrameDescription& d) {
  if (has_scene(d) || !d.world.empty()) return false;
  return std::any_of(d.overlay.begin(), d.overlay.end(), [](const auto& s) {
    return s && ir::blends_with_ground(
                    s->draws.size(),
                    [&](std::size_t i) { return s->draws[i] ? s->draws[i]->blend : schema::BlendMode::Normal; },
                    [&](const auto& take) {
                      for (const DrawGroup& g : s->groups) take(g.first, g.last, g.isolated(), g.blend);
                    });
  });
}

bool blends_with_light(const OverlayStep& s) {
  return ir::blends_with_light(
      s.draws.size(), [&](std::size_t i) { return s.draws[i]->blend; },
      [&](const auto& take) {
        for (const DrawGroup& g : s.groups) take(g.first, g.last, g.isolated(), g.blend);
      });
}

// ---- validate_description ----------------------------------------------------------------------

namespace {

class Integrity {
 public:
  explicit Integrity(ir::Diagnostics& d) : out_(d) {}

  void fail(const std::string& path, const std::string& what) {
    out_.add(ir::code("SNAPSHOT_INVALID"), path + ": " + what);
  }
  void check(const std::string& path, const Hash& stored, const Hash& recomputed, const char* what) {
    if (stored != recomputed) fail(path, std::string("its stored ") + what + " is not the hash of its values");
  }

  void gradient(const std::string& path, const Draw2& d) {
    const Gradient& g = *d.gradient;
    if (d.color[0] != 0 || d.color[1] != 0 || d.color[2] != 0) fail(path + ".color", "a colour under a gradient");
    if (g.spread > schema::Spread::MAX) fail(path + ".gradient.spread", "not a spread");
    const auto finite = [](const auto& v) { return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); }); };
    if (!finite(g.place) || !finite(g.from) || !finite(g.to) || !std::isfinite(g.from_radius) || !std::isfinite(g.to_radius))
      fail(path + ".gradient", "holds a number that is not finite");
    if (g.from_radius < 0 || g.to_radius < 0) fail(path + ".gradient", "a negative radius");
    if (d.paint == PaintKind::Linear && (g.from_radius != 0 || g.to_radius != 0))
      fail(path + ".gradient", "a radius on a linear gradient");
    stop_list(path + ".gradient.stops", g.stops.get());
    grain(path + ".gradient.grain", g.grain);
  }

  void grain(const std::string& path, const Grain& g) {
    if (g.image.is_zero() != (g.strength == 0)) fail(path, "without a strength, or a strength without one");
    if (!(g.strength >= 0 && g.strength <= 1)) fail(path + ".strength", "outside [0, 1]");
    if (!std::all_of(g.place.begin(), g.place.end(), [](double x) { return std::isfinite(x); })) fail(path, "holds a number that is not finite");
    if (g.wrap_u > schema::Spread::MAX || g.wrap_v > schema::Spread::MAX) fail(path, "goes on past its edges in no way there is");
    check(path, g.hash, grain_hash(g), "hash");
  }

  void stop_list(const std::string& path, const StopList* l) {
    if (!l || l->stops.empty()) return fail(path, "absent or empty");
    if (l->interpolation > schema::Interpolation::MAX) fail(path + ".interpolation", "not an interpolation");
    float last = 0;
    for (const GradientStop& s : l->stops) {
      if (!(s.place >= last && s.place <= 1)) fail(path, "a place outside [0, 1] or before the one it follows");
      last = s.place;
      for (const float c : s.color)
        if (!(c >= 0 && c <= 1)) fail(path, "a colour outside [0, 1]");
    }
    check(path, l->hash, stop_list_hash(*l), "hash");
  }

  void field(const std::string& path, const Draw2& d) {
    const FieldUse& f = *d.field;
    const std::string at = path + ".field";
    const auto finite = [](const auto& v) { return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); }); };
    if (d.color[0] != 0 || d.color[1] != 0 || d.color[2] != 0) fail(path + ".color", "a colour under a field");
    if (!finite(f.place) || !finite(f.grain_place) || !finite(std::array{f.from, f.to, f.width, f.height, f.offset, f.softness, f.grain_strength}))
      fail(at, "holds a number that is not finite");
    if (!(f.from < f.to)) fail(at + ".to", "is not past `from`");
    if (!(f.width > 0 && f.height > 0)) fail(at + ".width", "a space without an area");
    if (f.grain.is_zero() != (f.grain_strength == 0)) fail(at + ".grain", "without a strength, or a strength without one");
    stop_list(at + ".stops", f.stops.get());
    for (std::size_t k = 0; k < f.sets.size(); ++k) {
      const FieldSet& s = f.sets[k];
      const std::string in = at + ".sets[" + std::to_string(k) + "]";
      if (s.picture.is_zero()) fail(in + ".picture", "absent");
      if (s.distance > 3 || (s.softness > 3 && s.softness != FieldSet::kNone)) fail(in, "a channel past the fourth");
      if (!finite(std::array{s.weight, s.low, s.high, s.softness_high}) || s.weight == 0) fail(in, "a weight of 0, or a number that is not finite");
    }
    check(at, f.hash, field_hash(f), "hash");
  }

  void form(const std::string& path, const Draw2& d) {
    const FormUse& f = *d.form;
    const std::string at = path + ".form";
    const auto finite = [](const auto& v) { return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); }); };
    if (d.color[0] != 0 || d.color[1] != 0 || d.color[2] != 0) fail(path + ".color", "a colour under a form");
    if (!f.form) return fail(at + ".form", "absent");
    if (!finite(f.place) || !finite(f.strokes_place) || !finite(std::array{f.stroke_reach, f.stroke_share, f.form->melt}))
      fail(at, "holds a number that is not finite");
    for (const float c : f.base)
      if (!(c >= 0 && c <= 1)) fail(at + ".base", "a colour outside [0, 1]");
    if (!(f.form->melt >= 0)) fail(at + ".form.melt", "is below 0");
    if (f.surface) {
      const Draw2 s = surface_draw(*f.surface, {});
      const std::string in = at + ".surface";
      if (f.base != Vec4{}) fail(at + ".base", "a colour beside a surface");
      const bool gradients = s.paint == PaintKind::Linear || s.paint == PaintKind::Radial;
      if (s.paint == PaintKind::Form || gradients != bool(s.gradient) || (s.paint == PaintKind::Picture) != bool(s.picture) || (s.paint == PaintKind::Field) != bool(s.field) || (s.paint == PaintKind::Shader) != bool(s.shader))
        return fail(in + ".paint", "is not what it holds");
      if (f.surface->at_rest && !d.rest) fail(in + ".at_rest", "without a net");
      for (const float c : s.color)
        if (!(c >= 0 && c <= 1)) fail(in + ".color", "a colour outside [0, 1]");
      if (!finite(f.shade) || !std::isfinite(f.shade_sheen)) fail(at + ".shade", "holds a number that is not finite");
      if (s.gradient) gradient(in, s);
      if (s.picture) picture(in, s);
      if (s.field) field(in, s);
      if (s.shader) painted(in, s);
    }
    if (!(f.stroke_reach >= 0 && f.stroke_share >= 0 && f.stroke_share <= 1)) fail(at + ".stroke_reach", "is below 0, or a share outside [0, 1]");
    if (!(f.torn >= 0 && f.torn <= 1)) fail(at + ".torn", "is outside [0, 1]");
    for (std::size_t k = 0; k < f.form->pieces.size(); ++k) {
      const FormPiece& p = f.form->pieces[k];
      const std::string in = at + ".form.pieces[" + std::to_string(k) + "]";
      if (p.shape > FormPiece::Shape::Plane) fail(in + ".shape", "is no shape");
      if (!finite(p.from) || !finite(p.to) || !finite(p.place) || !finite(std::array{p.flat, p.width, p.height, p.low, p.high})) fail(in, "holds a number that is not finite");
      if (p.shape == FormPiece::Shape::Plane) {
        if (f.form->pieces.size() != 1 || !(std::hypot(p.from[0], p.from[1], p.from[2]) > 0) || p.to[2] < 0)
          fail(in, "a plane beside another piece, without a normal or with its eye behind the picture");
      } else if (!(p.from[3] >= 0) || (p.shape == FormPiece::Shape::Capsule && !(p.to[3] >= 0))) fail(in, "a radius below 0");
      if (!(p.flat > 0)) fail(in + ".flat", "is not above 0");
      if ((p.shape == FormPiece::Shape::Picture) == p.picture.is_zero()) fail(in + ".picture", "absent on a picture's, or present on another's");
      if (p.channel > 3 || !(p.width > 0 && p.height > 0)) fail(in, "a channel past the fourth, or a space without an area");
    }
    for (std::size_t k = 0; k < f.lights.size(); ++k) {
      const FormLight& l = f.lights[k];
      const std::string in = at + ".lights[" + std::to_string(k) + "]";
      if (!finite(l.lamp) || !finite(std::array{l.from, l.to, l.at, l.softness, l.gain, l.cut, l.reach, l.rim_from, l.rim_to, l.grain})) fail(in, "holds a number that is not finite");
      if (!(l.from < l.to)) fail(in + ".to", "is not past `from`");
      if (l.on_base && (!f.surface || !finite(l.factor) || !std::isfinite(l.sheen))) fail(in + ".on_base", "without a surface, or by a number that is not finite");
      if (!(l.reach >= 0)) fail(in + ".reach", "is below 0");
      if (!(l.rim_from < l.rim_to) && !(l.rim_from == 0 && l.rim_to == 0)) fail(in + ".rim_to", "is not past `rim_from`");
      stop_list(in + ".stops", l.stops.get());
    }
    if (!finite(std::array{f.shadow_reach, f.shadow_softness, f.shadow_lift, f.shadow_spread}) || f.shadow_reach < 0 || f.shadow_softness < 0 || f.shadow_spread < 0) fail(at + ".shadow_reach", "is below 0, or a number that is not finite");
    for (const FormLight& l : f.lights)
      if (!(l.shadowed >= 0 && l.shadowed <= 1) || (l.shadowed != 0 && std::ranges::none_of(f.casters, [](const FormCaster& c) { return c.lamp < 0 || c.shadow; }))) fail(at + ".lights", "shadowed by a share outside [0, 1], or by nothing");
    for (std::size_t k = 0; k < f.casters.size(); ++k) {
      const FormCaster& c = f.casters[k];
      const std::string in = at + ".casters[" + std::to_string(k) + "]";
      if (!c.picture == (!c.form || c.form->pieces.empty())) return fail(in + ".form", "absent or empty, or beside a picture");
      if (!finite(c.place) || !std::isfinite(c.rise) || c.place[0] * c.place[3] == c.place[1] * c.place[2]) fail(in, "a place without an area, or a number that is not finite");
      if (!(c.alpha > 0 && c.alpha <= 1)) fail(in + ".alpha", "outside (0, 1]");
      if (c.lamp >= 0 ? !c.picture || std::ranges::none_of(f.lights, [&](const FormLight& l) { return l.which == std::uint32_t(c.lamp); }) : c.inverse && !c.picture)
        fail(in + ".lamp", "from a lamp that no light has, or one or an inverse without a picture");
      if (c.stands && (!c.picture || !finite(*c.stands))) fail(in + ".stands", "a sheet without a picture or with a number that is not finite");
      if (c.shadow && (!c.stands || !c.picture || !c.picture->tinted || c.inverse || c.lamp < 0))
        fail(in + ".shadow", "not a tinted picture on a sheet casting a shadow by one lamp");
      if (!c.softer.empty() && !c.stands) return fail(in + ".softer", "without a sheet");
      if (c.picture) {
        if (c.over_all && (c.lamp < 0 || c.lies)) fail(in + ".over_all", "of one that lies on the form, or takes every lamp");
        Draw2 by;
        by.paint = PaintKind::Picture, by.picture = c.picture, by.color = {0, 0, 0, 1};
        if (!(c.far >= 0) || !std::isfinite(c.far)) fail(in + ".far", "below 0 or not finite");
        if (!c.picture->soft || c.picture->inverse || (!c.picture->tinted && !((c.inverse || c.stands) && c.lamp >= 0))) return fail(in + ".picture", "no blurred picture made to be tinted, nor one with colours that one lamp shines through");
        picture(in, by);
        for (std::size_t j = 0; j < c.softer.size(); ++j) {
          const auto& level = c.softer[j];
          const std::string where = in + ".softer[" + std::to_string(j) + "]";
          if (!level || !level->soft || level->inverse || level->tinted != c.picture->tinted || !level->soft->content || !c.picture->soft->content ||
              level->soft->content->hash != c.picture->soft->content->hash)
            return fail(where, "not a blur of the same picture");
          by.picture = level;
          picture(where, by);
        }
        continue;
      }
      for (const FormPiece& p : c.form->pieces)
        if (p.shape != FormPiece::Shape::Capsule || !(p.flat > 0) || !finite(p.from) || !finite(p.to) || !(p.from[3] >= 0) || !(p.to[3] >= 0)) fail(in + ".form", "a piece that is no capsule, or whose numbers make none");
      check(in + ".form", c.form->hash, form_hash(*c.form), "hash");
    }
    check(at + ".form", f.form->hash, form_hash(*f.form), "hash");
    check(at, f.hash, form_use_hash(f), "hash");
  }

  void edge(const std::string& path, const Draw2& d) {
    const EdgeUse& e = *d.edge;
    const std::string at = path + ".edge";
    if (d.stroke || d.geometry.kind == GeometryRef::Kind::Whole) fail(at, "present on a draw that is no fill of a path");
    bool finite = std::isfinite(e.softness) && std::isfinite(e.from) && std::isfinite(e.to);
    for (const EdgePlace& p : e.places) finite = finite && std::isfinite(p.at[0]) && std::isfinite(p.at[1]) && std::isfinite(p.softness);
    if (!finite) fail(at, "holds a number that is not finite");
    grain(at + ".grain", e.grain);
    if (e.stops) {
      if (!(e.from < e.to)) fail(at + ".to", "is not past `from`");
      stop_list(at + ".stops", e.stops.get());
    }
    check(at, e.hash, edge_hash(e), "hash");
  }

  void rest(const std::string& path, const Draw2& d) {
    const Rest& r = *d.rest;
    const std::string at = path + ".rest";
    if ((d.paint == PaintKind::Solid && !d.edge) || d.geometry.kind == GeometryRef::Kind::Whole) fail(at, "present on a draw whose paint has no place");
    if (!std::all_of(r.place.begin(), r.place.end(), [](double x) { return std::isfinite(x); })) fail(at + ".place", "holds a number that is not finite");
    if (!r.net) return fail(at + ".net", "absent");
    const RestNet& n = *r.net;
    if (n.triangles.size() % 3 != 0 || std::any_of(n.triangles.begin(), n.triangles.end(), [&](std::uint32_t v) { return v >= n.places.size(); }))
      fail(at + ".net.triangles", "name corners the net does not have");
    for (const Vec2& p : n.places)
      if (!std::isfinite(p[0]) || !std::isfinite(p[1])) return fail(at + ".net.places", "holds a number that is not finite");
    if (r.corners.size() != n.places.size()) fail(at + ".corners", "are not as many as the net's");
    check(at + ".net", n.hash, rest_net_hash(n), "hash");
    check(at, r.hash, rest_hash(r), "hash");
  }

  void picture(const std::string& path, const Draw2& d) {
    const PictureUse& u = *d.picture;
    const std::string at = path + ".picture";
    if (!u.tinted && (d.color[0] != 0 || d.color[1] != 0 || d.color[2] != 0))
      fail(path + ".color", "a colour under a picture that is not tinted");
    if (u.inverse && !u.tinted) fail(at + ".inverse", "of a picture that is not tinted");
    if (!std::all_of(u.place.begin(), u.place.end(), [](double x) { return std::isfinite(x); }))
      fail(at + ".place", "holds a number that is not finite");
    if (u.kept != 0 && !(u.kept > 0 && std::isfinite(u.kept) && u.soft && u.soft->sigma == std::array<double, 2>{} && !u.inverse))
      fail(at + ".kept", "of what is not a picture without a blur, or not a size");
    if (!u.soft) {
      if (u.image.is_zero()) fail(at, "neither a blurred picture nor an image");
      if (u.wrap_u > schema::Spread::MAX || u.wrap_v > schema::Spread::MAX) fail(at, "goes on past its edges in no way there is");
      return;
    }
    if (!u.image.is_zero() || u.pixelated || u.wrap_u != schema::Spread::Pad || u.wrap_v != schema::Spread::Pad) fail(at, "a blurred picture with what an image alone has");
    const SoftPicture& p = *u.soft;
    if (p.alpha != u.tinted) fail(at + ".tinted", "is not what the blurred picture was made for");
    for (const double s : p.sigma)
      if (!(s >= 0) || !std::isfinite(s)) fail(at + ".sigma", "negative or not finite");
    for (const double v : {p.growth.by[0], p.growth.by[1], p.growth.by[2], p.growth.horizon[0], p.growth.horizon[1]})
      if (!std::isfinite(v)) fail(at + ".growth", "not finite");
    if (p.growth.even() ? p.growth != ir::Growth{} : p.sigma == std::array<double, 2>{}) fail(at + ".growth", "of a blur that does not grow, which its sigma alone says");
    if (p.light != schema::Interpolation::Encoded && p.light != schema::Interpolation::Linear)
      fail(at + ".light", "neither encoded nor linear");
    if (!p.content) return fail(at + ".content", "absent");
    check(at, p.hash, soft_picture_hash(p), "hash");
    check(at + ".content", p.content->hash, picture_content_hash(*p.content), "hash");
    OverlayStep inside;
    std::vector<const Draw2*> order;
    for (const Draw2& c : p.content->draws) order.push_back(&c);
    inside.draws = order;
    inside.groups = p.content->groups;
    for (std::size_t i = 0; i < order.size(); ++i) {
      const std::string in = at + ".content.draws[" + std::to_string(i) + "]";
      if (order[i]->place != Place::Direct) fail(in + ".place", "is not direct");
      draw2(in, *order[i], std::numeric_limits<float>::max());
    }
    groups(at + ".content", inside);
  }

  void field(const std::string& at, const FrameTexture& t) {
    if (bool(t.sample) == bool(t.field) || t.made || !t.image.is_zero()) return fail(at, "not one of a field's sample and a made field");
    if (t.sample && (t.sample->hash.is_zero() || t.sample->resource.is_zero())) fail(at, "a field's sample that is nowhere");
    if (!t.field) return;
    shader(at, t.maker(), For::Texture);
    check(at, t.field->hash, made_field_hash(*t.field), "hash");
  }

  void rows(const std::string& at, const std::shared_ptr<const eval::RowWork>& w) {
    if (!w || !w->ask) return;
    if (std::size_t(w->steps) * w->ask->plan.textures != (w->textures ? w->textures->size() : 0)) fail(at, "not as many field textures at each step as the rows read");
    if (w->textures)
      for (const auto& t : *w->textures) field(at, t);
  }

  enum class For { Effect, Surface, Texture, Paint, Volume };
  void painted(const std::string& path, const Draw2& d) {
    const ShaderUse& u = *d.shader;
    shader(path + ".shader", u.call.get(), For::Paint);
    if (d.rest) fail(path + ".rest", "present on a shader's paint, which is told where its points are now");
    if (!(u.box[0] < u.box[2] && u.box[1] < u.box[3])) fail(path + ".shader.box", "has a side of nothing");
    if (u.call) check(path + ".shader", u.hash, shader_use_hash(u), "hash");
  }
  void shader(const std::string& path, const ShaderCall* c, For what, std::size_t steps = 1) {
    using P = schema::ShaderPoint;
    if (!c) return fail(path, "absent");
    if (!c->later.empty()) {
      if (c->moments() != steps) fail(path + ".later", "its instants are not the shutter's");
      if (std::ranges::any_of(c->later, [&](const auto& row) { return row.size() != c->values.size(); }))
        fail(path + ".later", "its numbers change in count");
      if (std::ranges::all_of(c->later, [&](const auto& row) { return row == c->values; }))
        fail(path + ".later", "identical at every step: store only once");
    }
    if (what == For::Volume ? c->point != P::AlongRay : what == For::Effect ? c->point != P::FrameEffect && c->point != P::FrameFilter : what == For::Surface ? !eval::on_surface(c->point) : what == For::Paint ? c->point != P::Paint : c->point != P::DataTexel)
      fail(path + ".point", what == For::Volume ? "does not draw in space" : what == For::Effect ? "is not one that takes the whole frame" : what == For::Surface ? "gives no surface its material" : what == For::Paint ? "paints no shape" : "makes no texture");
    if (c->lamps.size() > 4 || (c->point != P::PaintedSurface && !c->lamps.empty())) fail(path + ".lamps", "more than four, or on what is told of none");
    if (!c->finite) fail(path, "was given a number that is not finite");
    if (c->point == P::DataTexel ? !c->width || !c->height : c->width || c->height) fail(path, "a texture's size where it makes none, or none where it does");
    if (!(c->reach >= 0) || !std::isfinite(c->reach) || (c->point != P::FrameFilter && c->reach != 0)) fail(path + ".reach", "below 0, not finite, or on what has none");
    for (std::size_t k = 0; k < c->textures.size(); ++k) {
      const ShaderCall::Texture& t = c->textures[k];
      const std::string at = path + ".textures[" + std::to_string(k) + "]";
      if (!t.image.is_zero() + bool(t.made) + bool(t.sample) + bool(t.field) != 1) fail(at, "not one of an image, what a shader makes, a field's sample and a made field");
      if (t.sample || t.field) field(at, t);
      else if (t.maker()) shader(at, t.maker(), For::Texture);
    }
    check(path, c->hash, shader_call_hash(*c), "hash");
  }

  void world(const std::string& path, const SeenLayer& l) {
    if (l.leans) {
      if (l.content || !l.seen.empty() || !l.rank) fail(path, "with a content or a map beside the card that it is, or without that one's rank");
      return stands(path, l);
    }
    if (!l.content) return fail(path + ".content", "absent");
    const OverlayStep& c = *l.content;
    if (c.header || c.base || c.over_scene) fail(path + ".content", "with a header, a base or a mark, which a layer's content has none of");
    bool whole = true;
    for (std::size_t j = 0; j < c.draws.size(); ++j) {
      const std::string at = path + ".draws[" + std::to_string(j) + "]";
      if (!c.draws[j]) {
        fail(at, "absent");
        whole = false;
        continue;
      }
      if (c.draws[j]->place != Place::Direct) fail(at + ".place", "is not direct");
      draw2(at, *c.draws[j], std::numeric_limits<float>::max());
    }
    if (!whole) return;
    if (c.draws.empty()) fail(path + ".draws", "none; a layer that shows nothing is absent");
    groups(path, c);
    check(path + ".list", c.list, overlay_list_hash(c.draws), "list hash");
    check(path + ".content", c.hash, overlay_step_hash(std::nullopt, c.list, nullptr, std::nullopt, c.groups), "hash");
    if (l.seen.size() != 1 && l.seen.size() != 3)
      fail(path + ".seen", std::to_string(l.seen.size()) + " maps; one, or three over the shutter");
    else if (l.seen.size() == 3 && l.seen[0] == l.seen[1] && l.seen[1] == l.seen[2])
      fail(path + ".seen", "three equal maps; store one");
    for (const OverlayHeader& m : l.seen)
      if (!std::isfinite(m.stroke_scale) || !std::all_of(m.transform.begin(), m.transform.end(), [](double x) { return std::isfinite(x); }))
        fail(path + ".seen", "holds a number that is not finite");
    stands(path, l);
  }

  void stands(const std::string& path, const SeenLayer& l) {
    if (!(l.z > 0 && std::isfinite(l.z))) fail(path + ".z", "not a number above 0");
    if (l.rank ? !(std::isfinite(l.ends[0]) && std::isfinite(l.ends[1])) : l.ground || l.ends != std::array<float, 2>{})
      fail(path + ".rank", "absent beside a ground or distances that it goes with, or these not finite");
    if (!(l.blur >= 0 && std::isfinite(l.blur))) fail(path + ".blur", "below 0, or not a number");
    if (!(l.opacity > 0 && l.opacity <= 1)) fail(path + ".opacity", "not over 0 and at most 1");
    if (!(l.brightness >= 0 && std::isfinite(l.brightness))) fail(path + ".brightness", "below 0, or not a number");
    if (l.blend != schema::BlendMode::Normal && l.blend != schema::BlendMode::Plus && l.blend != schema::BlendMode::Multiply)
      fail(path + ".blend", "a layer in the world is laid down by Normal, Plus or Multiply");
    check(path, l.hash, seen_layer_hash(l), "hash");
  }

  void layer(const std::string& path, const CardLayer& l) {
    if (!(l.opacity > 0 && l.opacity <= 1)) fail(path + ".opacity", "not over 0 and at most 1");
    if (!(l.brightness >= 0 && std::isfinite(l.brightness))) fail(path + ".brightness", "below 0, or not a number");
    if (l.blend != schema::BlendMode::Normal && l.blend != schema::BlendMode::Plus && l.blend != schema::BlendMode::Multiply)
      fail(path + ".blend", "a layer in the world is laid down by Normal, Plus or Multiply");
    if (!(l.nearest > 0 && std::isfinite(l.nearest))) fail(path + ".nearest", "not a number above 0");
    if (!l.rank) fail(path, "without a rank");
    if (!l.ground && (l.opacity != 1 || l.brightness != 1 || l.blend != schema::BlendMode::Normal)) fail(path, "with an opacity, a brightness or a blend, which its upright layer has");
  }

  void groups(const std::string& path, const OverlayStep& s) {
    std::vector<std::size_t> open;
    std::uint32_t from = 0;
    for (std::size_t k = 0; k < s.groups.size(); ++k) {
      const DrawGroup& g = s.groups[k];
      const std::string at = path + ".groups[" + std::to_string(k) + "]";
      if (g.first < from || g.last < g.first || g.last > s.draws.size()) return fail(at, "not a run of the draws in paint order");
      from = g.first;
      if (g.mask > MaskKind::Luminance) fail(at + ".mask", "not a kind of mask");
      if (g.blend > schema::BlendMode::MAX) fail(at + ".blend", "not a blend mode");
      if (!(g.opacity >= 0 && g.opacity <= 1)) fail(at + ".opacity", "outside [0, 1]");
      if (g.clipped && g.first == g.last) return fail(at + ".clipped", "a clip without its draw");
      if (g.clipped && s.draws[g.first] && s.draws[g.first]->stroke) fail(at + ".clipped", "a clip that is a stroke");
      if (g.mask == MaskKind::None ? g.mask_first != 0 : g.mask_first < g.first + g.clipped || g.mask_first > g.last)
        return fail(at + ".mask_first", "outside its group, or set without a mask");
      while (!open.empty() && s.groups[open.back()].last <= g.first) open.pop_back();
      if (!open.empty()) {
        const DrawGroup& around = s.groups[open.back()];
        if (g.last > around.last || g.first < around.first + around.clipped || 
            (around.mask != MaskKind::None && g.first < around.mask_first && g.last > around.mask_first))
          return fail(at, "crosses groups[" + std::to_string(open.back()) + "]");
      }
      open.push_back(k);
    }
  }

  /// `most`: the brightness it may have.
  void draw2(const std::string& path, const Draw2& d, float most = 1) {
    if (!(d.brightness >= 0 && d.brightness <= most)) fail(path + ".brightness", "below 0, above what its place allows, or not a number");
    const GeometryRef& g = d.geometry;
    if (g.kind == GeometryRef::Kind::Generated) {
      if (!g.path) {
        fail(path + ".geometry", "generated with no Path32");
      } else {
        check(path + ".geometry", g.path->hash, path32_hash(g.path->verbs, g.path->points, nullptr, g.path->widths), "Path32 hash");
        if (!g.path->widths.empty() && g.path->widths.size() != g.path->points.size()) fail(path + ".geometry", "has another number of widths than points");
        if (g.hash != g.path->hash) fail(path + ".geometry", "names a hash other than its Path32's");
      }
    } else if (g.kind == GeometryRef::Kind::Resource) {
      if (g.path) fail(path + ".geometry", "a resource reference that holds a Path32");
    } else if (g.kind == GeometryRef::Kind::Whole) {
      if (g.path || !g.hash.is_zero()) fail(path + ".geometry", "the whole of a picture that names a path");
      if (!d.picture || !d.picture->soft || d.picture->inverse || d.stroke)
        fail(path + ".geometry", "the whole of what is not a fill with a blurred picture");
    } else {
      fail(path + ".geometry", "kind " + std::to_string(unsigned(g.kind)) + " is not a GeometryRef kind");
    }
    if (d.paint > PaintKind::Shader) fail(path + ".paint", "kind " + std::to_string(unsigned(d.paint)) + " is not a paint kind");
    const bool graded = d.paint == PaintKind::Linear || d.paint == PaintKind::Radial;
    if (graded != bool(d.gradient))
      fail(path + ".gradient", d.gradient ? "present on a paint that is none" : "absent on a gradient's");
    else if (d.gradient)
      gradient(path, d);
    if ((d.paint == PaintKind::Picture) != bool(d.picture))
      fail(path + ".picture", d.picture ? "present on a paint that is none" : "absent on a picture's");
    else if (d.picture)
      picture(path, d);
    if ((d.paint == PaintKind::Field) != bool(d.field))
      fail(path + ".field", d.field ? "present on a paint that is none" : "absent on a field's");
    else if (d.field)
      field(path, d);
    if ((d.paint == PaintKind::Form) != bool(d.form))
      fail(path + ".form", d.form ? "present on a paint that is none" : "absent on a form's");
    else if (d.form)
      form(path, d);
    if ((d.paint == PaintKind::Shader) != bool(d.shader)) {
      fail(path + ".shader", d.shader ? "present on a paint that is none" : "absent on a shader's");
    } else if (d.shader) {
      painted(path, d);
    }
    if (d.edge) edge(path, d);
    if (d.rest) rest(path, d);
    if (d.blend > schema::BlendMode::MAX) fail(path + ".blend", "value " + std::to_string(unsigned(d.blend)) + " is not a blend mode");
    // The fields of its place and no other (description.h Draw2): what a place does not use holds
    // its default, so no two records that hash differently describe the same draw.
    switch (d.place) {
      case Place::Direct:
        if (d.scene_map) fail(path + ".scene_map", "present on a direct draw");
        break;
      case Place::Own:
        if (!d.scene_map) fail(path + ".scene_map", "absent on an own draw");
        break;
      case Place::InView:
        if (d.scene_map) fail(path + ".scene_map", "present on a draw in view");
        if (d.transform != Affine2{}) fail(path + ".transform", "set on a draw in view, whose transform is composed");
        if (d.stroke && d.stroke->width != 0) fail(path + ".stroke.width", "set on a draw in view (width_in_view holds it)");
        break;
      default:
        fail(path + ".place", "kind " + std::to_string(unsigned(d.place)) + " is not a place");
        return;
    }
    if (d.place != Place::InView && d.placement != Affine2d{}) fail(path + ".placement", "set on a draw not in view");
    if ((d.place != Place::InView || !d.stroke) && d.width_in_view != 0)
      fail(path + ".width_in_view", "set on a draw that is not a stroke in view");
  }

 private:
  ir::Diagnostics& out_;
};

}  // namespace

ir::Diagnostics validate_description(const FrameDescription& d, std::uint32_t shutter_steps) {
  ir::Diagnostics out;
  Integrity in(out);
  if (!d.view) in.fail("view", "absent; the field is required (one frame has one encoding)");
  if (!d.scene3) in.fail("tier1", "absent; the field is required (one frame has one encoding)");
  if (d.view) in.check("view", d.view->hash, view_hash(*d.view), "hash");
  if (d.scene3) {
    const Scene3& t = *d.scene3;
    std::uint32_t number = 0;
    for (std::size_t j = 0; j < t.runs.size(); ++j) {
      const std::string rj = "tier1.runs[" + std::to_string(j) + "]";
      if (!t.runs[j].run || t.runs[j].run->draws.empty()) {
        in.fail(rj, "absent or without a draw");
        return out;  // nothing below reads such a run
      }
      const Run3& r = *t.runs[j].run;
      if (t.runs[j].first != number) in.fail(rj + ".first", "is not the draws before it");
      for (const Draw3& x : r.draws) {
        const std::string at = "tier1.draws[" + std::to_string(number++) + "]";
        if (x.kind != Draw3::Kind::Mesh && x.kind != Draw3::Kind::Kernel && x.kind != Draw3::Kind::Shape)
          in.fail(at + ".geometry", "kind " + std::to_string(unsigned(x.kind)) + " is not a Draw3 kind");
        if ((x.kind == Draw3::Kind::Shape) != (x.shape != nullptr)) {
          in.fail(at + ".shape", "is there without its kind, or missing");
          return out;
        }
        const std::size_t moments = x.shape ? x.shape->skinned() ? x.shape->bent.size() : x.shape->samples.size() : 0;
        const auto held = [&](const Shape::At& a) { return a.from < moments && a.to < moments && (x.shape->slides ? a.from == a.to && std::isfinite(a.share) : a.share >= 0 && a.share <= 1); };
        if (x.shape && (x.shape->at.empty() || !held(x.shape->middle) || !std::ranges::all_of(x.shape->at, held))) in.fail(at + ".shape", "stands at no sample it has");
        if (x.shape && bent(*x.shape) && (x.shape->bend.outputs.size() != 3 || leaf_steps(x.shape->bend) == 0 || x.shape->bend.params.size() != std::size_t(leaf_steps(x.shape->bend)) * x.shape->bend.leaf_count ||
                                          (x.shape->at.size() > 1 && leaf_steps(x.shape->bend) > 1 && leaf_steps(x.shape->bend) != x.shape->at.size())))
          in.fail(at + ".shape.bend", "leaves of other steps than its samples'");
        if (x.shape && (x.shape->skinned() == x.shape->skin.is_zero() || (x.shape->skinned() && !x.shape->samples.empty()))) in.fail(at + ".shape", "a rig bends it without a skin, or a skin has samples");
        if (x.shape && !std::ranges::all_of(x.shape->bent, [&](const auto& b) { return b && b->size() == x.shape->bent[0]->size(); })) in.fail(at + ".shape", "is bent by nothing, or by other numbers at one step than at another");
        if (x.shape && (bool(x.shape->forms) != bool(x.shape->told) || (x.shape->forms && (!x.copied || x.shape->uses.empty() || !bent(*x.shape) || x.shape->forms->values != x.shape->told->ask || (x.shape->told->steps > 1 && leaf_steps(x.shape->bend) > 1 && leaf_steps(x.shape->bend) != x.shape->told->steps)))))
          in.fail(at + ".shape.forms", "a form for each copy of what is not copied or not bent, or its rows' numbers are others or of other steps");
        if (x.copied && (!x.copied->places || !x.copied->places->ask->placing || x.copied->below.empty()))
          in.fail(at + ".copied", "copies without places");
        if (x.copied) in.rows(at, x.copied->places), in.rows(at, x.copied->looks);
        if (x.copied && !x.copied->params.empty() && (!x.shader || !x.copied->looks || x.copied->params.back().word >= x.shader->values.size()))
          in.fail(at + ".copied.params", "values of the copies' own for a shader that has no such");
        for (const Pose& p : x.model)
          if (p.turn[12] != 0 || p.turn[13] != 0 || p.turn[14] != 0) in.fail(at + ".model", "a translation beside its place");
        if (x.shader) in.shader(at + ".shader", x.shader.get(), Integrity::For::Surface, shutter_steps);
        if (x.cut_shader) in.shader(at + ".cut_shader", x.cut_shader.get(), Integrity::For::Surface, shutter_steps);
        const Kernel& k = x.kernel;
        if (k.texture_count ? k.textures.size() % k.texture_count || (k.leaf_count && k.params.size() != std::size_t(k.leaf_count) * k.steps()) : !k.textures.empty())
          in.fail(at + ".geometry.textures", "are not as many at each of the steps");
        for (const FrameTexture& t : k.textures) in.field(at + ".geometry.textures", t);
      }
      const auto made = make_run3(r.draws, {}, nullptr, r.serial);
      in.check(rj, r.hash, made->hash, "hash");
      if (r.leaves != made->leaves) in.fail(rj + ".leaves", "are not its draws' hashes, or its pieces not theirs");
      if (r.opaque != made->opaque || r.steps != made->steps || r.meshes != made->meshes || r.casts != made->casts ||
          r.lit != made->lit || r.display != made->display || r.formula != made->formula || r.sampled != made->sampled ||
          r.coloured != made->coloured || r.images != made->images || r.shaded != made->shaded || r.clear != made->clear || r.copied != made->copied || r.reach != made->reach)
        in.fail(rj, "what it says of its draws is not theirs");
    }
    if (t.draw_count != number) in.fail("tier1.draw_count", "is not the draws of its runs");
    if (t.runs.empty() && t.densities.empty() && t.lines.empty() && t.origin != Vec3d{}) in.fail("tier1.origin", "of a frame without a draw");
    if (t.air_look != (t.develops() ? d.view->look : schema::Look::Film)) in.fail("tier1.air_look", "is not the view's look");
    if (t.air_exposure != (t.develops() && d.finish ? d.finish->exposure : 1)) in.fail("tier1.air_exposure", "is not the finish's");
    for (std::size_t k = 0; k < t.densities.size(); ++k) {
      const Density& a = t.densities[k];
      const std::string at = "tier1.densities[" + std::to_string(k) + "]";
      if (a.kind > Density::Kind::Point) in.fail(at + ".kind", "is no kind of density");
      if ((a.kind == Density::Kind::Cloud) != bool(a.cloud)) in.fail(at + ".cloud", "a cloud has its shape, and nothing else has one");
      if ((a.kind == Density::Kind::Shader) != bool(a.shader) || (a.shader && a.shader->point != schema::ShaderPoint::AlongRay)) in.fail(at + ".shader", "what a shader draws has the shader, and nothing else has one");
      if (a.shader) in.shader(at + ".shader", a.shader.get(), Integrity::For::Volume, shutter_steps);
      if (a.shader && !(a.covers && a.amount <= 1 && (a.shape[0] == 1 || a.shape[0] == 2 || a.shape[0] == 4))) in.fail(at + ".shape", "what a shader draws covers, is there once at the most, and each line of sight stands for 1, 2 or 4 pixels a side");
      if (a.boxed && !(a.low[0] < a.high[0] && a.low[1] < a.high[1] && a.low[2] < a.high[2])) in.fail(at + ".low", "a box without an inside");
      if (a.cloud && (a.cloud->balls.empty() || !std::ranges::all_of(a.cloud->balls, [](const Cloud::Ball& b) { return b.radius > 0 && std::isfinite(b.radius) && std::isfinite(b.at[0] + b.at[1] + b.at[2]); })))
        in.fail(at + ".cloud", "a cloud is made of balls that have a size");
      const auto share = [](float x) { return x >= 0 && x <= 1; };
      if (a.cloud && !(a.cloud->billow >= 0 && std::isfinite(a.cloud->billow) && a.cloud->lump >= 0 && std::isfinite(a.cloud->lump) && (a.cloud->lump == 0 || a.cloud->billow > 0) && a.cloud->soft >= 0 && std::isfinite(a.cloud->soft) && share(a.cloud->torn) &&
                       std::ranges::all_of(a.cloud->balls, [&](const Cloud::Ball& b) { return b.flat > 0 && std::isfinite(b.flat) && share(b.torn) && share(b.thin) && share(b.sheet) && b.lumps >= 0 && std::isfinite(b.lumps); })))
        in.fail(at + ".cloud", "its billows or lumps are of no size, or a share of a ball's is outside 0 to 1");
      if (a.cloud && !((a.shape[0] == 1 || a.shape[0] == 2 || a.shape[0] == 4) && a.shape[1] > 0 && a.shape[1] <= 1)) in.fail(at + ".shape", "each line of sight stands for 1, 2 or 4 pixels a side, and it shows by a share above 0 and up to 1");
      if (a.lit && (!a.cloud || a.color[0] > 1 || a.color[1] > 1 || a.color[2] > 1)) in.fail(at + ".lit", "only a cloud is lit, and throws no more light on than it gets");
      if (a.kind == Density::Kind::Halo && !(a.shape[0] > 0)) in.fail(at + ".shape", "a halo without a core");
      if (a.one_way() && !(a.shape[0] > 0 && a.shape[0] <= 1)) in.fail(at + ".shape", "a cone's or a shaft's is over 0 and up to 1");
      if ((a.one_way() || a.kind == Density::Kind::Point) && a.covers) in.fail(at + ".covers", "a cone, a shaft and a point are light");
      if (a.pose.empty()) in.fail(at + ".pose", "absent");
      if (!(a.amount >= 0) || !std::isfinite(a.amount)) in.fail(at + ".amount", "is no amount");
      for (const float v : {a.color[0], a.color[1], a.color[2]})
        if (!(v >= 0) || !std::isfinite(v)) in.fail(at + ".color", "is no light");
    }
    for (std::size_t k = 0; k < t.lines.size(); ++k) {
      const Lines& l = t.lines[k];
      const std::string at = "tier1.lines[" + std::to_string(k) + "]";
      if (!l.places || l.places->ask->placing || !l.rows) in.fail(at + ".places", "lines without points");
      for (std::uint32_t v = 0; v < Lines::kOf; ++v) {
        const auto& work = v < Lines::Line ? l.places : l.looks;
        if (l.values[v] == Lines::kNone ? v == Lines::Place : !work || l.values[v] >= work->ask->plan.wanted.size())
          in.fail(at + ".values[" + std::to_string(v) + "]", "is no value of its work");
      }
      if (l.looks && l.looks->steps != 1) in.fail(at + ".looks", "are of the frame's instant alone");
      if ((l.values[Lines::Color] == Lines::kNone) != (l.color_width == 0) || (l.color_width && l.color_width != 3 && l.color_width != 4))
        in.fail(at + ".color_width", "is not its colour's");
      if (l.values[Lines::Light] != Lines::kNone && l.domain == schema::RadiometricDomain::DisplayReferred) in.fail(at + ".values", "a light on what is drawn");
      if (l.dots && l.closed) in.fail(at + ".closed", "dots are joined to nothing");
      if (l.pose.empty()) in.fail(at + ".pose", "absent");
      if (l.part.empty()) in.fail(at + ".part", "absent");
      if (!(l.width > 0) || !std::isfinite(l.width)) in.fail(at + ".width", "is no width");
      if (!(l.opacity > 0 && l.opacity <= 1)) in.fail(at + ".opacity", "is not over 0 and up to 1");
      if (!(l.blur >= 0 && l.blur <= 1)) in.fail(at + ".blur", "is not from 0 to 1");
      if (!(l.most_smear >= 0) || !std::isfinite(l.most_smear)) in.fail(at + ".most_smear", "is no length");
      for (const float v : l.color)
        if (!(v >= 0) || !std::isfinite(v)) in.fail(at + ".color", "is no light");
      in.rows(at, l.places), in.rows(at, l.looks);
      if (l.copied) in.rows(at, l.copied->places);
      for (const float v : l.glow_color)
        if (!(v >= 0) || !std::isfinite(v) || (v > 0 && l.glow != schema::LineGlow::Stated)) in.fail(at + ".glow_color", "is no light, or of a glow that states none");
      if (l.glow == schema::LineGlow::None ? l.glow_size != 0 || l.glow_strength != 0
                                           : !(l.glow_size > 0 && l.glow_strength > 0) || !std::isfinite(l.glow_size + l.glow_strength))
        in.fail(at + ".glow", "is of no size or strength, or there is none and it says of one");
      if (l.copied && (!l.copied->places || !l.copied->places->ask->placing || l.copied->below.empty())) in.fail(at + ".copied", "copies without places");
    }
    for (std::size_t k = 0; k < t.lamps.size(); ++k)  // which a snapshot has no place for
      for (const LampValue& v : t.lamps[k].value.values)
        if (t.lamps[k].kind != schema::LightKind::Rectangle && v.place != Mat4{})
          in.fail("tier1.lamps[" + std::to_string(k) + "].values", "a place on a lamp that is no Rectangle");
        else if (t.lamps[k].kind != schema::LightKind::Ball && (v.at != Vec3{} || v.radius != 0 || v.angle != 0 || v.softness != 0 || !t.lamps[k].stands_in.empty()))
          in.fail("tier1.lamps[" + std::to_string(k) + "].values", "what a Ball has on a lamp that is none");
    if (!t.lamps_of.empty() || !t.draw_lamps.empty()) {
      std::uint64_t shadowless = 0;
      for (std::size_t k = 0; k < t.lamps.size(); ++k) shadowless |= std::uint64_t(!t.lamps[k].casts_shadows) << k;
      const auto lit = [&](std::size_t k) { return (k < t.draw_count ? t.draw(std::uint32_t(k)).domain : t.cards[k - t.draw_count].domain) == schema::RadiometricDomain::SceneReferred; };
      const auto throws = [&](std::size_t k) { return k < t.draw_count && t.draw(std::uint32_t(k)).casts_shadows; };
      if (t.draw_lamps.empty() || t.lamps_of.size() != t.draw_count + t.cards.size()) in.fail("tier1.lamps_of", "not one for each draw and card, or of no row");
      else if (const char* why = ir::reach_problem(t.draw_lamps, t.lamps_of, t.lamps.size(), shadowless, lit, throws)) in.fail("tier1.draw_lamps", why);
    }
    for (std::size_t k = 0; k < t.cards.size(); ++k) {
      const Card& c = t.cards[k];
      const std::string at = "tier1.cards[" + std::to_string(k) + "]";
      if (!c.content) {
        in.fail(at + ".draws", "a card with no content section");
        continue;
      }
      for (std::size_t j = 0; j < c.content->draws.size(); ++j) {
        const std::string dj = at + ".draws[" + std::to_string(j) + "]";
        in.draw2(dj, c.content->draws[j]);
        if (c.content->draws[j].place != Place::Direct)  // the card's plane places them (D18)
          in.fail(dj + ".place", "a card's draw is direct; it holds kind " +
                                     std::to_string(unsigned(c.content->draws[j].place)));
      }
      in.check(at + ".draws", c.content->hash, card_content_hash(c.content->draws, c.content->groups), "content hash");
      if (!c.content->groups.empty()) {
        std::vector<const Draw2*> order;
        for (const Draw2& x : c.content->draws) order.push_back(&x);
        OverlayStep s;
        s.draws = order, s.groups = c.content->groups;
        in.groups(at, s);
      }
      if (const auto& l = c.layer) in.layer(at + ".layer", *l);
      in.check(at, c.leaf, card_leaf(c), "leaf");
    }
    if (light_steps(t))
      in.check("tier1", t.hash, scene3_hash(t), "hash");
    else
      in.fail("tier1", "its lights do not name their values at the same shutter steps");
  }
  for (std::size_t k = 0; k < d.world.size(); ++k) {
    in.world("world[" + std::to_string(k) + "]", d.world[k]);
    if (d.world[k].leans && !(d.scene3 && std::ranges::any_of(d.scene3->cards, [&](const Card& c) { return c.layer && !c.layer->ground && c.layer->rank == d.world[k].rank; })))
      in.fail("world[" + std::to_string(k) + "].leans", "without its card");
  }
  for (std::size_t k = 0; k < d.effects.size(); ++k) in.shader("effects[" + std::to_string(k) + "]", d.effects[k].get(), Integrity::For::Effect);
  if (d.finish) {
    if (const OverlayStep* s = d.finish->fixed.get()) {
      for (std::size_t j = 0; j < s->draws.size(); ++j)
        if (s->draws[j]) in.draw2("finish.fixed.draws[" + std::to_string(j) + "]", *s->draws[j]);
      in.check("finish.fixed.list", s->list, overlay_list_hash(s->draws), "list hash");
      in.check("finish.fixed", s->hash, step_hash(*s), "hash");
      in.groups("finish.fixed", *s);
      if (s->header || s->over_scene || std::ranges::any_of(s->draws, [](const Draw2* x) { return x->place == Place::InView; }))
        in.fail("finish.fixed", "holds what the camera moves, or is said to lie over 3D");
    }
    in.check("finish", d.finish->hash, finish_hash(*d.finish), "hash");
  }
  std::vector<Hash> steps;
  bool steps_whole = true;
  const bool based = needs_base(d);
  for (std::size_t k = 0; k < d.overlay.size(); ++k) {
    const std::string at = "overlay.steps[" + std::to_string(k) + "]";
    const OverlayStep* s = d.overlay[k].get();
    if (!s) {
      in.fail(at, "absent");
      steps_whole = false;
      continue;
    }
    if (bool(s->base) != based)
      in.fail(at + ".base", based ? "absent in a frame without 3D that blends" : "present in a frame that has 3D or does not blend");
    else if (based && d.view && *s->base != d.view->background)
      in.fail(at + ".base", "is not the view's background");
    bool whole = true;
    for (std::size_t j = 0; j < s->draws.size(); ++j) {
      if (!s->draws[j]) {
        in.fail(at + ".draws[" + std::to_string(j) + "]", "absent");
        whole = false;
        continue;
      }
      in.draw2(at + ".draws[" + std::to_string(j) + "]", *s->draws[j], d.overlay_above ? std::numeric_limits<float>::max() : 1);
    }
    if (whole) {
      in.check(at + ".list", s->list, overlay_list_hash(s->draws), "list hash");
      in.check(at, s->hash, step_hash(*s), "hash");
      if (s->above != d.overlay_above) in.fail(at + ".above", "is not the frame's");
      if (s->over_scene != (has_scene(d) && shows_blurs(*s)))
        in.fail(at + ".over_scene", s->over_scene ? "set without a blurred picture over 3D" : "absent under a blurred picture over 3D");
    }
    in.groups(at, *s);
    for (std::size_t j = 0; j < s->draws.size(); ++j)
      if (s->draws[j] && s->draws[j]->place == Place::InView && !s->header)
        in.fail(at + ".draws[" + std::to_string(j) + "]", "a draw in view in a step with no header");
    // The converse: a header over a step with no draw in view would key a camera nothing shows.
    if (s->header && std::none_of(s->draws.begin(), s->draws.end(),
                                  [](const Draw2* d) { return d && d->place == Place::InView; }))
      in.fail(at + ".header", "a header over a step with no draw in view");
    steps_whole = steps_whole && whole;
    steps.push_back(s->hash);
  }
  // The step count and the stored-once rule, on the description's own step hashes: composing
  // (to_snapshot) stores once the steps it makes equal, so the snapshot's check would not see a
  // description that broke either. Steps with distinct hashes that compose equal stay valid.
  ir::Diagnostics counted;
  Integrity count(counted);
  const std::size_t n = d.overlay.size();
  const bool layers = !d.world.empty() || (d.scene3 && std::ranges::any_of(d.scene3->cards, [](const Card& c) { return c.layer.has_value(); }));
  if (n != 1 && layers)
    count.fail("overlay.steps", std::to_string(n) + " entries in a frame with a layer in the world, which has one instant");
  else if (n != 1 && n != shutter_steps)
    count.fail("overlay.steps", std::to_string(n) + " entries; a per-step vector holds 1, or " +
                                 std::to_string(shutter_steps) + " (the preset's shutter steps) when the steps differ");
  else if (n > 1 && steps_whole && std::all_of(steps.begin() + 1, steps.end(), [&](const Hash& h) { return h == steps[0]; }))
    count.fail("overlay.steps", std::to_string(n) + " bit-identical entries; store them once (one frame has one encoding)");
  if (d.view && d.scene3 && steps_whole)
    in.check("digest", d.digest, sections_digest(d.view->hash, d.scene3->hash, steps, nullptr, d.view->look, d.effects, d.world, d.finish.get(), d.above_white), "sections digest");
  // No snapshot holds what is newer than it in 3D (bridge.cpp).
  const bool held = !d.scene3 || std::ranges::none_of(d.scene3->runs, [](const Scene3::Placed& p) { return p.run->sampled || p.run->copied || p.run->images; });
  if (out.items().empty() && held) {  // else the snapshot would read what is absent or misnamed
    FrameDescription bare = d;  // a snapshot has no pictures yet: a colour of each one's own stands for it
    const auto plain = [](std::shared_ptr<const OverlayStep>& step) {
      if (std::none_of(step->draws.begin(), step->draws.end(), [](const Draw2* x) { return needs_pictures(*x) || x->rest; })) return;
      auto block = std::make_shared<std::vector<Draw2>>();
      std::vector<const Draw2*> order;
      block->reserve(step->draws.size());
      for (const Draw2* x : step->draws) {
        Draw2& s = block->emplace_back(*x);
        order.push_back(&s);
        if (!needs_pictures(*x) && !x->rest) continue;
        const Hash own = draw2_hash(*x);
        s.paint = PaintKind::Solid;
        s.color = {float(own.bytes[0]) / 255, float(own.bytes[1]) / 255, float(own.bytes[2]) / 255, x->color[3]};
        s.picture = nullptr, s.gradient = nullptr, s.field = nullptr, s.form = nullptr, s.edge = nullptr, s.rest = nullptr;
        if (x->geometry.kind == GeometryRef::Kind::Whole) s.geometry = GeometryRef::generated(make_path32({}, {}));
      }
      auto stand = make_overlay_step(std::move(order), {std::shared_ptr<const void>(std::move(block))}, step->header);
      if (step->base) stand = with_base(std::move(stand), *step->base);
      step = with_groups(std::move(stand), step->groups);
    };
    for (auto& step : bare.overlay) plain(step);
    for (SeenLayer& l : bare.world)
      if (l.content) plain(l.content);  // one that leans has its drawing in its card
    const auto apart = [](const Card& c) { return std::ranges::any_of(c.content->draws, [](const Draw2& x) { return needs_pictures(x) || x.rest; }); };
    if (bare.scene3 && std::ranges::any_of(bare.scene3->cards, apart)) {
      auto scene = std::make_shared<Scene3>(*bare.scene3);
      for (Card& c : scene->cards) {
        if (!apart(c)) continue;
        std::vector<const Draw2*> order;
        for (const Draw2& x : c.content->draws) order.push_back(&x);
        std::shared_ptr<const OverlayStep> step = make_overlay_step(std::move(order), {}, std::nullopt);
        plain(step);
        std::vector<Draw2> shown;
        for (const Draw2* x : step->draws) shown.push_back(*x);
        c.content = make_card_content(std::move(shown), c.content->groups);
      }
      bare.scene3 = std::move(scene);
    }
    if (bare.finish && bare.finish->fixed) {
      Finish f = *bare.finish;
      plain(f.fixed);
      bare.finish = std::make_shared<const Finish>(std::move(f));
    }
    if (!d.scene3->densities.empty() || !d.scene3->lines.empty()) {  // nor has it densities or lines: an empty card in the place of each
      auto scene = std::make_shared<Scene3>(*bare.scene3);
      const auto stand = [&](const auto& a) {
        Card& c = scene->cards.emplace_back();
        for (const Pose& p : a.pose) c.plane.push_back(seen_from(p, d.scene3->origin));
        // As light where the view develops light because of them, which gives it its look: a line that is drawn may have a glow.
        c.domain = d.scene3->develops() ? schema::RadiometricDomain::SceneReferred : a.domain;
        c.content = std::make_shared<const CardContent>(), c.entity = a.entity;
        if (!scene->lamps_of.empty()) scene->lamps_of.push_back(0);
      };
      std::ranges::for_each(d.scene3->densities, stand);
      std::ranges::for_each(d.scene3->lines, stand);
      bare.scene3 = std::move(scene);
    }
    ir::Diagnostics snap = ir::validate_snapshot(to_snapshot(bare), shutter_steps, ir::SnapshotChecks::Full);
    std::swap(out, snap);
  }
  for (const ir::Diagnostic& c : counted.items())  // once, when the snapshot said it too
    if (std::none_of(out.items().begin(), out.items().end(), [&](const ir::Diagnostic& o) { return o.message == c.message; }))
      out.add(*c.code, c.message);
  return out;
}

std::vector<std::shared_ptr<const ShaderCall>> material_calls(const Scene3& s) {
  std::vector<std::shared_ptr<const ShaderCall>> all;
  std::set<Hash> had;
  for (const Scene3::Placed& p : s.runs)
    if (p.run->shaded)
      for (const Draw3& d : p.run->draws)
        if (d.shader && had.insert(d.shader->hash).second) all.push_back(d.shader);
  return all;
}
std::vector<std::shared_ptr<const ShaderCall>> space_calls(const Scene3& s) {
  std::vector<std::shared_ptr<const ShaderCall>> all;
  std::set<Hash> had;
  for (const Density& d : s.densities)
    if (d.shader && had.insert(d.shader->hash).second) all.push_back(d.shader);
  return all;
}

std::vector<FrameTexture> kernel_fields(const Scene3& s) {
  std::vector<FrameTexture> all;
  std::set<Hash> had;
  const auto take = [&](const std::vector<FrameTexture>& textures) {
    for (const auto& t : textures)
      if (had.insert(texture_hash(t)).second) all.push_back(t);
  };
  const auto rows = [&](const std::shared_ptr<const eval::RowWork>& w) {
    if (w && w->textures) take(*w->textures);
  };
  for (const Scene3::Placed& p : s.runs)
    if (p.run->formula || p.run->copied)
      for (const Draw3& d : p.run->draws) {
        take(d.kernel.textures);
        if (d.copied) rows(d.copied->places), rows(d.copied->looks);
      }
  for (const auto& l : s.lines) {
    rows(l.places), rows(l.looks);
    if (l.copied) rows(l.copied->places);
  }
  return all;
}

std::vector<std::shared_ptr<const ShaderCall>> paint_calls(const FrameDescription& d) {
  std::vector<std::shared_ptr<const ShaderCall>> all;
  std::set<Hash> had;
  const auto of = [&](const std::shared_ptr<const OverlayStep>& step) {
    if (!step) return;
    for (const Draw2* x : step->draws)
      if (const ShaderUse* u = shader_of(*x); u && had.insert(u->call->hash).second) all.push_back(u->call);
  };
  for (const SeenLayer& l : d.world) of(l.content);
  for (const auto& step : d.overlay) of(step);
  return all;
}

}  // namespace palladion::scene
