#include "palladion/render/view3d/bodies.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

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
U not_its_own(const scene::Scene3& s, const Chosen& lamps, const Density& d) {
  U out = 0;
  const auto mark = [&](const auto& of, std::size_t first) {
    for (std::size_t k = 0; k < of.size(); ++k) out |= U(~d.lamps >> (of[k] - s.lamps.data()) & 1) << (first + k);
  };
  mark(lamps.suns, 0), mark(lamps.panels, kSuns);
  return out;
}
Alike alike(const scene::Scene3& s, const CloudAtlas& atlas, U step, bool apart) {
  Alike out;
  for (U k = 0; k < s.densities.size(); ++k) {
    const Density& d = s.densities[k];
    if (d.kind != Density::Kind::Cloud) continue;
    const auto& turn = pose_at(d, step).turn;
    Alike::One one{atlas.of[out.of.size()], k, {}};
    double size = 0;
    for (std::size_t c = 0; c < 3; ++c) size = std::max(size, std::hypot(double(turn[4 * c]), double(turn[4 * c + 1]), double(turn[4 * c + 2])));
    for (std::size_t c = 0; c < 9; ++c) one.how[c] = double(turn[c / 3 * 4 + c % 3]) / std::max(size, 1e-300);
    one.how[9] = std::log(std::max(double(d.amount) * size, 1e-300));
    const auto same = std::ranges::find_if(out.all, [&](const Alike::One& o) {
      const Density& first = s.densities[o.density];
      if (apart || o.form != one.form || first.lit != d.lit || first.lamps != d.lamps || (d.lit && first.color != d.color)) return false;
      for (std::size_t c = 0; c < one.how.size(); ++c)
        if (std::fabs(o.how[c] - one.how[c]) > (c < 9 ? 1e-6 : 1e-4)) return false;  // a shadow falls far from its cloud, by the way this one's axes go
      return true;
    });
    out.of.push_back(U(same - out.all.begin()));
    if (same == out.all.end()) out.all.push_back(one);
  }
  return out;
}
void with_gas(graph::Executable& x) {
  constexpr const char* kGas = "kGas";  // cloud.slang
  for (auto& p : x.pipelines)
    std::visit([&](auto& d) {
      if (std::ranges::find(d.module->constants, kGas, &gpu::ShaderConstant::name) != d.module->constants.end()) d.constants = {{kGas, true}}, d.label += ".gas";
    }, p);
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
  if (g.gas) {
    r.moods = 4;
    for (std::size_t k = 0; k < 3; ++k) r.seed[k] = float(g.gas->before[k] * GasForm::kSide);
  }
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
using V3 = std::array<double, 3>;
double dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 cross(const V3& a, const V3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V3 operator*(double s, const V3& a) { return {s * a[0], s * a[1], s * a[2]}; }

const FrameData& data_of(const void* frame) {
  const auto* v = regions::FrameContext::from(frame).producers.view.get();
  if (!v) throw std::invalid_argument("bodies: the frame has no 3D view");
  return *v;
}

const Gases* gases_of(const void* frame) { return regions::FrameContext::from(frame).producers.gases.get(); }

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
struct GasRecord {  // gas.slang's
  Bytes was, is;
  float low[3], cell;
  U groups[3], per_row, at[2];
  float opens, closes, per[2], step;
  U finer, bricks, row, blocks, blocks_row;
};
static_assert(sizeof(GasRecord) == 96);
struct GasPush {
  Bytes gas, brick, tops, words, form;
};
static_assert(sizeof(GasPush) == shaders::push::gas::g::size);
constexpr U kBrickRow = 1024;  // groups of a dispatch (gas.slang)
constexpr Bytes even(Bytes n) { return (n + 15) / 16 * 16; }
// How what the kernels are told stands in the stream: the clouds' forms, their balls, and of each gas its record, its bricks, and the words of its groups and of their blocks.
struct ShapeStream {
  Bytes balls = 0;
  std::vector<Bytes> gases;  // by the atlas's grids
  Bytes bytes = 0;
  explicit ShapeStream(const CloudAtlas& atlas) {
    std::size_t forms = 0, all = 0;
    for (const auto& g : atlas.grids) forms += !g.gas, all += g.gas ? 0 : g.cloud->balls.size();
    balls = forms * sizeof(FormRecord), bytes = even(balls + all * sizeof(BallRecord));
    for (const auto& g : atlas.grids) {
      gases.push_back(bytes);
      if (g.gas) bytes += sizeof(GasRecord) + even(g.gas->bricks.size() * sizeof g.gas->bricks[0]) + even((g.gas->tops.size() + g.gas->words.size()) * sizeof(U));
    }
    bytes = std::max<Bytes>(bytes, 16);
  }
};
enum ShapeComponent : U { FormPicture, MoodPicture, MovedPicture };  // the last of a frame in which a cloud grows; and the first alone of one that has gases alone
// Any picture of its kind where there is none: nobody looks at it.
Bytes mood_of(gpu::PassEncoder& e, const auto& shapes, const auto& other) { return e.handle(shapes.size() > MoodPicture ? shapes[MoodPicture] : other[0]); }

Sizes shape_sizes(const SizeContext& c) {
  Sizes s;
  const scene::Scene3& scene = *data_of(c.frame).source->scene3;
  if (c.nodes.front()->params[0].hash != scene::cloud_shapes_hash(scene)) {
    s.error = "the clouds' shapes are not the frame's";
    return s;
  }
  const CloudAtlas atlas = cloud_atlas(scene, gases_of(c.frame));
  Bytes asked = 0;
  for (const auto& g : atlas.grids) asked += g.gas ? 8 * 1000 * g.gas->bricks.size() : g.cloud->balls.size() * Bytes(g.cells[0]) * g.cells[1] * g.cells[2];
  s.slots = {ShapeStream(atlas).bytes};
  s.counts = {{"balls", asked, std::nullopt}};
  return s;
}
void shape_cpu(const CpuContext& c) {
  const Gases* gases = gases_of(c.frame);
  const CloudAtlas atlas = cloud_atlas(*data_of(c.frame).source->scene3, gases);
  const ShapeStream stream(atlas);
  std::byte* to = c.stream[0].data();
  for (std::size_t k = 0; k < atlas.grids.size(); ++k) {
    const CloudAtlas::Grid& g = atlas.grids[k];
    if (!g.gas) continue;
    const auto& of = *g.cloud->gas;
    const Gases::Sample &was = gases->sample(of.was), &is = gases->sample(of.is);
    GasRecord r{gases->set()->address(was.place), gases->set()->address(is.place), {}, float(g.cell), {}, g.per_row, {g.x, g.y}, of.opens, of.closes, {was.head.factor[0] / of.most, is.head.factor[0] / of.most}, of.step, g.gas->finer, U(g.gas->bricks.size()), g.row, U(g.gas->words.size() / GasForm::kInGroup), g.blocks_row};
    for (std::size_t a = 0; a < 3; ++a) r.low[a] = float(g.low[a] - g.gas->before[a] * GasForm::kSide * g.cell), r.groups[a] = g.gas->groups[a];
    std::byte* at = to + stream.gases[k];
    std::memcpy(at, &r, sizeof r), at += sizeof r;
    if (!g.gas->bricks.empty()) std::memcpy(at, g.gas->bricks.data(), g.gas->bricks.size() * sizeof g.gas->bricks[0]);
    at += even(g.gas->bricks.size() * sizeof g.gas->bricks[0]);
    std::memcpy(at, g.gas->tops.data(), g.gas->tops.size() * sizeof(U));
    if (!g.gas->words.empty()) std::memcpy(at + g.gas->tops.size() * sizeof(U), g.gas->words.data(), g.gas->words.size() * sizeof(U));
  }
  for (const auto& g : atlas.grids) {
    if (g.gas) continue;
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
  const Gases* gases = gases_of(c.frame);
  const CloudAtlas atlas = cloud_atlas(*data_of(c.frame).source->scene3, gases);
  const ShapeStream stream(atlas);
  auto* e = c.open();
  if (!e) return;
  ShapePush push{e->address(c.uses[0][0]), 0, e->handle(c.uses[2][0]), data_of(c.frame).smooth(), e->handle(c.uses[1][FormPicture]), c.uses[1].size() > MoodPicture ? e->handle(c.uses[1][MoodPicture]) : 0, c.uses[1].size() > MovedPicture ? e->handle(c.uses[1][MovedPicture]) : 0};
  const Bytes begins = push.head;
  push.balls = begins + stream.balls;
  if (gases) (void)gases->set()->pin(c);
  for (std::size_t k = 0; k < atlas.grids.size(); ++k) {
    const CloudAtlas::Grid& g = atlas.grids[k];
    if (g.gas) {
      GasPush of{begins + stream.gases[k], 0, 0, 0, push.form};
      const U bricks = U(g.gas->bricks.size()), rows = (g.gas->groups[2] + g.per_row - 1) / g.per_row, some = U(g.gas->words.size() / GasForm::kInGroup);
      of.brick = of.gas + sizeof(GasRecord), of.tops = of.brick + even(bricks * sizeof g.gas->bricks[0]), of.words = of.tops + g.gas->tops.size() * sizeof(U);
      const std::size_t first = c.pipelines.size() - 3;
      if (bricks) e->dispatch(c.pipelines[first], &of, sizeof of, std::min(bricks, kBrickRow), (bricks + kBrickRow - 1) / kBrickRow);
      e->dispatch(c.pipelines[first + 1], &of, sizeof of, (g.per_row * g.gas->groups[0] + kGroup - 1) / kGroup, (rows * g.gas->groups[1] + kGroup - 1) / kGroup);
      if (some) e->dispatch(c.pipelines[first + 2], &of, sizeof of, std::min(some, GasForm::kBlocksAcross), (some + GasForm::kBlocksAcross - 1) / GasForm::kBlocksAcross);
      continue;
    }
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
        std::array<double, 3> way{};
        for (std::size_t k = 0; k < 3; ++k) way[k] = middle[k] + o.at[k] - p.at[k];
        if (d.cloud->gas)  // it stands where its samples have it, which its box says
          for (std::size_t k = 0; k < 3; ++k) way[k] -= std::clamp(way[k], double(d.cloud->low[k]), double(d.cloud->high[k]));
        near = std::min(near, std::hypot(way[0], way[1], way[2]));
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
constexpr double kSideways = 60;                // optical depths; against light worked out for each cloud by itself, more is nearer
struct LightHead {
  Lamps lamps;
  U clouds, pad[3];
};
static_assert(sizeof(LightHead) == 352);
struct CastFrame {  // cloud_light.slang's Cast
  float middle[3], texel, across[3];
  U size;
  float down[3];
  U at;
  float way[3], metres;
  U work;
  float soft;
  U pad[2];
};
static_assert(sizeof(CastFrame) == 80);
struct LightPush {
  Bytes head, work;
  U cloud, colour;
  float one[2], lit[2];
  Bytes form, mood, noise, from, density, linear, to, pairs, moved;
};
static_assert(sizeof(LightPush) == shaders::push::cloud_light::g::size);
enum LightEntry : U { Thick, Pairs, Reach, Coarse, Up, Down, Spread, Cross, First, Look, AsSeen, Soft };
constexpr const char* kLightEntries[] = {"csThick", "csPairs", "csReach", "csCoarse", "csUp", "csDown", "csSpread", "csCross", "csFirst", "csLook", "csCast", "csSoft"};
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
  const CloudLights lights = cloud_lights(scene, cloud_atlas(scene, gases_of(c.frame)), step);
  const std::array<U, 2> all{lights.width, lights.height()};
  s.slots = {sizeof(LightHead) + lights.grids.size() * sizeof(CloudRecord) + lights.casts.size() * sizeof(CastFrame), lights.floats * sizeof(float), 0, 0};
  s.extents = {{0, 0}, {0, 0}, all, all};
  s.counts = {{"cells", lights.floats, std::nullopt}};
  return s;
}
void light_cpu(const CpuContext& c) {
  const FrameData& f = data_of(c.frame);
  const scene::Scene3& scene = *f.source->scene3;
  const U step = c.nodes.front()->params[1].u;
  const CloudAtlas atlas = cloud_atlas(scene, gases_of(c.frame));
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
  for (const auto& of : lights.casts) {
    const auto put = [](float (&to)[3], const std::array<double, 3>& v) { std::ranges::transform(v, to, [](double x) { return float(x); }); };
    CastFrame r{};
    put(r.middle, of.middle), put(r.across, of.across), put(r.down, of.down), put(r.way, of.way);
    r.texel = float(of.texel), r.metres = float(of.metres), r.size = of.width | of.height << 16, r.at = of.x | of.y << 16, r.work = U(of.work / 4);
    // Light that is thrown about gets sideways by about so many throws' ways, as it goes on.
    const double thick = scene.densities[lights.grids[of.grid].density].amount;
    r.soft = float(std::clamp(kSideways / std::max(thick * of.metres * of.texel, 1e-9), 1., .3 * std::max(of.width, of.height)));
    std::memcpy(to, &r, sizeof r), to += sizeof r;
  }
}
void light_record(RecordContext& c) {
  const scene::Scene3& scene = *data_of(c.frame).source->scene3;
  const CloudAtlas atlas = cloud_atlas(scene, gases_of(c.frame));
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
    p.form = e->handle(shapes[FormPicture]), p.mood = mood_of(*e, shapes, c.uses[use]), handle(p.noise);
    if (shapes.size() > MovedPicture) p.moved = e->handle(shapes[MovedPicture]);
  }
  if (s.entry == Reach || s.entry == Coarse || s.entry == Cross || s.entry == Look) handle(p.density), p.form = e->handle(c.uses[use++][FormPicture]);
  if (s.entry == Look) handle(p.from);
  if (s.entry == Pairs) handle(p.pairs);
  if (s.entry == First || s.entry == Look) handle(p.to);
  for (U k = 0; k < lights.grids.size(); ++k) {
    const auto& g = lights.grids[k];
    if (g.bare && s.entry != Thick && !(s.entry == Pairs && !s.colour)) continue;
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
  if (s.entry == Coarse || s.entry == Look)  // the clouds as the suns see them, beside what the pass does: in floats, then in the picture
    for (U k = 0; k < lights.casts.size(); ++k) {
      p.cloud = lights.casts[k].grid, p.colour = k, p.work = work;
      e->dispatch(c.pipelines[s.entry == Coarse ? AsSeen : Soft], &p, sizeof p, (lights.casts[k].width + 7) / 8, (lights.casts[k].height + 7) / 8, 1);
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
  U met_at, casts_at, others_at, pad;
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
std::shared_ptr<const BodyArea> area_of(const Context& c) {
  const Node& n = *c.nodes.front();
  const auto all = body_areas(*data_of(c.frame).source, picture_of(data_of(c.frame)), n.params[Step].u);
  return {all, &all->at(n.params[Set].u)};
}
// Which clouds of a frame stand between those of a walk and the suns.
struct Others {
  std::vector<CastRecord> casts;          // `suns` of each of the frame's clouds that stands in another's light
  std::vector<U> of;                      // these, twice and 1 more for the second sun: first the first cloud's of the walk, and so on
  std::vector<std::array<U, 2>> each;     // of the walk's: how many, and from which on
};
Others others_of(const scene::FrameDescription& d, const CloudAtlas& atlas, const CloudLights& lit, std::span<const U> walked, U step) {
  Others out;
  out.each.assign(walked.size(), {0, 0});
  if (lit.casts.empty()) return out;
  const scene::Scene3& s = *d.scene3;
  const Chosen lamps = chosen(s, step);
  struct Seen {
    std::array<std::array<double, 4>, 3> to;  // CastRecord's
    std::array<double, 3> long_;              // these rows' lengths
    const CloudLights::Cast* cast;
    const Density* of;
    U record;                                 // of `casts`, once somebody asks; ~0: nobody has
  };
  std::vector<Seen> seen;
  struct Stands {
    V3 middle, half[3];
    double round;
  };
  std::vector<Stands> stands;
  std::vector<U> which(s.densities.size());  // of these each density is
  std::size_t nth = 0;
  for (const Density& o : s.densities) {
    if (o.kind != Density::Kind::Cloud) continue;
    const U grid = lit.of[nth];
    const auto& form = atlas.grids[atlas.of[nth++]];
    const auto& p = pose_at(o, step);
    Stands one{};
    for (std::size_t c = 0; c < 3; ++c) {
      one.middle[c] = p.at[c] - s.origin[c];
      for (std::size_t a = 0; a < 3; ++a) {
        const double half = .5 * form.cells[a] * form.cell;
        one.half[a][c] = half * p.turn[4 * a + c], one.middle[c] += (form.low[a] + half) * p.turn[4 * a + c];
      }
    }
    one.round = std::sqrt(dot(one.half[0], one.half[0]) + dot(one.half[1], one.half[1]) + dot(one.half[2], one.half[2]));
    which[std::size_t(&o - s.densities.data())] = U(stands.size()), stands.push_back(one);
    const auto in = air_inverse(d, o, step);
    const U left_out = not_its_own(s, lamps, o);
    for (U k = 0; k < lit.suns; ++k) {
      if (left_out >> k & 1) continue;
      const auto& of = lit.casts[std::size_t(grid) * lit.suns + k];
      Seen v{{}, {}, &of, &o, ~0u};
      const V3* rows[3] = {&of.across, &of.down, &of.way};
      for (std::size_t r = 0; r < 3; ++r) {
        const double by = (r == 2 ? -1 : 1 / of.texel) / (form.cell * lit.grids[grid].across);
        for (std::size_t j = 0; j < 4; ++j)
          for (std::size_t c = 0; c < 3; ++c) v.to[r][j] += by * (*rows[r])[c] * (in[c][j] - (j == 3 ? form.low[c] + .5 * form.cells[c] * form.cell : 0));
        v.long_[r] = std::sqrt(v.to[r][0] * v.to[r][0] + v.to[r][1] * v.to[r][1] + v.to[r][2] * v.to[r][2]);
      }
      v.to[0][3] += .5 * of.width, v.to[1][3] += .5 * of.height;
      if (v.long_[0] > 0) seen.push_back(v);
    }
  }
  for (std::size_t n = 0; n < walked.size(); ++n) {
    const Density& c = s.densities[walked[n]];
    out.each[n][1] = U(out.of.size());
    if (!c.lit) continue;
    const Stands& at = stands[which[walked[n]]];
    const U left_out = not_its_own(s, lamps, c);
    for (Seen& v : seen) {
      if (v.of == &c || left_out >> v.cast->sun & 1) continue;
      const auto apart = [&](std::size_t r, double low, double high) {  // whether all of it lies beside the picture, or before what it shows
        const double m = dot({v.to[r][0], v.to[r][1], v.to[r][2]}, at.middle) + v.to[r][3];
        if (m + v.long_[r] * at.round < low || m - v.long_[r] * at.round > high) return true;
        double wide = 0;
        for (const V3& h : at.half) wide += std::fabs(dot({v.to[r][0], v.to[r][1], v.to[r][2]}, h));
        return m + wide < low || m - wide > high;
      };
      const auto& cells = lit.grids[v.cast->grid].cells;
      if (apart(0, 0, v.cast->width) || apart(1, 0, v.cast->height) || apart(2, -.5 * std::hypot(cells[0], cells[1], cells[2]), INFINITY)) continue;
      if (v.record == ~0u) {
        v.record = U(out.casts.size());
        CastRecord r{};
        for (std::size_t i = 0; i < 3; ++i) std::ranges::transform(v.to[i], r.to[i], [](double x) { return float(x); });
        r.at[0] = v.cast->x, r.at[1] = v.cast->y, r.size[0] = v.cast->width, r.size[1] = v.cast->height;
        out.casts.push_back(r);
      }
      out.of.push_back(2 * v.record + v.cast->sun), ++out.each[n][0];
    }
  }
  return out;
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
  const auto area = area_of(c);
  const BodyArea& a = *area;
  if (a.width != c.width || a.height != c.height) {
    s.error = "the bodies' picture is " + std::to_string(c.width) + " by " + std::to_string(c.height) + ", and the view's asks for " + std::to_string(a.width) + " by " + std::to_string(a.height);
    return s;
  }
  if (const bool lit = lights(*f.source->scene3); lit != (n.inputs[InClouds][0].from == Input::From::Node) || (lit && n.params[Light].hash != scene::clouds_light_hash(*f.source->scene3, n.params[Step].u)))
    s.error = "the light in the bodies is not the frame's";
  const CloudAtlas atlas = cloud_atlas(*f.source->scene3, gases_of(c.frame));
  const Others others = others_of(*f.source, atlas, cloud_lights(*f.source->scene3, atlas, n.params[Step].u), a.clouds, n.params[Step].u);
  s.slots = {sizeof(WalkHead) + listed(a.list.size()) + a.clouds.size() * sizeof(CloudRecord) + sizeof(Lamps) + others.casts.size() * sizeof(CastRecord) + (others.of.size() + a.of_tile.size() + a.met.size()) * sizeof(U)};
  s.counts = {{"tiles", (a.list.size() + kPerRow - 1) / kPerRow, 1}};
  return s;
}
void walk_cpu(const CpuContext& c) {
  const FrameData& f = data_of(c.frame);
  const scene::Scene3& scene = *f.source->scene3;
  const auto area = area_of(c);
  const BodyArea& a = *area;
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
  const CloudAtlas atlas = cloud_atlas(scene, gases_of(c.frame));
  const CloudLights lit = cloud_lights(scene, atlas, step);
  const Others others = others_of(*f.source, atlas, lit, a.clouds, step);
  h.casts_at = h.clouds_at + U((a.clouds.size() * sizeof(CloudRecord) + sizeof(Lamps)) / sizeof(U));
  h.others_at = h.casts_at + U(others.casts.size() * sizeof(CastRecord) / sizeof(U));
  h.met_at = h.others_at + U(others.of.size());
  std::byte* to = c.stream[0].data();
  std::memcpy(to, &h, sizeof h), to += sizeof h;
  std::memset(to, 0xff, listed(a.list.size()));
  std::memcpy(to, a.list.data(), a.list.size() * sizeof(U)), to += listed(a.list.size());
  const double exposure = 1 / (1.2 * std::exp2(double(f.source->view->exposure_ev100)));  // prepare.cpp's
  Lamps lamps{};
  const double level = lit.grids.empty() ? 0 : put_lamps(scene, step, {scene.origin[0], scene.origin[1], scene.origin[2]}, lamps);
  const Chosen lamps_of = chosen(scene, step);
  std::vector<U> which(scene.densities.size());  // of the frame's clouds each is
  U clouds = 0;
  for (std::size_t k = 0; k < which.size(); ++k) which[k] = clouds, clouds += scene.densities[k].kind == Density::Kind::Cloud;
  for (std::size_t n = 0; n < a.clouds.size(); ++n) {
    const Density& d = scene.densities[a.clouds[n]];
    const U k = which[a.clouds[n]];
    CloudRecord r = record_of(d, atlas.grids[atlas.of[k]], air_inverse(*f.source, d, step), lit, d.lit ? &lit.grids[lit.of[k]] : nullptr);
    const auto& [many, first] = others.each[n];
    r.others = many, r.others_at = first, r.moods |= not_its_own(scene, lamps_of, d) << 4;
    const double shown = d.domain == schema::RadiometricDomain::DisplayReferred ? 1. : exposure;
    if (d.lit) r.level = float(level * shown);
    else for (float& v : r.colour) v = float(v * shown);
    std::memcpy(to, &r, sizeof r), to += sizeof r;
  }
  std::memcpy(to, &lamps, sizeof lamps), to += sizeof lamps;
  if (!others.of.empty()) {
    std::memcpy(to, others.casts.data(), others.casts.size() * sizeof(CastRecord)), to += others.casts.size() * sizeof(CastRecord);
    std::memcpy(to, others.of.data(), others.of.size() * sizeof(U)), to += others.of.size() * sizeof(U);
  }
  std::memcpy(to, a.of_tile.data(), a.of_tile.size() * sizeof(U)), to += a.of_tile.size() * sizeof(U);
  if (!a.met.empty()) std::memcpy(to, a.met.data(), a.met.size() * sizeof(U));
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += c.stream[0].size();
}
void walk_record(RecordContext& c) {
  const FrameData& f = data_of(c.frame);
  auto* e = c.open();
  if (!e) return;
  const CloudAtlas atlas = cloud_atlas(*f.source->scene3, gases_of(c.frame));
  const CloudLights lit = cloud_lights(*f.source->scene3, atlas, c.nodes.front()->params[Step].u);
  const auto& out = c.uses[1];
  WalkPush push{e->address(c.uses[0][0]), e->address(out[BodiesPlaces]), U(c.chunk.begin) * kPerRow, 0,
                {1.f / float(atlas.width), 1.f / float(atlas.height)}, {}, e->handle(c.uses[2][FormPicture]), 0, mood_of(*e, c.uses[2], c.uses[3]), e->handle(c.uses[3][0]), 0, e->handle(c.uses[4][0]), f.smooth(), e->handle(out[BodiesWhole]), c.uses[2].size() > MovedPicture ? e->handle(c.uses[2][MovedPicture]) : 0};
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
constexpr double kMostSeen = 254;  // texels of a side of the picture of a cloud as a sun sees it
constexpr double kMostCells = 3.5e6, kLeastCells = 2.5e4, kLongest = 480, kFinest = .25;  // of one form; and of a billow, below which there is nothing to see
// Puts a form into the atlas, below those that are there: how long its cells are, how many it has, and where.
void lay(CloudAtlas& out, CloudAtlas::Grid& g, const std::array<double, 3>& lo, const std::array<double, 3>& hi, double least, double most) {
  if (g.gas) {
    const GasForm::Rows rows = g.gas->rows(out.height);
    g.per_row = g.gas->per_row(), g.x = 0, g.y = out.height, g.blocks_row = rows.blocks, g.row = rows.bricks;
    out.width = std::max({out.width, g.per_row * g.gas->groups[0], GasForm::kBricksAcross * GasForm::kBrickWide}), out.height = rows.end;
    return;
  }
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
// The grids as each sun sees them, shelf by shelf below the others, and their floats after those of the others. A texel is a cell, if so
// there are not too many of them.
void put_casts(CloudLights& out, const scene::Scene3& s, const CloudAtlas& atlas, std::span<const Alike::One> all, const Chosen& lamps, U step) {
  U x = 0, high = 0;
  for (U n = 0; n < out.grids.size(); ++n)
    for (U k = 0; k < out.suns; ++k) {
      const auto& g = out.grids[n];
      const auto& p = pose_at(s.densities[all[n].density], step);
      // The way to the sun in the grid's cells: its map's inverse, whose rows are these over its volume.
      const auto column = [&](std::size_t c) { return V3{p.turn[4 * c], p.turn[4 * c + 1], p.turn[4 * c + 2]}; };
      const V3 a = column(0), b = column(1), c = column(2), to = V3{lamps.suns[k]->value.at(step).direction[0], lamps.suns[k]->value.at(step).direction[1], lamps.suns[k]->value.at(step).direction[2]};
      const double volume = dot(a, cross(b, c)), cell = atlas.grids[all[n].form].cell * g.across;
      CloudLights::Cast of{.grid = n, .sun = k};
      if (std::fabs(volume) > 0) {
        V3 way{dot(cross(b, c), to) / volume, dot(cross(c, a), to) / volume, dot(cross(a, b), to) / volume};
        const double cells = std::sqrt(dot(way, way)) / cell;  // a metre
        way = 1 / (cells * cell) * way;
        const V3 beside = std::fabs(way[2]) < .9 ? V3{0, 0, 1} : V3{1, 0, 0};
        V3 across = cross(beside, way);
        across = 1 / std::sqrt(dot(across, across)) * across;
        const V3 down = cross(way, across);
        const auto wide = [&](const V3& v) { return std::fabs(v[0]) * g.cells[0] + std::fabs(v[1]) * g.cells[1] + std::fabs(v[2]) * g.cells[2]; };
        of.texel = std::max({1., wide(across) / kMostSeen, wide(down) / kMostSeen});
        of.width = U(std::ceil(wide(across) / of.texel)) + 2, of.height = U(std::ceil(wide(down) / of.texel)) + 2;
        of.across = across, of.down = down, of.way = way, of.metres = 1 / cells;
      } else {
        of.width = of.height = 2, of.texel = of.metres = 1, of.across = {1, 0, 0}, of.down = {0, 1, 0}, of.way = {0, 0, 1};
      }
      for (std::size_t i = 0; i < 3; ++i) of.middle[i] = .5 * g.cells[i];
      if (x + of.width > kWide) x = 0, out.below += high, high = 0;
      of.x = x, of.y = out.rows * std::max(out.suns, 1u) + out.below, of.work = out.floats;
      x += of.width, high = std::max(high, of.height), out.width = std::max(out.width, x), out.floats += (4 * Bytes(of.width) * of.height + 63) / 64 * 64;
      out.casts.push_back(of);
    }
  out.below += high;
}
}  // namespace

bool has_gas(const scene::Scene3& s) {
  return std::ranges::any_of(s.densities, [](const Density& d) { return d.cloud && d.cloud->gas; });
}

CloudAtlas cloud_atlas(const scene::Scene3& s, const Gases* gases) {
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
    if (d.cloud->gas) {
      if (!gases) throw std::invalid_argument("a frame has a gas, and nobody brought its samples");
      g.gas = &gases->form(*d.cloud), g.cell = g.gas->cell, g.low = g.gas->low;
      for (std::size_t k = 0; k < 3; ++k) g.cells[k] = g.gas->blocks[k] * GasForm::kSide;
      rooms.push_back({}), out.grids.push_back(g);
      continue;
    }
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
  // Light of a lamp that has a place is another wherever one stands.
  const Alike kinds = alike(s, atlas, step, out.panels > 0);
  const std::vector<Alike::One>& all = kinds.all;
  const bool others = kinds.of.size() > 1;
  double cells = 0, filled = 0;
  for (const auto& one : all) {
    const auto& of = atlas.grids[one.form];
    out.grids.push_back({.density = one.density, .bare = !s.densities[one.density].lit});
    if (of.gas) {  // by all that it ever fills, so that its light is as fine at every moment
      const auto side = [&](std::size_t c) { return double(of.cloud->high[c]) - of.cloud->low[c] + GasForm::kSide * of.cell; };
      filled += side(0) * side(1) * side(2) / (of.cell * of.cell * of.cell);
    } else cells += double(of.cells[0]) * of.cells[1] * of.cells[2];
  }
  out.of = kinds.of;
  // Light gets coarser together until there is room for all. That of a gas is so many of its cells wide that they stay where they are while
  // its blocks, which stand by twos, come and go. Four is as good as one: .04 codes of 255 off, and a seventh of the time, for it is
  // made anew at every moment. It may fill a hundred thousand times as much as a cloud's form.
  const U begin = cells <= kFine ? 1 : cells <= kHalf ? 2 : 3;
  U wide = 4;
  while (wide < 2 * GasForm::kSide && filled > kFine * wide * wide * wide) wide *= 2;
  for (U across = begin;; ++across) {
    out.width = out.rows = out.below = 0, out.floats = 0, out.casts.clear();
    for (std::size_t n = 0; n < out.grids.size(); ++n) {
      CloudLights::Grid& g = out.grids[n];
      const auto& of = atlas.grids[all[n].form];
      g.across = of.gas ? wide << (across - begin) : across;
      for (std::size_t a = 0; a < 3; ++a) g.cells[a] = g.across == 1 ? of.cells[a] : of.cells[a] / g.across + 2;
      g.per_row = std::clamp(kWide / g.cells[0], 1u, g.cells[2]);
      g.y = out.rows, g.work = out.floats;
      out.width = std::max(out.width, g.per_row * g.cells[0]), out.rows += (g.cells[2] + g.per_row - 1) / g.per_row * g.cells[1];
      Bytes coarser = 0;
      for (U grid = 0; grid < kGrids; ++grid) coarser += Bytes((g.cells[0] + (2u << grid) - 1) >> (grid + 1)) * ((g.cells[1] + (2u << grid) - 1) >> (grid + 1)) * ((g.cells[2] + (2u << grid) - 1) >> (grid + 1));
      const Bytes many = Bytes(g.cells[0]) * g.cells[1] * g.cells[2];
      out.floats += ((many * (1 + out.suns + (out.panels ? 3 : 0)) + 3) / 4 * 4 + 20 * coarser + 63) / 64 * 64;
    }
    if (others) put_casts(out, s, atlas, all, lamps, step);
    if (out.height() <= kMostSide && out.width <= kMostSide) return out;
    if (across > 16) throw std::invalid_argument("the clouds of one frame that are lit are more than there is room for");
  }
}

std::array<Input, 2> add_cloud_shapes(GraphBuilder& b, const scene::Scene3& s, const CloudAtlas& atlas) {
  const Input noise = Input::of(b.add(kCloudNoise, {}));
  const auto gases = std::ranges::count_if(atlas.grids, [](const auto& g) { return g.gas != nullptr; });
  const bool grows = std::ranges::any_of(atlas.grids, &CloudAtlas::Grid::comes), alone = gases == std::ssize(atlas.grids);
  return {Input::of(b.add(gases ? alone ? kCloudsAllGas : grows ? kCloudsGrownGas : kCloudsGas : grows ? kCloudsGrown : kCloudShapes, {Value::of(scene::cloud_shapes_hash(s)), Value::u32(atlas.width), Value::u32(atlas.height)}, {{noise}})), noise};
}

std::vector<NodeRef> add_bodies(GraphBuilder& b, const scene::FrameDescription& d, U step, const Gases* gases) {
  const scene::Scene3& s = *d.scene3;
  std::vector<NodeRef> out;
  const auto all_of = body_areas(d, {16, 16, 0}, step);  // whose size no kind asks
  const auto& areas = *all_of;
  if (areas.empty() || areas[0].drawn()) return out;  // clouds come first
  const CloudAtlas atlas = cloud_atlas(s, gases);
  const auto [shapes, noise] = add_cloud_shapes(b, s, atlas);
  const Input sent = Input::of(b.add(kCloudSent, {}));
  // A walk has the light of its own step, which is made once for all steps that have it.
  std::map<U, std::pair<ir::Hash, Input>> lit;
  const auto light_at = [&](U own) {
    const auto [at, fresh] = lit.try_emplace(own, ir::Hash{}, Input::absent());
    if (!fresh || !lights(s)) return at->second;
    const ir::Hash hash = scene::clouds_light_hash(s, own);
    U first = 0;
    while (first < own && scene::clouds_light_hash(s, first) != hash) ++first;
    const CloudLights all = cloud_lights(s, atlas, first);
    return at->second = {hash, Input::of(b.add(has_gas(s) ? kCloudLightGas : kCloudLight, {Value::of(hash), Value::u32(first), Value::u32(all.width), Value::u32(all.height())}, {{shapes}, {noise}}))};
  };
  for (U k = 0; k < areas.size() && !areas[k].drawn(); ++k) {
    const auto [hash, light] = light_at(areas[k].step);
    out.push_back(b.add(has_gas(s) ? kBodiesGas : kBodies, {Value::of(d.view->hash), Value::of(scene::clouds_hash(s)), Value::u32(areas[k].step), Value::u32(k), Value::u32(areas[k].divide), Value::of(hash)}, {{shapes}, {noise}, {sent}, {light}}));
  }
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
      !r.add_form({.id = kCloudsAllGasForm, .components = {form}, .rounding = ""}, &error) ||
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
  // The same of a frame in which one of them grows, or has a sheet, with how far what is there has come; and of either with a gas; and with
  // nothing else.
  for (const bool grows : {false, true})
    for (const auto& [id, gas, alone] : {std::tuple{grows ? kCloudsGrown : kCloudShapes, false, false}, {grows ? kCloudsGrownGas : kCloudsGas, true, false}, {kCloudsAllGas, true, true}}) {
      if (alone && grows) continue;
      NodeKind kind = shape;
      Implementation of = i;
      kind.id = id;
      of.id = std::string("clouds.shape") + (grows ? ".grown" : "") + (gas ? ".gas" : "") + (alone ? ".alone" : "");
      if (alone) of.forms.main = kCloudsAllGasForm;
      if (grows) of.forms.main = kCloudsGrownForm, of.exec.pipelines.push_back(gpu::ComputePipelineDesc{shaders::cloud_shape(), "csCloudGrown", "clouds.shape.grown"});
      if (gas) {
        of.exec.modules.push_back(shaders::gas());
        for (const char* entry : {"csGas", "csGasGroups", "csGasBlocks"}) of.exec.pipelines.push_back(gpu::ComputePipelineDesc{shaders::gas(), entry, std::string("clouds.") + entry});
      }
      add(r, std::move(kind), std::move(of));
    }
  const std::vector<std::string> shape_forms{kCloudShapesForm, kCloudsGrownForm, kCloudsAllGasForm};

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
  // What reads the forms has one more kind for a frame that has a gas.
  const auto both = [&](const NodeKind& kind, const Implementation& of, const char* gas) {
    add(r, kind, of);
    NodeKind other = kind;
    Implementation its = of;
    other.id = gas, its.id = of.id + ".gas", with_gas(its.exec);
    add(r, std::move(other), std::move(its));
  };
  both(light, l, kCloudLightGas);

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
    const auto area = area_of(c);
  const BodyArea& a = *area;
    return std::vector<std::vector<Bytes>>{{0, a.places() + a.walked * kBodyTileBytes}};
  };
  both(walk, w, kBodiesGas);

  register_cloud_shades(r);

  // What a shader draws: a package brings its code, and with it the implementation.
  NodeKind space = k;
  space.id = kSpace;
  PortDecl textures;
  textures.name = "textures", textures.list = textures.tables = true;
  space.inputs = {textures};
  space.params = {param("view", ParamType::Hash), param("of", ParamType::Hash), param("call", ParamType::Hash), param("step", ParamType::U32), param("set", ParamType::U32), param("divide", ParamType::U32, true)};
  space.output = [data](const TypeArgs& a) { return data(Grid::frame(1, a.params[5].u)); };
  if (!r.add_kind(std::move(space), &error)) throw std::logic_error("register_bodies: " + error);
}

}  // namespace palladion::render::view3d
