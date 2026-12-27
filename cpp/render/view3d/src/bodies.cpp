#include "palladion/render/view3d/bodies.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>

#include "palladion/ir/light_colour.h"
#include "cloud_record.h"
#include "palladion/render/view3d/cloud_shade.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/hashes.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace clouds {
namespace {
constexpr double kHeads = 6;  // cloud.slang's CLOUD_HEADS
constexpr float kSoft = .1f;  // in billows: the least depth over which a cloud comes to its whole thickness
}  // namespace
bool lights(const scene::Scene3& s) {
  return std::ranges::any_of(s.densities, [](const Density& d) { return d.kind == Density::Kind::Cloud && d.lit; });
}
Chosen chosen(const scene::Scene3& s, U step) {
  Chosen out;
  const auto much = [&](const scene::Lamp* l) {
    const auto& v = l->value.at(step);
    return std::max({v.color[0], v.color[1], v.color[2]}) * v.strength;
  };
  std::uint64_t asked = 0;
  for (const Density& d : s.densities)
    if (d.kind == Density::Kind::Cloud && d.lit) asked |= d.lamps;
  for (const auto& l : s.lamps)
    if (much(&l) > 0 && asked >> (&l - s.lamps.data()) & 1) (l.kind == schema::LightKind::Directional ? out.suns : out.panels).push_back(&l);
  const auto more = [&](const auto* a, const auto* b) { return much(a) > much(b); };
  std::ranges::stable_sort(out.suns, more), std::ranges::stable_sort(out.panels, more);
  for (std::size_t k = kSuns; k < out.suns.size(); ++k) out.panels.insert(out.panels.begin() + std::ptrdiff_t(k - kSuns), out.suns[k]);
  if (out.suns.size() > kSuns) out.suns.resize(kSuns);
  if (out.panels.size() > kPanels) out.panels.resize(kPanels);
  return out;
}
CloudRecord record_of(const Density& d, const CloudAtlas::Grid& g, const std::array<std::array<double, 4>, 3>& in, const CloudLights& all, const CloudLights::Grid* lit) {
  CloudRecord r{};
  auto colour = d.color;
  if (d.domain != schema::RadiometricDomain::DisplayReferred) ir::turn_to_light(colour);
  for (std::size_t k = 0; k < 3; ++k) {
    for (std::size_t j = 0; j < 4; ++j) r.own[k][j] = float((in[k][j] - (j == 3 ? g.low[k] : 0)) / g.cell);
    r.colour[k] = float(colour[k]), r.cells[k] = g.cells[k], r.seed[k] = g.cloud->seed[k];
    if (g.cloud->billow > 0) r.seed[k] = float(kHeads * r.seed[k] + g.low[k] / g.cloud->billow);  // the noise stands in the cloud's space, not in its grid
  }
  r.thick = d.amount, r.per_row = g.per_row, r.at[0] = g.x, r.at[1] = g.y;
  if (g.cloud->billow > 0) r.billows = float(g.cell / g.cloud->billow), r.soft = std::max(g.cloud->soft / g.cloud->billow, kSoft), r.floor = std::max(float((g.cloud->floor - g.low[2]) / g.cell), -1e4f), r.moods = std::isfinite(g.cloud->floor) || g.cloud->torn > 0 || std::ranges::any_of(g.cloud->balls, [](const auto& b) { return b.torn > 0 || b.thin < 1; }), r.moods |= 2 * g.comes;
  if (lit) {
    std::ranges::copy(lit->cells, r.lit), r.moods |= lit->across << 16;
    r.lit_per_row = lit->per_row, r.lit_at[0] = lit->x, r.lit_at[1] = lit->y, r.suns = all.suns, r.lit_rows = all.rows, r.level = 1;
  }
  return r;
}
}  // namespace clouds
namespace {
using namespace graph;
using namespace clouds;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute;

const FrameData& data_of(const void* frame) {
  const auto* v = regions::FrameContext::from(frame).producers.view.get();
  if (!v) throw std::invalid_argument("bodies: the frame has no 3D view");
  return *v;
}

// ---- engine.clouds.shape ----
constexpr U kGroup = 8;
struct BallRecord {  // cloud_shape.slang's
  float at[3], radius, flat, lumps, torn, thin, sheet, moved[3];
};
static_assert(sizeof(BallRecord) == 48);
struct FormRecord {
  U cells[3], per_row, at[2], count;
  float blend, low[3], lump, seed[3], billow, wind[2], floor, high, torn;
  U based, pad[2];
};
static_assert(sizeof(FormRecord) == 96);
struct ShapePush {
  Bytes head, balls, noise, linear, form, mood, moved;
};
static_assert(sizeof(ShapePush) == shaders::push::cloud_shape::g::size);
enum ShapeComponent : U { FormPicture, MoodPicture, MovedPicture };  // the last of a frame in which a cloud grows

Sizes shape_sizes(const SizeContext& c) {
  Sizes s;
  const scene::Scene3& scene = *data_of(c.frame).source->scene3;
  if (c.nodes.front()->params[0].hash != scene::cloud_shapes_hash(scene)) {
    s.error = "the clouds' shapes are not the frame's";
    return s;
  }
  const CloudAtlas atlas = cloud_atlas(scene);
  Bytes balls = 0, asked = 0;
  for (const auto& g : atlas.grids) balls += g.cloud->balls.size(), asked += g.cloud->balls.size() * Bytes(g.cells[0]) * g.cells[1] * g.cells[2];
  s.slots = {atlas.grids.size() * sizeof(FormRecord) + balls * sizeof(BallRecord)};
  s.counts = {{"balls", asked, std::nullopt}};
  return s;
}
void shape_cpu(const CpuContext& c) {
  const CloudAtlas atlas = cloud_atlas(*data_of(c.frame).source->scene3);
  std::byte* to = c.stream[0].data();
  for (const auto& g : atlas.grids) {
    const scene::Cloud& of = *g.cloud;
    FormRecord f{};
    std::ranges::copy(g.cells, f.cells), f.per_row = g.per_row, f.at[0] = g.x, f.at[1] = g.y, f.count = U(of.balls.size());
    f.blend = float(g.blend / g.cell), f.lump = float(of.lump / g.cell), f.billow = float(of.billow / g.cell), f.torn = of.torn;
    for (std::size_t k = 0; k < 3; ++k) f.low[k] = float(g.low[k] / g.cell), f.seed[k] = of.seed[k];
    f.wind[0] = of.wind[0], f.wind[1] = of.wind[1];
    const double floor = std::max(double(of.floor), g.low[2] - 1e3 * (g.top - g.low[2]));
    f.floor = float((floor - g.low[2]) / g.cell), f.high = float((g.top - floor) / g.cell), f.based = std::isfinite(of.floor);
    std::memcpy(to, &f, sizeof f), to += sizeof f;
  }
  for (const auto& g : atlas.grids)
    for (const auto& b : g.cloud->balls) {
      const auto in = [&](std::size_t k) { return float((double(b.at[k]) - g.low[k]) / g.cell); };
      const double radius = g.cloud->wide(b);
      const BallRecord r{{in(0), in(1), in(2)}, float(radius / g.cell), b.flat, b.lumps, b.torn, b.thin, b.sheet, {float(b.moved[0] / g.cell), float(b.moved[1] / g.cell), float(b.moved[2] / g.cell)}};
      std::memcpy(to, &r, sizeof r), to += sizeof r;
    }
}
void shape_record(RecordContext& c) {
  const CloudAtlas atlas = cloud_atlas(*data_of(c.frame).source->scene3);
  auto* e = c.open();
  if (!e) return;
  ShapePush push{e->address(c.uses[0][0]), 0, e->handle(c.uses[2][0]), data_of(c.frame).smooth(), e->handle(c.uses[1][FormPicture]), e->handle(c.uses[1][MoodPicture]), c.uses[1].size() > MovedPicture ? e->handle(c.uses[1][MovedPicture]) : 0};
  push.balls = push.head + atlas.grids.size() * sizeof(FormRecord);
  for (const auto& g : atlas.grids) {
    e->dispatch(c.pipelines[g.comes], &push, sizeof push, (g.cells[0] + kGroup - 1) / kGroup, (g.cells[1] + kGroup - 1) / kGroup, (g.cells[2] + kGroup - 1) / kGroup);
    push.head += sizeof(FormRecord), push.balls += g.cloud->balls.size() * sizeof(BallRecord);
  }
  e->end();
}

// ---- what a kernel knows of clouds and of the light on them (cloud.slang) ----
struct Lamps {
  float overhead[3];
  U suns;
  float horizon[3];
  U panels;
  float ground[3];
  U pad0;
  float fill[3];
  U pad1;
  float lean[3];
  U pad2;
  float sun_at[kSuns][4], sun_light[kSuns][4], panel_at[kPanels][4], panel_way[kPanels][4], panel_light[kPanels][4];
};
static_assert(sizeof(Lamps) == 336);

// Those of them that are not a cloud's: a bit for each sun, and then for each panel.
U not_its_own(const scene::Scene3& s, const Chosen& lamps, const Density& d) {
  U out = 0;
  const auto mark = [&](const auto& of, std::size_t first) {
    for (std::size_t k = 0; k < of.size(); ++k) out |= U(~d.lamps >> (of[k] - s.lamps.data()) & 1) << (first + k);
  };
  mark(lamps.suns, 0), mark(lamps.panels, kSuns);
  return out;
}
// In a world that begins at `middle`, in units of what comes back: the brightest of them, so that halves hold all of it.
double put_lamps(const scene::Scene3& s, U step, const std::array<double, 3>& middle, Lamps& to) {
  const Chosen lamps = chosen(s, step);
  const auto& sky = s.sky.at(step);
  const auto& fill = s.fill.at(step);
  struct Of {
    std::array<double, 3> at{}, way{}, light{};
    double area = 0;
    double sides = 0;   // cloud.slang's panelWay.w
    double inner = 0;   // of a ball's cone, a cosine
  };
  std::vector<Of> suns, panels;
  const auto light = [](const ir::LampValue& v, double by) { return std::array<double, 3>{v.color[0] * v.strength * by, v.color[1] * v.strength * by, v.color[2] * v.strength * by}; };
  for (const auto* l : lamps.suns) {
    const auto& v = l->value.at(step);
    suns.push_back({{v.direction[0], v.direction[1], v.direction[2]}, {}, light(v, 1)});
  }
  for (const auto* l : lamps.panels) {
    const auto& v = l->value.at(step);
    Of o;
    if (l->kind == schema::LightKind::Directional) {
      constexpr double kFar = 1e7;
      for (std::size_t k = 0; k < 3; ++k) o.at[k] = kFar * v.direction[k], o.way[k] = -v.direction[k];
      o.light = light(v, kFar * kFar);
    } else if (l->kind == schema::LightKind::Ball) {
      const auto cone = ir::Cone::of(v.angle, v.softness);
      const auto at = scene::lamp_place(s, v.at.data());
      for (std::size_t k = 0; k < 3; ++k) o.at[k] = at[k] - middle[k], o.way[k] = -double(v.direction[k]);
      o.area = double(v.radius) * v.radius, o.inner = cone.inner, o.sides = 3 + cone.outer;
      o.light = light(v, 1 / (4 * std::numbers::pi));
    } else {  // cpp/render/light: it shines against its third axis, and by the cosine
      double n = 0;
      const auto at = scene::lamp_place(s, v.place.data() + 12);
      for (std::size_t k = 0; k < 3; ++k) o.at[k] = at[k] - middle[k], o.way[k] = -double(v.place[8 + k]), n += o.way[k] * o.way[k];
      for (double& x : o.way) x /= std::sqrt(std::max(n, 1e-300));
      const auto column = [&](std::size_t c) { return std::hypot(double(v.place[4 * c]), double(v.place[4 * c + 1]), double(v.place[4 * c + 2])); };
      o.area = l->width * l->height * column(0) * column(1) / std::numbers::pi, o.sides = l->two_sided;
      o.light = light(v, 1 / (std::numbers::pi * (l->two_sided ? 2 : 1)));
    }
    panels.push_back(o);
  }
  double most = 0;
  const auto take = [&](const auto& v, double by = 1) { for (const auto x : v) most = std::max(most, double(x) * by); };
  take(sky.overhead), take(sky.horizon), take(sky.ground), take(fill.color);
  for (const Of& o : suns) take(o.light);
  for (const Of& o : panels) {  // where the nearest of the clouds stands
    double near = INFINITY;
    for (const Density& d : s.densities)
      if (d.kind == Density::Kind::Cloud && d.lit) {
        const auto& p = pose_at(d, step);
        near = std::min(near, std::hypot(p.at[0] - middle[0] - o.at[0], p.at[1] - middle[1] - o.at[1], p.at[2] - middle[2] - o.at[2]));
      }
    take(o.light, 1 / (near * near + o.area + 1e-12));
  }
  if (!(most > 0)) most = 1;
  const auto put = [](float (&out)[4], const std::array<double, 3>& v, double by, double fourth) {
    for (std::size_t k = 0; k < 3; ++k) out[k] = float(v[k] * by);
    out[3] = float(fourth);
  };
  to = {};
  for (std::size_t c = 0; c < 3; ++c)
    to.overhead[c] = float(sky.overhead[c] / most), to.horizon[c] = float(sky.horizon[c] / most), to.ground[c] = float(sky.ground[c] / most), to.fill[c] = float(fill.color[c] / most), to.lean[c] = 0;
  to.suns = U(suns.size()), to.panels = U(panels.size());
  for (std::size_t k = 0; k < suns.size(); ++k) put(to.sun_at[k], suns[k].at, 1, 0), put(to.sun_light[k], suns[k].light, 1 / most, 0);
  for (std::size_t k = 0; k < panels.size(); ++k) put(to.panel_at[k], panels[k].at, 1, panels[k].area), put(to.panel_way[k], panels[k].way, 1, panels[k].sides), put(to.panel_light[k], panels[k].light, 1 / most, panels[k].inner);
  return most;
}
// ---- engine.clouds.light ----
constexpr U kGroup3 = 4;
constexpr U kGrids = 3;                         // each half as fine as the one before
constexpr std::array kSpreads{4, 6, 6};         // over the finest's blocks, half of them of either kind; between these what goes through the air
constexpr std::array<U, kGrids> kFirst{0, 6, 8};  // and over the coarser ones', before
struct LightHead {
  Lamps lamps;
  U clouds, pad[3];
};
static_assert(sizeof(LightHead) == 352);
struct LightPush {
  Bytes head, work;
  U cloud, colour;
  float one[2], lit[2];
  Bytes form, mood, noise, from, density, linear, to, pairs, moved;
};
static_assert(sizeof(LightPush) == shaders::push::cloud_light::g::size);
enum LightEntry : U { Thick, Pairs, Reach, Coarse, Up, Down, Spread, Cross, First, Look };
constexpr const char* kLightEntries[] = {"csThick", "csPairs", "csReach", "csCoarse", "csUp", "csDown", "csSpread", "csCross", "csFirst", "csLook"};
enum LightSlot : U { LightStream, Work, DensityPairs, PictureA };
enum LightPart : U { LightPicture, ReachPicture };
struct LightStep {
  const char* name;
  LightEntry entry;
  std::optional<U> from, to;  // pictures: own slots; `to` absent: the product's light
  U colour = 0;
};
const std::vector<LightStep>& light_steps() {
  static const std::vector<LightStep> all = [] {
    std::vector<LightStep> out{{"clouds.thick", Thick, {}, {}}, {"clouds.density", Pairs, {}, {}}, {"clouds.reach", Reach, {}, {}}, {"clouds.reach.pairs", Pairs, {}, {}, 1}, {"clouds.coarse", Coarse, {}, {}}};
    for (U grid = 1; grid < kGrids; ++grid) out.push_back({"clouds.up", Up, {}, {}, grid});
    for (U grid = kGrids - 1; grid > 0; --grid) {
      for (U k = 0; k < kFirst[grid]; ++k) out.push_back({"clouds.spread", Spread, {}, {}, 4 * grid + 2 + (k & 1)});
      out.push_back({"clouds.down", Down, {}, {}, grid - 1});
    }
    for (const int spreads : kSpreads) {
      const bool first = out.back().entry != Spread;
      if (!first) out.push_back({"clouds.cross", Cross, {}, {}});
      for (int k = 0; k < spreads; ++k) out.push_back({"clouds.spread", Spread, {}, {}, U(k & 1) + (first ? 2 : 0)});
    }
    out.insert(out.end(), {{"clouds.first", First, {}, PictureA}, {"clouds.look", Look, PictureA, {}}});
    return out;
  }();
  return all;
}
Sizes light_sizes(const SizeContext& c) {
  Sizes s;
  const scene::Scene3& scene = *data_of(c.frame).source->scene3;
  const Node& n = *c.nodes.front();
  const U step = n.params[1].u;
  if (n.params[0].hash != scene::clouds_light_hash(scene, step)) {
    s.error = "the light in the clouds is not the frame's";
    return s;
  }
  const CloudLights lights = cloud_lights(scene, cloud_atlas(scene), step);
  const std::array<U, 2> all{lights.width, lights.height()};
  s.slots = {sizeof(LightHead) + lights.grids.size() * sizeof(CloudRecord), lights.floats * sizeof(float), 0, 0};
  s.extents = {{0, 0}, {0, 0}, all, all};
  s.counts = {{"cells", lights.floats, std::nullopt}};
  return s;
}
void light_cpu(const CpuContext& c) {
  const FrameData& f = data_of(c.frame);
  const scene::Scene3& scene = *f.source->scene3;
  const U step = c.nodes.front()->params[1].u;
  const CloudAtlas atlas = cloud_atlas(scene);
  const CloudLights lights = cloud_lights(scene, atlas, step);
  const auto& first = pose_at(scene.densities[lights.grids.front().density], step).at;
  const std::array<double, 3> middle{first[0], first[1], first[2]};
  LightHead h{};
  put_lamps(scene, step, middle, h.lamps);
  const Chosen lamps = chosen(scene, step);
  h.clouds = U(lights.grids.size());
  std::byte* to = c.stream[0].data();
  std::memcpy(to, &h, sizeof h), to += sizeof h;
  for (const auto& g : lights.grids) {
    const Density& d = scene.densities[g.density];
    const std::size_t at = std::size_t(std::count_if(scene.densities.begin(), scene.densities.begin() + g.density, [](const Density& x) { return x.kind == Density::Kind::Cloud; }));
    auto in = air_inverse(*f.source, d, step);
    for (auto& row : in)
      for (std::size_t j = 0; j < 3; ++j) row[3] += row[j] * (middle[j] - scene.origin[j]);
    CloudRecord r = record_of(d, atlas.grids[atlas.of[at]], in, lights, &g);
    r.moods |= not_its_own(scene, lamps, d) << 4;
    std::memcpy(to, &r, sizeof r), to += sizeof r;
  }
}
void light_record(RecordContext& c) {
  const scene::Scene3& scene = *data_of(c.frame).source->scene3;
  const CloudAtlas atlas = cloud_atlas(scene);
  const CloudLights lights = cloud_lights(scene, atlas, c.nodes.front()->params[1].u);
  const LightStep& s = light_steps()[c.template_index];
  auto* e = c.open();
  if (!e) return;
  LightPush p{};
  p.head = e->address(c.uses[0][0]);
  const Bytes work = e->address(c.uses[1][0]);
  p.one[0] = 1.f / float(atlas.width), p.one[1] = 1.f / float(atlas.height), p.lit[0] = 1.f / float(lights.width), p.lit[1] = 1.f / float(lights.height());
  p.linear = data_of(c.frame).smooth();
  std::size_t use = 2;
  const auto handle = [&](Bytes& to) { to = e->handle(c.uses[use++][0]); };
  if (s.entry == Thick) {
    const auto& shapes = c.uses[use++];
    p.form = e->handle(shapes[FormPicture]), p.mood = e->handle(shapes[MoodPicture]), handle(p.noise);
    if (shapes.size() > MovedPicture) p.moved = e->handle(shapes[MovedPicture]);
  }
  if (s.entry == Reach || s.entry == Coarse || s.entry == Cross || s.entry == Look) handle(p.density), p.form = e->handle(c.uses[use++][FormPicture]);
  if (s.entry == Look) handle(p.from);
  if (s.entry == Pairs) handle(p.pairs);
  if (s.entry == First || s.entry == Look) handle(p.to);
  for (U k = 0; k < lights.grids.size(); ++k) {
    const auto& g = lights.grids[k];
    p.cloud = k, p.work = work + g.work * sizeof(float);
    std::array<U, 3> n = g.cells;
    if (s.entry == Coarse || s.entry == Cross || s.entry == Up || s.entry == Down || s.entry == Spread) {
      const U grid = s.entry == Spread ? s.colour >> 2 : s.entry == Up || s.entry == Down ? s.colour : 0;
      for (U& x : n) x = (x + (2u << grid) - 1) >> (grid + 1);
    }
    if (s.entry == Spread)
      for (std::size_t a = 0; a < 3; ++a) n[a] = (n[a] + (a ? 7 : 15)) / (a ? 8 : 16);
    else
      for (U& x : n) x = (x + kGroup3 - 1) / kGroup3;
    const bool suns = s.entry == Pairs && s.colour;
    for (U sun = 0; sun < (suns ? lights.suns : 1); ++sun) {
      p.colour = s.colour + sun;
      e->dispatch(c.pipelines[s.entry], &p, sizeof p, n[0], n[1], n[2]);
    }
  }
  e->end();
}

// ---- engine.bodies ----
constexpr U kPerRow = 64;  // bodies.slang's
struct WalkHead {
  float eye[3];
  U perspective;
  float across[3];
  U clouds;
  float up[3];
  U tiles_across;
  float ahead[3];
  U tiles;
  float scale[2], first[2];
  float least, per;
  U size[2];
  U walked, clouds_at;
  float wide, shown;
  U met_at, pad[3];
};
static_assert(sizeof(WalkHead) == 128);
struct WalkPush {
  Bytes head, places;
  U first, pad;
  float one[2], lit[2];
  Bytes form, reach, mood, noise, light, sent, linear, whole, moved;
};
static_assert(sizeof(WalkPush) == shaders::push::bodies::g::size);

enum Param : U { View, Clouds, Step, Set, Divide, Light };
enum WalkPort : U { Shapes, Noise, Sent, InClouds };
AirPicture picture_of(const FrameData& f) { return {f.width, f.height, 0}; }
template <class Context>
BodyArea area_of(const Context& c) {
  const Node& n = *c.nodes.front();
  auto all = body_areas(*data_of(c.frame).source, picture_of(data_of(c.frame)), n.params[Step].u);
  return std::move(all.at(n.params[Set].u));
}
constexpr Bytes listed(std::size_t tiles) { return (tiles + kPerRow - 1) / kPerRow * kPerRow * sizeof(U); }

Sizes walk_sizes(const SizeContext& c) {
  Sizes s;
  const FrameData& f = data_of(c.frame);
  const Node& n = *c.nodes.front();
  if (n.params[View].hash != f.source->view->hash || n.params[Clouds].hash != scene::clouds_hash(*f.source->scene3) || n.params[Set].u >= body_count(*f.source->scene3)) {
    s.error = "the bodies are not the frame's";
    return s;
  }
  const BodyArea a = area_of(c);
  if (a.width != c.width || a.height != c.height) {
    s.error = "the bodies' picture is " + std::to_string(c.width) + " by " + std::to_string(c.height) + ", and the view's asks for " + std::to_string(a.width) + " by " + std::to_string(a.height);
    return s;
  }
  if (const bool lit = lights(*f.source->scene3); lit != (n.inputs[InClouds][0].from == Input::From::Node) || (lit && n.params[Light].hash != scene::clouds_light_hash(*f.source->scene3, n.params[Step].u)))
    s.error = "the light in the bodies is not the frame's";
  s.slots = {sizeof(WalkHead) + listed(a.list.size()) + a.clouds.size() * sizeof(CloudRecord) + sizeof(Lamps) + (a.of_tile.size() + a.met.size()) * sizeof(U)};
  s.counts = {{"tiles", (a.list.size() + kPerRow - 1) / kPerRow, 1}};
  return s;
}
void walk_cpu(const CpuContext& c) {
  const FrameData& f = data_of(c.frame);
  const scene::Scene3& scene = *f.source->scene3;
  const BodyArea a = area_of(c);
  const U step = c.nodes.front()->params[Step].u;
  const AirSight e = walk_sight(*f.source, picture_of(f), a);
  WalkHead h{};
  const auto put3 = [](float (&to)[3], const std::array<double, 3>& v) { std::ranges::transform(v, to, [](double x) { return float(x); }); };
  put3(h.eye, e.eye), put3(h.across, e.across), put3(h.up, e.up), put3(h.ahead, e.ahead);
  h.perspective = e.perspective;
  h.tiles_across = a.across, h.tiles = a.tiles;
  h.scale[0] = 2.f * float(a.divide) / float(f.width), h.scale[1] = -2.f * float(a.divide) / float(f.height);
  h.first[0] = float(-1 + h.scale[0] / 2 - e.moved[0]), h.first[1] = float(1 + h.scale[1] / 2 - e.moved[1]);
  h.least = a.near, h.per = a.octaves();
  h.size[0] = a.width, h.size[1] = a.height, h.walked = a.walked;
  h.wide = float(2. * a.divide / f.width * std::hypot(e.across[0], e.across[1], e.across[2])), h.shown = a.shown;
  h.clouds = U(a.clouds.size()), h.clouds_at = U((sizeof h + listed(a.list.size())) / sizeof(U));
  h.met_at = h.clouds_at + U((a.clouds.size() * sizeof(CloudRecord) + sizeof(Lamps)) / sizeof(U));
  std::byte* to = c.stream[0].data();
  std::memcpy(to, &h, sizeof h), to += sizeof h;
  std::memset(to, 0xff, listed(a.list.size()));
  std::memcpy(to, a.list.data(), a.list.size() * sizeof(U)), to += listed(a.list.size());
  const CloudAtlas atlas = cloud_atlas(scene);
  const double exposure = 1 / (1.2 * std::exp2(double(f.source->view->exposure_ev100)));  // prepare.cpp's
  const CloudLights lit = cloud_lights(scene, atlas, step);
  Lamps lamps{};
  const double level = lit.grids.empty() ? 0 : put_lamps(scene, step, {scene.origin[0], scene.origin[1], scene.origin[2]}, lamps);
  std::vector<U> which(scene.densities.size());  // of the frame's clouds each is
  U clouds = 0;
  for (std::size_t k = 0; k < which.size(); ++k) which[k] = clouds, clouds += scene.densities[k].kind == Density::Kind::Cloud;
  for (const Density* const one : a.clouds) {
    const Density& d = *one;
    const U k = which[std::size_t(one - scene.densities.data())], own = lit.grids.empty() ? CloudLights::kNone : lit.of[k];
    CloudRecord r = record_of(d, atlas.grids[atlas.of[k]], air_inverse(*f.source, d, step), lit, own == CloudLights::kNone ? nullptr : &lit.grids[own]);
    const double shown = d.domain == schema::RadiometricDomain::DisplayReferred ? 1. : exposure;
    if (d.lit) r.level = float(level * shown);
    else for (float& v : r.colour) v = float(v * shown);
    std::memcpy(to, &r, sizeof r), to += sizeof r;
  }
  std::memcpy(to, &lamps, sizeof lamps), to += sizeof lamps;
  std::memcpy(to, a.of_tile.data(), a.of_tile.size() * sizeof(U)), to += a.of_tile.size() * sizeof(U);
  if (!a.met.empty()) std::memcpy(to, a.met.data(), a.met.size() * sizeof(U));
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += c.stream[0].size();
}
void walk_record(RecordContext& c) {
  const FrameData& f = data_of(c.frame);
  auto* e = c.open();
  if (!e) return;
  const CloudAtlas atlas = cloud_atlas(*f.source->scene3);
  const CloudLights lit = cloud_lights(*f.source->scene3, atlas, c.nodes.front()->params[Step].u);
  const auto& out = c.uses[1];
  WalkPush push{e->address(c.uses[0][0]), e->address(out[BodiesPlaces]), U(c.chunk.begin) * kPerRow, 0,
                {1.f / float(atlas.width), 1.f / float(atlas.height)}, {}, e->handle(c.uses[2][FormPicture]), 0, e->handle(c.uses[2][MoodPicture]), e->handle(c.uses[3][0]), 0, e->handle(c.uses[4][0]), f.smooth(), e->handle(out[BodiesWhole]), c.uses[2].size() > MovedPicture ? e->handle(c.uses[2][MovedPicture]) : 0};
  if (!lit.grids.empty()) {
    push.lit[0] = 1.f / float(lit.width), push.lit[1] = 1.f / float(lit.height());
    push.light = e->handle(c.uses[5][LightPicture]), push.reach = e->handle(c.uses[5][ReachPicture]);
  }
  if (c.chunk.end > c.chunk.begin) e->dispatch(c.pipelines[0], &push, sizeof push, kPerRow, U(c.chunk.end - c.chunk.begin));
  e->end();
}

void add(Registry& r, NodeKind kind, Implementation i) {
  std::string error;
  const std::string id = kind.id;
  i.kind = id, i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  if (!r.add_kind(std::move(kind), &error) || !r.add_implementation(i, &error) || !std::ranges::all_of(i.classes, [&](auto cls) { return r.prefer(id, cls, {i.id}, &error); }))
    throw std::logic_error("register_bodies: " + error);
}
ParamDecl param(const char* name, ParamType type, bool shape = false) {
  ParamDecl p;
  p.name = name, p.type = type, p.shape = shape;
  return p;
}
constexpr U kWide = 4096, kMostSide = 16384, kMostAlong = 160;  // of pictures that hold grids, in texels; and of a cloud of soft balls, in cells
constexpr double kMostCells = 3.5e6, kLeastCells = 2.5e4, kLongest = 480, kFinest = .25;  // of one form; and of a billow, below which there is nothing to see
// Puts a form into the atlas, below those that are there: how long its cells are, how many it has, and where.
void lay(CloudAtlas& out, CloudAtlas::Grid& g, const std::array<double, 3>& lo, const std::array<double, 3>& hi, double least, double most) {
  const double longest = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]});
  g.cell = g.cloud->lump > 0 ? std::max({kFinest * g.cloud->billow, std::cbrt((hi[0] - lo[0]) * (hi[1] - lo[1]) * (hi[2] - lo[2]) / most), longest / kLongest}) : std::clamp(least / 8, longest / kMostAlong, longest / 32);
  if (g.travels) {  // the cells lie on one lattice, of a few lengths, wherever its box is by now: else the light and the heads would crawl
    const double fine = kFinest * g.cloud->billow;
    g.cell = fine * std::exp2(std::ceil(4 * std::log2(g.cell / fine) - 1e-6) / 4);
    for (std::size_t k = 0; k < 3; ++k) {
      const double first = std::floor(lo[k] / g.cell) - 1;
      g.low[k] = first * g.cell, g.cells[k] = U(std::ceil(hi[k] / g.cell) + 1 - first);
    }
  } else for (std::size_t k = 0; k < 3; ++k) {  // a cell around it that is empty
    g.cells[k] = U(std::ceil((hi[k] - lo[k]) / g.cell - 1e-6)) + 2;
    g.low[k] = .5 * (lo[k] + hi[k]) - .5 * g.cells[k] * g.cell;
  }
  g.per_row = std::clamp(kWide / g.cells[0], 1u, g.cells[2]);
  g.x = 0, g.y = out.height;
  out.width = std::max(out.width, g.per_row * g.cells[0]);
  out.height += (g.cells[2] + g.per_row - 1) / g.per_row * g.cells[1];
}
}  // namespace

CloudAtlas cloud_atlas(const scene::Scene3& s) {
  CloudAtlas out;
  struct Room { std::array<double, 3> lo, hi; double least; };
  std::vector<Room> rooms;
  for (const Density& d : s.densities) {
    if (d.kind != Density::Kind::Cloud) continue;
    const auto same = std::ranges::find_if(out.grids, [&](const auto& g) { return g.cloud->hash == d.cloud->hash; });
    out.of.push_back(U(same - out.grids.begin()));
    if (same != out.grids.end()) continue;
    std::array<double, 3> lo{INFINITY, INFINITY, INFINITY}, hi{-INFINITY, -INFINITY, -INFINITY};
    double least = INFINITY;
    CloudAtlas::Grid g{};
    g.cloud = d.cloud.get(), g.top = -INFINITY;
    const bool goes = std::ranges::any_of(d.cloud->balls, [](const auto& b) { return b.moved != std::array<float, 3>{}; });
    g.comes = d.cloud->billow > 0 && (d.cloud->ages || goes || std::ranges::any_of(d.cloud->balls, [](const auto& b) { return b.sheet > 0; }));
    g.travels = goes && !d.cloud->ages && d.cloud->lump > 0;
    const double lump = d.cloud->lump;
    for (const auto& b : d.cloud->balls) {
      const double radius = d.cloud->wide(b);
      least = std::min(least, radius), g.top = std::max(g.top, b.at[2] + radius * b.flat);
      for (std::size_t k = 0; k < 3; ++k) {
        const double r = k == 2 ? radius * b.flat : radius;
        lo[k] = std::min(lo[k], b.at[k] - r), hi[k] = std::max(hi[k], b.at[k] + r);
      }
    }
    if (d.cloud->billow > 0) {
      if (lump > 0) g.blend = .1 * lump;
      else for (const auto& b : d.cloud->balls) g.blend += .1 * b.radius / double(d.cloud->balls.size());
      const double rim = lump > 0 ? scene::Cloud::kHeads * lump : g.blend;
      for (std::size_t k = 0; k < 3; ++k) lo[k] -= rim, hi[k] += rim;
    }
    if (d.cloud->ages)  // the same box at every age, so that the cells stay where they are
      for (std::size_t k = 0; k < 3; ++k) lo[k] = d.cloud->low[k], hi[k] = d.cloud->high[k];
    lo[2] = std::min(std::max(lo[2], double(d.cloud->floor) - .3 * lump), hi[2] - g.blend);
    rooms.push_back({lo, hi, least}), out.grids.push_back(g);
  }
  // Forms get coarser together, by halves, until there is room for all: so a sky of one more cloud seldom changes the others.
  for (double most = kMostCells;; most /= 2) {
    out.width = out.height = 0;
    for (std::size_t n = 0; n < rooms.size(); ++n) lay(out, out.grids[n], rooms[n].lo, rooms[n].hi, rooms[n].least, most);
    if (out.height <= kMostSide) return out;
    if (most < kLeastCells) throw std::invalid_argument("the clouds of one frame have more different shapes than there is room for");
  }
}

CloudLights cloud_lights(const scene::Scene3& s, const CloudAtlas& atlas, U step) {
  constexpr double kFine = 1.2e7, kHalf = 1.2e8;  // cells of all of them, up to which light is as fine as the forms, and half as fine
  CloudLights out;
  if (!lights(s)) return out;
  const Chosen lamps = chosen(s, step);
  out.suns = U(lamps.suns.size()), out.panels = U(lamps.panels.size());
  // How one stands toward the suns, and how thick it is for its size: what its light follows from.
  struct Stands {
    U form;
    const Density* of;
    std::array<double, 10> how;
  };
  std::vector<Stands> all;
  double cells = 0;
  std::size_t at = 0;
  for (U k = 0; k < s.densities.size(); ++k) {
    const Density& d = s.densities[k];
    if (d.kind != Density::Kind::Cloud) continue;
    const U form = atlas.of[at++];
    out.of.push_back(CloudLights::kNone);
    if (!d.lit) continue;
    const auto& turn = pose_at(d, step).turn;
    Stands one{form, &d, {}};
    double size = 0;
    for (std::size_t c = 0; c < 3; ++c) size = std::max(size, std::hypot(double(turn[4 * c]), double(turn[4 * c + 1]), double(turn[4 * c + 2])));
    for (std::size_t c = 0; c < 9; ++c) one.how[c] = double(turn[c / 3 * 4 + c % 3]) / std::max(size, 1e-300);
    one.how[9] = std::log(std::max(double(d.amount) * size, 1e-300));
    const auto same = std::ranges::find_if(all, [&](const Stands& o) {
      if (out.panels || o.form != form || o.of->lamps != d.lamps || o.of->color != d.color) return false;
      for (std::size_t c = 0; c < one.how.size(); ++c)
        if (std::fabs(o.how[c] - one.how[c]) > 1e-4) return false;
      return true;
    });
    out.of.back() = U(same - all.begin());
    if (same != all.end()) continue;
    const auto& of = atlas.grids[form];
    all.push_back(one), out.grids.push_back({.density = k}), cells += double(of.cells[0]) * of.cells[1] * of.cells[2];
  }
  // Light gets coarser together until there is room for all.
  for (U across = cells <= kFine ? 1 : cells <= kHalf ? 2 : 3;; ++across) {
    out.width = out.rows = 0, out.floats = 0;
    for (std::size_t n = 0; n < out.grids.size(); ++n) {
      CloudLights::Grid& g = out.grids[n];
      const auto& of = atlas.grids[all[n].form];
      g.across = across;
      for (std::size_t a = 0; a < 3; ++a) g.cells[a] = g.across == 1 ? of.cells[a] : of.cells[a] / g.across + 2;
      g.per_row = std::clamp(kWide / g.cells[0], 1u, g.cells[2]);
      g.y = out.rows, g.work = out.floats;
      out.width = std::max(out.width, g.per_row * g.cells[0]), out.rows += (g.cells[2] + g.per_row - 1) / g.per_row * g.cells[1];
      Bytes coarser = 0;
      for (U grid = 0; grid < kGrids; ++grid) coarser += Bytes((g.cells[0] + (2u << grid) - 1) >> (grid + 1)) * ((g.cells[1] + (2u << grid) - 1) >> (grid + 1)) * ((g.cells[2] + (2u << grid) - 1) >> (grid + 1));
      const Bytes many = Bytes(g.cells[0]) * g.cells[1] * g.cells[2];
      out.floats += ((many * (1 + out.suns + (out.panels ? 3 : 0)) + 3) / 4 * 4 + 20 * coarser + 63) / 64 * 64;
    }
    if (out.height() <= kMostSide) return out;
    if (across > 16) throw std::invalid_argument("the clouds of one frame that are lit are more than there is room for");
  }
}

std::array<Input, 2> add_cloud_shapes(GraphBuilder& b, const scene::Scene3& s, const CloudAtlas& atlas) {
  const Input noise = Input::of(b.add(kCloudNoise, {}));
  const bool grows = std::ranges::any_of(atlas.grids, &CloudAtlas::Grid::comes);
  return {Input::of(b.add(grows ? kCloudsGrown : kCloudShapes, {Value::of(scene::cloud_shapes_hash(s)), Value::u32(atlas.width), Value::u32(atlas.height)}, {{noise}})), noise};
}

std::vector<NodeRef> add_bodies(GraphBuilder& b, const scene::FrameDescription& d, U step) {
  const scene::Scene3& s = *d.scene3;
  std::vector<NodeRef> out;
  const auto areas = body_areas(d, {16, 16, 0}, step);  // whose size no kind asks
  if (areas.empty() || areas[0].shader) return out;  // clouds come first
  const CloudAtlas atlas = cloud_atlas(s);
  const auto [shapes, noise] = add_cloud_shapes(b, s, atlas);
  const Input sent = Input::of(b.add(kCloudSent, {}));
  Input in = Input::absent();
  ir::Hash lit{};
  if (lights(s)) {
    const CloudLights all = cloud_lights(s, atlas, step);
    lit = scene::clouds_light_hash(s, step);
    in = Input::of(b.add(kCloudLight, {Value::of(lit), Value::u32(step), Value::u32(all.width), Value::u32(all.height())}, {{shapes}, {noise}}));
  }
  for (U k = 0; k < areas.size() && !areas[k].shader; ++k)
    out.push_back(b.add(kBodies, {Value::of(d.view->hash), Value::of(scene::clouds_hash(s)), Value::u32(areas[k].step), Value::u32(k), Value::u32(areas[k].divide), Value::of(lit)}, {{shapes}, {noise}, {sent}, {in}}));
  return out;
}

namespace {
Component texture(const char* name, gpu::Format format) {
  Component c;
  c.name = name, c.format = format, c.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  return c;
}
}  // namespace
void ensure_bodies_form(Registry& r) {
  if (r.form(kBodiesForm)) return;
  std::string error;
  Component places;
  places.name = "places", places.kind = gpu::SlotKind::Bytes, places.record_bytes = 32, places.defined_by = "whole";
  if (!r.add_form({.id = kBodiesForm, .components = {texture("whole", gpu::Format::RGBA16Float), places}, .rounding = ""}, &error)) throw std::logic_error("ensure_bodies_form: " + error);
}

void register_bodies(Registry& r) {
  ensure_bodies_form(r);
  std::string error;
  const Component form = texture("form", gpu::Format::RG16Float), mood = texture("mood", gpu::Format::RGBA8Unorm);
  if (!r.add_form({.id = kCloudShapesForm, .components = {form, mood}, .rounding = ""}, &error) ||
      !r.add_form({.id = kCloudsGrownForm, .components = {form, mood, texture("moved", gpu::Format::RGBA16Float)}, .rounding = ""}, &error) ||
      !r.add_form({.id = kCloudNoiseForm, .components = {texture("noise", gpu::Format::RGBA8Unorm)}, .rounding = ""}, &error) ||
      !r.add_form({.id = kCloudSentForm, .components = {texture("sent", gpu::Format::R16Float)}, .rounding = ""}, &error) ||
      !r.add_form({.id = kCloudLightForm, .components = {texture("light", gpu::Format::RGBA16Float), texture("reach", gpu::Format::RG16Float)}, .rounding = ""}, &error))
    throw std::logic_error("register_bodies: " + error);
  const auto data = [](Grid grid) {
    Raster raster;
    raster.grid = grid;
    return ProductType{Domain::Data, Structure::PerPixel, graph::Coverage::None, raster};
  };
  NodeKind k;
  k.stage = Stage::Data, k.reuse = Reuse::Shared;
  NodeKind shape = k;
  shape.id = kCloudShapes;
  PortDecl noise_port;
  noise_port.name = "noise";
  shape.inputs = {noise_port};
  shape.params = {param("shapes", ParamType::Hash), param("width", ParamType::U32, true), param("height", ParamType::U32, true)};
  shape.output = [data](const TypeArgs& a) { return data(Grid::extent(a.params[1].u, a.params[2].u)); };
  Implementation i;
  i.id = "clouds.shape";
  i.forms = {kCloudShapesForm, "", {std::vector<std::string>{kCloudNoiseForm}}};
  i.exec.modules = {shaders::cloud_shape()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{shaders::cloud_shape(), "csCloudForm", "clouds.shape"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"balls", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    f.passes = {{"clouds' shapes", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(0), Read, cs}, {SlotRef::output(), Write, cs}, {SlotRef::input(0), Read, cs}}, {}, {}}};
    f.passes[0].cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {{"balls", Cost::Fs::fs(2'000)}}, 32};  // provisional
    return f;
  };
  i.exec.sizes = shape_sizes, i.exec.cpu = shape_cpu, i.exec.record = shape_record;
  NodeKind grown = shape;
  Implementation grows = i;
  add(r, std::move(shape), std::move(i));
  // The same of a frame in which one of them grows, or has a sheet, with how far what is there has come.
  grown.id = kCloudsGrown, grows.id = "clouds.shape.grown", grows.forms.main = kCloudsGrownForm;
  grows.exec.pipelines.push_back(gpu::ComputePipelineDesc{shaders::cloud_shape(), "csCloudGrown", "clouds.shape.grown"});
  add(r, std::move(grown), std::move(grows));
  const std::vector<std::string> shape_forms{kCloudShapesForm, kCloudsGrownForm};

  // Both are made once and stay.
  const auto once = [&](const char* id, const char* form, const char* entry, U width, U height) {
    NodeKind of = k;
    of.id = id;
    of.output = [data, width, height](const TypeArgs&) { return data(Grid::extent(width, height)); };
    Implementation m;
    m.id = entry;
    m.forms = {form, "", {}};
    m.exec.modules = {shaders::cloud_noise()};
    m.exec.pipelines = {gpu::ComputePipelineDesc{shaders::cloud_noise(), entry, entry}};
    m.exec.plan = [entry](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {{entry, gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::output(), Write, cs}}, {}, {}}};
      f.passes[0].cost = Cost{Cost::Fs::fs(20'000'000'000), {}, {}, 1};  // provisional
      return f;
    };
    const bool noise = std::string_view(id) == kCloudNoise;
    m.exec.record = [noise, width, height](RecordContext& c) {
      auto* e = c.open();
      if (!e) return;
      Bytes push[2]{};
      static_assert(sizeof push == shaders::push::cloud_noise::g::size);
      push[noise ? 0 : 1] = e->handle(c.uses[0][0]);
      e->dispatch(c.pipelines[0], push, sizeof push, (width + 7) / 8, (height + 7) / 8);
      e->end();
    };
    add(r, std::move(of), std::move(m));
  };
  once(kCloudNoise, kCloudNoiseForm, "csCloudNoise", 130 * 16, 2 * 130 * 8);  // cloud.slang's
  once(kCloudSent, kCloudSentForm, "csCloudSent", 256, 160);

  PortDecl shape_port;
  shape_port.name = "shapes";
  NodeKind light = k;
  light.id = kCloudLight;
  light.inputs = {shape_port, noise_port};
  light.params = {param("light", ParamType::Hash), param("step", ParamType::U32), param("width", ParamType::U32, true), param("height", ParamType::U32, true)};
  light.output = [data](const TypeArgs& a) { return data(Grid::extent(a.params[2].u, a.params[3].u)); };
  Implementation l;
  l.id = "clouds.light";
  l.forms = {kCloudLightForm, "", {shape_forms, std::vector<std::string>{kCloudNoiseForm}}};
  l.exec.modules = {shaders::cloud_light()};
  for (const char* entry : kLightEntries) l.exec.pipelines.push_back(gpu::ComputePipelineDesc{shaders::cloud_light(), entry, std::string("clouds.") + entry});
  l.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    const auto picture = [](const char* name, gpu::Format format) { return SlotTemplate{name, gpu::SlotKind::Texture, gpu::Memory::Scratch, format, gpu::kTexSampled | gpu::kTexStorage}; };
    f.slots = {{"clouds", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"work"}, picture("density", gpu::Format::RG16Float), picture("light.first", gpu::Format::RGBA16Float)};
    for (const LightStep& s : light_steps()) {
      PassTemplate p;
      p.name = s.name, p.kind = gpu::PassKind::Compute;
      const bool reads = s.entry == Pairs || s.entry == First || s.entry == Look;
      p.uses = {{SlotRef::own(LightStream), Read, cs}, {SlotRef::own(Work), s.entry == Thick ? Write : reads ? Read : ReadWrite, cs}};
      if (s.entry == Thick) p.uses.push_back({SlotRef::input(0), Read, cs}), p.uses.push_back({SlotRef::input(1), Read, cs});
      if (s.entry == Reach || s.entry == Coarse || s.entry == Cross || s.entry == Look) p.uses.push_back({SlotRef::own(DensityPairs), Read, cs}), p.uses.push_back({SlotRef::input(0), Read, cs});
      if (s.from) p.uses.push_back({SlotRef::own(*s.from), Read, cs});
      if (s.entry == Pairs) p.uses.push_back({s.colour ? SlotRef::output(graph::Port::Main, ReachPicture) : SlotRef::own(DensityPairs), Write, cs});
      if (s.entry == First || s.entry == Look) p.uses.push_back({s.to ? SlotRef::own(*s.to) : SlotRef::output(graph::Port::Main, LightPicture), Write, cs});
      p.cost = Cost{Cost::Fs::fs(10'000'000'000), {}, {{"cells", Cost::Fs::fs(s.entry == Spread ? 200 : 2'000)}}, 32};  // provisional
      f.passes.push_back(std::move(p));
    }
    return f;
  };
  l.exec.sizes = light_sizes, l.exec.cpu = light_cpu, l.exec.record = light_record;
  add(r, std::move(light), std::move(l));

  NodeKind walk = k;
  walk.id = kBodies;
  PortDecl sent_port, light_port;
  sent_port.name = "sent", light_port.name = "light", light_port.optional = true;
  walk.inputs = {shape_port, noise_port, sent_port, light_port};
  walk.params = {param("view", ParamType::Hash), param("clouds", ParamType::Hash), param("step", ParamType::U32), param("set", ParamType::U32), param("divide", ParamType::U32, true), param("light", ParamType::Hash)};
  walk.output = [data](const TypeArgs& a) { return data(Grid::frame(1, a.params[Divide].u)); };
  Implementation w;
  w.id = "clouds.walk";
  w.forms = {kBodiesForm, "", {shape_forms, std::vector<std::string>{kCloudNoiseForm}, std::vector<std::string>{kCloudSentForm}, std::vector<std::string>{kCloudLightForm}}};
  w.exec.modules = {shaders::bodies()};
  w.exec.pipelines = {gpu::ComputePipelineDesc{shaders::bodies(), "csWalkBodies", "clouds.walk"}};
  w.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"walk", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    f.passes = {{"walk through clouds", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(0), Read, cs}, {SlotRef::output(), Write, cs}, {SlotRef::input(0), Read, cs}, {SlotRef::input(1), Read, cs}, {SlotRef::input(2), Read, cs}}, {}, {}}};
    if (nodes.front().inputs[InClouds][0].type) f.passes[0].uses.push_back({SlotRef::input(InClouds), Read, cs});
    f.passes[0].cut = CutAxis{"tiles", 1, std::nullopt};
    f.passes[0].cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {{"tiles", Cost::Fs::fs(20'000'000'000)}}};  // provisional: 64 tiles of 64 lines
    return f;
  };
  w.exec.sizes = walk_sizes, w.exec.cpu = walk_cpu, w.exec.record = walk_record;
  w.exec.outputs = [](const SizeContext& c) {
    const BodyArea a = area_of(c);
    return std::vector<std::vector<Bytes>>{{0, a.places() + a.walked * kBodyTileBytes}};
  };
  add(r, std::move(walk), std::move(w));

  register_cloud_shades(r);

  // What a shader draws: a package brings its code, and with it the implementation.
  NodeKind space = k;
  space.id = kSpace;
  PortDecl textures;
  textures.name = "textures", textures.list = true;
  space.inputs = {textures};
  space.params = {param("view", ParamType::Hash), param("of", ParamType::Hash), param("call", ParamType::Hash), param("step", ParamType::U32), param("set", ParamType::U32), param("divide", ParamType::U32, true)};
  space.output = [data](const TypeArgs& a) { return data(Grid::frame(1, a.params[5].u)); };
  if (!r.add_kind(std::move(space), &error)) throw std::logic_error("register_bodies: " + error);
}

}  // namespace palladion::render::view3d
