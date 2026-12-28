// engine.strands (frame.h). shaders/strands: first.slang, round.slang, picks.slang and points.slang have the kernels.
#include "palladion/render/strands/frame.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>

#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/strands.h"
#include "palladion/shaders/pld_strands_shaders.h"
#include "bodies.h"

namespace palladion::render::strands {
namespace {
using namespace graph;
using U = std::uint32_t;
using Address = std::uint64_t;
using scene::Lines;
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute, kNone = Lines::kNone;
constexpr U over(Address n, U each) { return U((n + each - 1) / each); }

// ---- places ----
using M34 = std::array<std::array<double, 4>, 3>;  // rows
M34 after(const M34& a, const M34& b) {  // b, then a
  M34 out;
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 4; ++c) out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + (c == 3 ? a[r][3] : 0);
  return out;
}
double determinant(const M34& m) {
  return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}
std::optional<M34> inverse(const M34& m) {
  const double det = determinant(m);
  if (!(std::fabs(det) > 0) || !std::isfinite(det)) return std::nullopt;
  M34 out;
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 3; ++c) {
      const std::size_t r1 = (c + 1) % 3, r2 = (c + 2) % 3, c1 = (r + 1) % 3, c2 = (r + 2) % 3;
      out[r][c] = (m[r1][c1] * m[r2][c2] - m[r1][c2] * m[r2][c1]) / det;
    }
  for (std::size_t r = 0; r < 3; ++r) out[r][3] = -(out[r][0] * m[0][3] + out[r][1] * m[1][3] + out[r][2] * m[2][3]);
  return out;
}
M34 mixed(const M34& a, const M34& b, double f) {
  M34 out;
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 4; ++c) out[r][c] = a[r][c] + (b[r][c] - a[r][c]) * f;
  return out;
}
void put(float (&to)[3][4], const M34& m) {
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 4; ++c) to[r][c] = float(m[r][c]);
}
template <class T>
const T& at_step(const std::vector<T>& all, std::size_t k) {
  return all.size() == 1 ? all.front() : all.at(k);
}
// What has a value at each step of the shutter at a time of it, 0 to 1: straight on through the two steps next to it.
M34 in_shutter(U steps, double time, const auto& of_step) {
  if (steps == 1) return of_step(0);
  const double x = time * steps - .5, k = std::clamp(std::floor(x), 0., double(steps - 2));
  return mixed(of_step(U(k)), of_step(U(k) + 1), x - k);
}
// Whether a body of strands is there in the middle of the shutter: of one that is flat, or that is turned inside out while it is open, there is nothing to light.
bool has_size(const Lines& l, U steps) {
  const M34 turn = in_shutter(steps, .5, [&](U k) {
    M34 m{};
    for (std::size_t r = 0; r < 3; ++r)
      for (std::size_t c = 0; c < 3; ++c) m[r][c] = at_step(l.pose, k).turn[4 * c + r];
    return m;
  });
  return inverse(turn).has_value();
}
// From the scene, counted from its origin, to (x z, y z, z) in the picture, or (x, y, z) where lines of sight are parallel.
M34 onto(const view3d::SurfaceCamera& c) {
  M34 to;  // the other way first
  for (std::size_t a = 0; a < 3; ++a) to[a] = {c.across[a], c.down[a], c.ahead[a], c.origin[a]};
  const auto back = inverse(to);
  if (!back) throw std::invalid_argument("strands: the camera has no place");
  return *back;
}

// ---- the lamps ----
light::LampRecord record_of(const scene::Lamp& l, const scene::LampValue& v, double exposure) {
  const light::Vec3 colour{v.color[0], v.color[1], v.color[2]};
  light::LampRecord r;
  if (l.kind == schema::LightKind::Rectangle) r = light::rectangle(v.place, l.width, l.height, l.two_sided, colour, v.strength, exposure);
  else if (l.kind == schema::LightKind::Ball) r = light::ball(v.at, v.radius, {-v.direction[0], -v.direction[1], -v.direction[2]}, v.angle, v.softness, colour, v.strength, exposure);
  else r = light::directional(v.direction, colour, v.strength, l.angular_size, exposure);
  if (l.casts_shadows) r.flags |= 1u << 31;
  return r;
}
// About what a thing at a place gets of it that faces it.
double gives(const light::LampRecord& l, const std::array<double, 3>& at) {
  const double much = double(l.light[0]) + l.light[1] + l.light[2];
  if (l.kind != light::kRectangle && l.kind != light::kSphere) return much;
  double far = 0;
  for (std::size_t k = 0; k < 3; ++k) far += (l.at[k] - at[k]) * (l.at[k] - at[k]);
  if (l.kind == light::kSphere) return much / std::max(far, 1e-12);
  const double x = std::hypot(double(l.x[0]), double(l.x[1]), double(l.x[2])), y = std::hypot(double(l.y[0]), double(l.y[1]), double(l.y[2]));
  return much * 4 * x * y / std::max(far, x * y + 1e-12);
}
// What surfaces send on at a place, as lamps_of.slang's sentBack has it of one that faces nowhere: the level, and its slopes along x, y and z.
void put_sent(const scene::Scene3& s, U step, const std::array<double, 3>& at, double exposure, abi::StrandsBody& to) {
  const auto& all = s.sent;
  if (all.places.empty()) return;
  const auto& light = all.light.at(step);
  std::array<std::array<double, 4>, 3> sum{};
  double weight = 0;
  for (const bool beyond : {false, true}) {
    if (weight > 0) break;
    for (std::size_t i = 0; i < all.places.size(); ++i) {
      double far = 0;
      for (std::size_t k = 0; k < 3; ++k) far += (all.places[i][k] - at[k]) * (all.places[i][k] - at[k]);
      const double w = 1 / (double(ir::kSentFar) * ir::kSentFar * all.reaches[i] * all.reaches[i]), t = beyond ? 1 / (1 + far * w) : 1 - far * w;
      if (!(t > 0)) continue;
      const double by = w * t * t * t * (beyond ? t : 1);
      weight += by;
      for (std::size_t c = 0; c < 3; ++c)
        for (std::size_t x = 0; x < 4; ++x) sum[c][x] += by * light.at[i][c][x];
    }
  }
  for (std::size_t c = 0; c < 3 && weight > 0; ++c) {
    to.sent[c] += float(sum[c][0] / weight * exposure);
    for (std::size_t x = 0; x < 3; ++x) to.sent_along[x][c] = float(sum[c][x + 1] / weight * exposure);
  }
}

// ---- the node ----
enum Port : U { Rows, Bodies, Scene, Shade };
enum Param : U { View, Section, Width, Height, Drawn, LightWidth, LightHeight };
enum Slot : U { Input, Table, Lists, Picks, Sums, Points, Report };
enum Pass : U { Begin, Clear, Open, Seen, Wanted, Args, First, Round, Pick, Sum, List, Place, Keep };
enum Pipeline : U { CsOpen, CsSeen, CsWanted, CsArgs, CsFirst, CsRound, CsPick, CsSum, CsList, CsPoints, kPipelines };

struct FirstPush {
  Address head = 0, bodies = 0, work = 0, lists = 0;
  U body = 0, lamp = 0, casts = 0, which = 0;
  Address shades = 0;
  float per_texel[2]{};
  Address smooth = 0, scene = 0, to = 0, shade = 0;
};
struct RoundPush {
  Address head = 0, bodies = 0, work = 0, lists = 0;
  U body = 0, lamp = 0;
  Address smooth = 0, to = 0;
};
struct PicksPush {
  Address head = 0, bodies = 0, work = 0, picks = 0, sums = 0, drawn = 0, points = 0;
  U body = 0, groups = 0;
};
struct PointsPush {
  Address head = 0, bodies = 0, work = 0, drawn = 0, points = 0, to = 0;
  U rows = 0, columns = 0;
  Address smooth = 0, light = 0;
};
static_assert(sizeof(FirstPush) == shaders::push::first::g::size && sizeof(RoundPush) == shaders::push::round::g::size && sizeof(PicksPush) == shaders::push::picks::g::size &&
              sizeof(PointsPush) == shaders::push::points::g::size);

Fragment plan(const NodeShape& node) {
  constexpr U copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  Fragment f;
  f.cpu = true;
  f.slots = {{"frame", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"bodies", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"lists"}, {"picks"}, {"sums"}, {"points"},
             {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  const U bodies = U(node.inputs[Bodies].size());
  const auto own = [](Slot s, gpu::Access a, U stage = cs) { return use(SlotRef::own(s), a, stage); };
  const auto work = [](gpu::Access a, U stage = cs) { return use(out(StrandsWorkOf), a, stage); };
  const auto light = [](gpu::Access a) { return use(out(StrandsLight), a); };
  // `rows` and `parts`: what of the inputs its kernels read, by a bit for each component of a body.
  const auto pass = [&](const char* name, std::vector<UseTemplate> uses, U parts, bool rows, bool by_body, Address fs) {
    PassTemplate p{name, gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
    p.uses.push_back(own(Input, Read)), p.uses.push_back(own(Table, Read)), p.table = Table;
    for (U b = 0; b < bodies; ++b)
      for (U k = BodyHeadOf; k <= BodyCells; ++k)
        if (parts >> k & 1) p.uses.push_back(use(SlotRef::input(Bodies, std::int32_t(b), k), Read, by_body && k == BodyHeadOf ? indirect : cs));
    if (rows)
      for (U k = 0; k < node.inputs[Rows].size(); ++k) p.uses.push_back(use(SlotRef::input(Rows, std::int32_t(k)), Read));
    p.cost = Cost{Cost::Fs::fs(fs), {}, {}};  // provisional, by the study's times on an L4 for one body
    f.passes.push_back(std::move(p));
  };
  constexpr U head = 1u << BodyHeadOf, list = 1u << BodyList, near = 1u << BodyNear, answers = 1u << BodyAnswers, look = 1u << BodyLook, cells = 1u << BodyCells, body = head | look | cells;
  const std::vector<UseTemplate> scene = node.inputs[Scene].empty() ? std::vector<UseTemplate>{} : std::vector{use(SlotRef::input(Scene), Read)};
  const std::vector<UseTemplate> shade = node.inputs[Shade].empty() ? std::vector<UseTemplate>{} : std::vector{use(SlotRef::input(Shade, 0, StrandShades), Read), use(SlotRef::input(Shade, 0, StrandShadePicture), Read)};
  const auto with = [](std::vector<UseTemplate> a, const std::vector<UseTemplate>& b) { a.insert(a.end(), b.begin(), b.end()); return a; };
  f.passes.push_back({"strands.begin", gpu::PassKind::Copy, 0, Axis::None, {own(Input, Read, copy), use(out(StrandsDrawnOf), Write, copy)}, {}, {}});
  f.passes.push_back({"strands.clear", gpu::PassKind::Fill, 0, Axis::None, {work(Write, copy)}, {}, {}});
  pass("strands.open", with({work(ReadWrite)}, scene), body, false, false, 100'000'000'000);
  pass("strands.seen", {work(ReadWrite)}, body | list, false, true, 500'000'000'000);
  pass("strands.wanted", {work(ReadWrite), own(Lists, Write)}, head | list, false, true, 50'000'000'000);
  pass("strands.args", {work(ReadWrite)}, head, false, false, 5'000'000'000);
  pass("strands.first", with(with({work(Read, indirect), own(Lists, Read), light(Write)}, scene), shade), body, false, false, 2'000'000'000'000);
  pass("strands.round", {work(Read, indirect), own(Lists, Read), light(ReadWrite)}, body | answers, false, false, 2'000'000'000'000);
  pass("strands.pick", {work(Read), own(Picks, Write), own(Sums, Write)}, head, true, false, 500'000'000'000);
  pass("strands.sum", {own(Sums, ReadWrite), use(out(StrandsDrawnOf), ReadWrite)}, head, false, false, 50'000'000'000);
  pass("strands.list", {own(Picks, Read), own(Sums, Read), use(out(StrandsDrawnOf), Read), own(Points, Write)}, 0, false, false, 200'000'000'000);
  pass("strands.points", {work(Read), own(Points, Read), use(out(StrandsDrawnOf), Read, indirect), light(Read), use(out(StrandsPoints), Write)}, body | near, true, false, 4'000'000'000'000);
  f.passes.push_back({"strands.report", gpu::PassKind::Copy, 0, Axis::None, {use(out(StrandsDrawnOf), Read, copy), own(Report, Write, copy)}, {}, {}});
  f.judged = {{"points", {Report}}};
  f.capacities = {"points"};
  return f;
}
U room_of(const SizeContext& c) {
  const FrameStrands& s = strands_of(c.frame);
  return U(std::clamp<Address>(c.learned[0].value_or(std::min<Address>(s.points, 1u << 20)), 64, UINT32_MAX / abi::kPointBytes));
}
std::vector<std::vector<Address>> outputs(const SizeContext& c) { return {{sizeof(abi::StrandsDrawn), Address(room_of(c)) * abi::kPointBytes, 0, strands_of(c.frame).bodies.size() * sizeof(abi::StrandsWork)}}; }

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const FrameStrands& all = strands_of(c.frame);
    const Node& n = *c.nodes.front();
    if (n.inputs[Rows].size() != all.works.size() || n.inputs[Bodies].size() != all.bodies.size()) s.error = "engine.strands: the frame's strands are not the node's inputs";
    const auto light = light_extent(all.volumes);
    if (light[0] > 16384) s.error = "strands: " + std::to_string(all.bodies.size()) + " bodies with their lamps need more light than one picture holds; give them fewer lamps, or draw fewer of them at once";
    const Address points = room_of(c), bytes = points * abi::kPointBytes;
    if (c.slot_bytes_limit && bytes > c.slot_bytes_limit) s.error = "strands: a frame's points need " + std::to_string(bytes) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit);
    if (!s.error.empty()) return s;
    if (light[0] != n.params[LightWidth].u || light[1] != n.params[LightHeight].u) s.error = "engine.strands: the frame's light is not of the node's size";
    s.slots = {sizeof(abi::StrandsHead) + sizeof(abi::StrandsDrawn), all.bodies.size() * sizeof(abi::StrandsBody),
               Address(all.bodies.size()) * abi::kCells * 8, 4 * Address(all.strands), 4 * Address(all.groups), points * abi::kPointOfBytes, sizeof(abi::StrandsDrawn)};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}
void upload(const CpuContext& c) {
  const FrameStrands& all = strands_of(c.frame);
  std::memcpy(c.stream[Input].data(), &all.head, sizeof all.head);
  abi::StrandsDrawn drawn{};
  drawn.room = U(c.sizes.output_bytes[0][StrandsPoints] / abi::kPointBytes);
  std::memcpy(c.stream[Input].data() + sizeof all.head, &drawn, sizeof drawn);
}
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  abi::StrandsDrawn d{};
  if (!words.empty() && words[0].size() >= sizeof d) std::memcpy(&d, words[0].data(), sizeof d);
  if (!d.room) j.exceeded("invalid report of a frame's strands", 0, 1);
  d.points > d.room ? j.overflowed(0, d.points) : j.needed(0, d.points);
  return j;
}
void record(RecordContext& c) {
  const FrameStrands& all = strands_of(c.frame);
  const U pass = c.template_index, bodies = U(all.bodies.size());
  switch (pass) {
    case Begin: c.list.copy(c.pass, sizeof(abi::StrandsHead), 0, sizeof(abi::StrandsDrawn)); return;
    case Clear: c.list.fill(c.pass, 0, bodies * sizeof(abi::StrandsWork), 0); return;
    case Keep: c.list.copy(c.pass, 0, 0, sizeof(abi::StrandsDrawn)); return;
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording is refused
  const auto address = [&](SlotRef s) { return c.names(s) ? c.address(*e, s) : 0; };
  const auto handle = [&](SlotRef s) { return c.names(s) ? c.handle(*e, s) : 0; };
  put_bodies(c, *e, row, all, Bodies, Rows);
  const Address smooth = c.device.samplerHandle({}), head = address(SlotRef::own(Input)), work = address(out(StrandsWorkOf)), lists = address(SlotRef::own(Lists)), drawn = address(out(StrandsDrawnOf));
  constexpr Address kGroupsAt = offsetof(abi::StrandsWork, groups);
  const auto each = [&](const auto& f) { for (U k = 0; k < bodies; ++k) f(k, all.bodies[k].body); };
  switch (pass) {
    case Open: case Seen: case Wanted: case Args: case First: {
      FirstPush p{head, row.address, work, lists};
      p.smooth = smooth, p.scene = c.names(SlotRef::input(Scene)) ? c.handle(*e, SlotRef::input(Scene), {.part = 0}) : 0, p.casts = p.scene != 0, p.to = handle(out(StrandsLight));
      p.shades = address(SlotRef::input(Shade, 0, StrandShades)), p.shade = handle(SlotRef::input(Shade, 0, StrandShadePicture));
      const auto extent = shade_extent(all.shades);
      p.per_texel[0] = 1.f / float(extent[0]), p.per_texel[1] = 1.f / float(extent[1]);
      if (pass == Args) { e->dispatch(c.pipelines[CsArgs], &p, sizeof p, bodies); break; }
      each([&](U k, const abi::StrandsBody& b) {
        p.body = k;
        if (pass == Open) {
          const auto none = [](const float (&v)[3]) { return v[0] == 0 && v[1] == 0 && v[2] == 0; };
          if (!none(b.overhead) || !none(b.horizon) || !none(b.ground)) e->dispatch(c.pipelines[CsOpen], &p, sizeof p, over(abi::kProbes * abi::kProbes * abi::kProbes * abi::kWays, 64));
        }
        else if (pass != First) e->dispatchIndirect(c.pipelines[pass == Seen ? CsSeen : CsWanted], &p, sizeof p, c.use(SlotRef::input(Bodies, std::int32_t(k), BodyHeadOf)), offsetof(abi::BodyHead, groups));
        else
          for (U left = b.lamps; left; left &= left - 1) p.lamp = U(std::countr_zero(left)), p.which = all.bodies[k].shade[p.lamp], e->dispatchIndirect(c.pipelines[CsFirst], &p, sizeof p, c.use(out(StrandsWorkOf)), k * sizeof(abi::StrandsWork) + kGroupsAt);
      });
      break;
    }
    case Round: {
      RoundPush p{head, row.address, work, lists};
      p.smooth = smooth, p.to = handle(out(StrandsLight));
      each([&](U k, const abi::StrandsBody& b) {
        p.body = k;
        const auto run = [&](Pipeline of) { e->dispatchIndirect(c.pipelines[of], &p, sizeof p, c.use(out(StrandsWorkOf)), k * sizeof(abi::StrandsWork) + kGroupsAt); };
        constexpr U at_once = 4;  // round.slang's kAtOnce
        p.lamp = 0;
        do run(CsRound);
        while ((p.lamp += at_once) < U(std::popcount(b.lamps)));
      });
      break;
    }
    case Pick: case Sum: case List: {
      PicksPush p{head, row.address, work, address(SlotRef::own(Picks)), address(SlotRef::own(Sums)), drawn, address(SlotRef::own(Points)), 0, all.groups};
      if (pass == Sum) { e->dispatch(c.pipelines[CsSum], &p, sizeof p, 1); break; }
      each([&](U k, const abi::StrandsBody& b) { p.body = k, e->dispatch(c.pipelines[pass == Pick ? CsPick : CsList], &p, sizeof p, over(b.strands, 64)); });
      break;
    }
    case Place: {
      const auto light = light_extent(all.volumes);
      const PointsPush p{head, row.address, work, drawn, address(SlotRef::own(Points)), address(out(StrandsPoints)), light[1], light[0] / abi::kVolumeWidth, smooth, handle(out(StrandsLight))};
      e->dispatchIndirect(c.pipelines[CsPoints], &p, sizeof p, c.use(out(StrandsDrawnOf)), offsetof(abi::StrandsDrawn, point_groups));
      break;
    }
    default: break;
  }
  e->end();
}
}  // namespace

std::shared_ptr<const FrameStrands> FrameStrands::of(const scene::FrameDescription& d, U width, U height, float drawn) {
  if (!d.scene3 || std::ranges::none_of(d.scene3->lines, [](const Lines& l) { return l.strand != 0; })) return nullptr;
  const scene::Scene3& s = *d.scene3;
  auto out = std::make_shared<FrameStrands>();
  const auto refuse = [](const Lines& l, const std::string& why) { throw std::invalid_argument("strands of entity " + std::to_string(l.entity) + ": " + why); };
  const auto work = [&](const std::shared_ptr<const eval::RowWork>& w) {
    if (!w) return UINT32_MAX;
    const auto find = [&] { return std::ranges::find(out->works, w->hash, [](const auto& x) { return x->hash; }); };
    if (find() == out->works.end()) out->works.push_back(w);
    return U(find() - out->works.begin());
  };
  const U steps = U(scene::scene3_steps(d));
  const auto& cameras = d.view->steps;
  std::vector<view3d::SurfaceCamera> eyes;
  std::vector<M34> seen;
  for (U k = 0; k < steps; ++k) eyes.push_back(view3d::surface_camera(at_step(cameras, k), width, height)), seen.push_back(onto(eyes.back()));
  const auto at_time = [&](double time, const auto& of_step) { return in_shutter(steps, time, of_step); };
  const double exposure = light::exposure(d.view->exposure_ev100);
  const U step = steps / 2;  // whose light it is, as of the surfaces beside them
  abi::StrandsHead& h = out->head;
  h.width = width, h.height = height, h.perspective = eyes.front().perspective;
  for (U k = 0; k < steps; ++k) h.near = std::max(h.near, float(std::max(double(at_step(cameras, k).near), 1e-6) * view3d::unit_ahead(at_step(cameras, k))));
  for (U k = 0; k < abi::kWays; ++k) {  // strands.h.slang's wayOf
    const double z = 1 - (2. * k + 1) / abi::kWays, a = 2.399963230 * k, r = std::sqrt(std::max(1 - z * z, 0.));
    h.ways[k][0] = float(r * std::cos(a)), h.ways[k][1] = float(r * std::sin(a)), h.ways[k][2] = float(z);
  }
  // Which lamps: those that give the most, where the first of the bodies that each lights stands.
  struct Asked { U lamp; light::LampRecord record; double much; };
  std::vector<Asked> lamps;
  const auto place_from = [&](const Lines& l, U k, const scene::Vec3d& from) {
    const scene::Pose& p = at_step(l.pose, k);
    M34 m;
    for (std::size_t r = 0; r < 3; ++r) {
      for (std::size_t c = 0; c < 3; ++c) m[r][c] = p.turn[4 * c + r];
      m[r][3] = p.at[r] - from[r] + m[r][0] * l.origin[0] + m[r][1] * l.origin[1] + m[r][2] * l.origin[2];
    }
    return m;
  };
  const auto place = [&](const Lines& l, U k) { return place_from(l, k, s.origin); };
  const scene::Vec3d first = at_step(std::ranges::find_if(s.lines, [](const Lines& l) { return l.strand != 0; })->pose, step).at;
  for (U k = 0; k < s.lamps.size() && k < 64; ++k) {
    const scene::LampValue& v = s.lamps[k].value.at(step);
    if (!(v.strength > 0) || !(std::max({v.color[0], v.color[1], v.color[2]}) > 0)) continue;
    Asked a{k, record_of(s.lamps[k], v, exposure), 0};
    for (const Lines& l : s.lines)
      if (l.strand && l.lamps >> k & 1) {
        const M34 m = place(l, step);
        a.much = std::max(a.much, gives(a.record, {m[0][3], m[1][3], m[2][3]}));
      }
    if (a.much > 0) lamps.push_back(a);
  }
  std::ranges::stable_sort(lamps, std::greater{}, &Asked::much);
  if (lamps.size() > abi::kLamps) lamps.resize(abi::kLamps);
  std::ranges::sort(lamps, {}, &Asked::lamp);
  h.lamps = U(lamps.size());
  for (std::size_t k = 0; k < lamps.size(); ++k) {
    h.lamp[k] = out->still[k] = lamps[k].record, out->lamps.push_back(lamps[k].lamp);
    light::LampRecord& l = out->still[k];
    l.light = {};
    if (l.kind != light::kRectangle && l.kind != light::kSphere) continue;
    const auto at = scene::lamp_place(s, l.at.data());
    for (std::size_t c = 0; c < 3; ++c) l.at[c] = float(at[c] - first[c]);
  }
  for (const Lines& l : s.lines) {
    if (!l.strand) continue;
    if (!has_size(l, steps)) continue;  // nothing of it shows
    if (l.copied) refuse(l, "copies of strands are not drawn yet");
    if (!l.places || l.values[Lines::Place] == kNone) refuse(l, "nothing says where the rows are");
    if (l.places->steps > 1) refuse(l, "strands whose rows move are not drawn yet: move the node that has them");
    for (const Lines::Of k : {Lines::Shown, Lines::Start, Lines::End})
      if (l.values[k] != kNone) refuse(l, "strands of which some rows show, or a part of each, are not drawn yet");
    if (std::ranges::any_of(l.part, [](const scene::Vec2& p) { return p[0] > 0 || p[1] < 1; })) refuse(l, "strands that are trimmed are not drawn yet");
    Body to;
    to.line = U(&l - s.lines.data());
    abi::StrandsBody& b = to.body;
    to.places = work(l.places), to.looks = work(l.looks);
    const rows::Layout places = rows::layout_of(*l.places), looks = l.looks ? rows::layout_of(*l.looks) : rows::Layout{};
    b.place_at = U(places.kept.at(l.values[Lines::Place]));
    const auto look = [&](Lines::Of k) { return l.values[k] == kNone ? kNone : U(looks.kept.at(l.values[k])); };
    b.width_at = look(Lines::Width), b.color_at = look(Lines::Color), b.encoded = l.color_encoded;
    b.each = l.strand, b.strands = l.rows / l.strand;
    const auto on_picture = [&](U k) { return after(seen[k], place(l, k)); };
    const double blur = l.blur;
    put(b.picture[0], at_time(.5 - .5 * blur, on_picture)), put(b.picture[1], at_time(.5, on_picture)), put(b.picture[2], at_time(.5 + .5 * blur, on_picture));
    const M34 in_scene = at_time(.5, [&](U k) { return place(l, k); });
    const auto own = inverse(in_scene);
    if (!own) refuse(l, "they stand where numbers end");
    put(b.scene, in_scene), put(b.own, *own);
    const M34 still = at_time(.5, [&](U k) { return place_from(l, k, first); });
    put(to.still[0], still), put(to.still[1], inverse(still).value_or(*own));
    b.scale = float(std::cbrt(std::fabs(determinant(in_scene))));
    const M34 eye = at_time(.5, [&](U k) {
      M34 m{};
      for (std::size_t a = 0; a < 3; ++a) m[a][3] = eyes[k].perspective != 0 ? eyes[k].origin[a] : -eyes[k].ahead[a];
      return m;
    });
    double size = 0;
    std::array<double, 3> at{};
    for (std::size_t r = 0; r < 3; ++r) {
      at[r] = (*own)[r][0] * eye[0][3] + (*own)[r][1] * eye[1][3] + (*own)[r][2] * eye[2][3] + (h.perspective != 0 ? (*own)[r][3] : 0);
      size += at[r] * at[r];
    }
    for (std::size_t r = 0; r < 3; ++r) b.eye[r] = float(h.perspective != 0 ? at[r] : at[r] / std::sqrt(size));
    b.pixel = 1 / eyes[step].pixel;
    b.roughness = l.roughness, b.tilt = l.scale_tilt, b.specular = l.specular, b.opacity = l.opacity, b.width = l.width, b.drawn = drawn, b.spread = 0;
    const auto& sky = s.sky.at(step);
    const auto& fill = s.fill.at(step);
    for (std::size_t c = 0; c < 3; ++c) {
      b.color[c] = l.base_color[c];
      b.overhead[c] = float(sky.overhead[c] * exposure), b.horizon[c] = float(sky.horizon[c] * exposure), b.ground[c] = float(sky.ground[c] * exposure), b.sent[c] = float(fill.color[c] * exposure);
    }
    put_sent(s, step, {in_scene[0][3], in_scene[1][3], in_scene[2][3]}, exposure, b);
    for (std::size_t k = 0; k < lamps.size(); ++k)
      if (l.lamps >> lamps[k].lamp & 1) b.lamps |= 1u << k;
    for (U k = 0; k < steps; ++k) {
      std::array<float, 12> of{};
      if (const auto back = inverse(place(l, k)))
        for (std::size_t x = 0; x < 12; ++x) of[x] = float((*back)[x / 4][x % 4]);
      to.own.push_back(of);
    }
    for (U k = 0; k < lamps.size(); ++k)
      if (b.lamps >> k & 1 && s.lamps[lamps[k].lamp].casts_shadows) to.shade[k] = ++out->shades;
    b.volumes = out->volumes, b.first = out->strands, b.first_group = out->groups;
    out->volumes += 2 * U(std::popcount(b.lamps)) + 4, out->strands += b.strands, out->groups += over(b.strands, 64), out->points += l.rows;
    out->bodies.push_back(to);
  }
  if (out->bodies.empty()) return nullptr;
  if (out->bodies.size() > 255) throw std::invalid_argument("strands: a frame draws at most 255 bodies of them");
  h.bodies = U(out->bodies.size());
  return out;
}

namespace {
// Without those lines of the frame.
std::shared_ptr<const scene::FrameDescription> without(std::shared_ptr<const scene::FrameDescription> d, const auto& which) {
  if (!d->scene3 || std::ranges::none_of(d->scene3->lines, which)) return d;
  auto scene3 = std::make_shared<scene::Scene3>(*d->scene3);
  std::erase_if(scene3->lines, which);
  scene3->hash = scene::scene3_hash(*scene3);
  auto out = std::make_shared<scene::FrameDescription>(*d);
  out->scene3 = std::move(scene3);
  scene::seal(*out);
  return out;
}
}  // namespace

std::shared_ptr<const scene::FrameDescription> as_moving(std::shared_ptr<const scene::FrameDescription> d) {
  d = without(d, [steps = U(scene::scene3_steps(*d))](const Lines& l) { return l.strand && !has_size(l, steps); });
  if (!d->view || !d->scene3 || !scene::has_strands(*d->scene3) || scene::moving_steps(*d) > 1) return d;
  auto view = std::make_shared<scene::View>(*d->view);
  view->steps.resize(std::max<std::size_t>(scene::scene3_steps(*d), 2), d->view->steps.front());
  view->hash = scene::view_hash(*view);
  auto out = std::make_shared<scene::FrameDescription>(*d);
  out->view = std::move(view);
  scene::seal(*out);
  return out;
}

std::shared_ptr<const scene::FrameDescription> left_out(std::shared_ptr<const scene::FrameDescription> d) {
  return without(std::move(d), [](const Lines& l) { return l.strand != 0; });
}

NodeRef add_strands(GraphBuilder& b, const scene::FrameDescription& d, U width, U height, std::optional<NodeRef> scene) {
  const auto all = FrameStrands::of(d, width, height);
  std::vector<graph::Input> rows, bodies;
  for (const auto& w : all->works) rows.push_back(graph::Input::of(b.add(rows::kKind, {Value::of(w->hash)})));
  for (const auto& body : all->bodies) bodies.push_back(graph::Input::of(add_body(b, d.scene3->lines[body.line])));
  std::vector<graph::Input> casts, shade;
  if (scene) casts.push_back(graph::Input::of(*scene));
  if (all->shades) shade.push_back(graph::Input::of(add_shade(b, d, width, height)));
  return b.add(kStrands, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(width), Value::u32(height), Value::f32(kDrawnWidth), Value::u32(light_extent(all->volumes)[0]), Value::u32(light_extent(all->volumes)[1])}, {rows, bodies, casts, shade});
}

void register_strands(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_strands: " + error); };
  const auto bytes = [](const char* name, U record) { return Component{name, gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, record, gpu::Memory::Scratch, ""}; };
  require(r.add_form({kStrandsForm, {bytes("drawn", sizeof(abi::StrandsDrawn)), bytes("points", abi::kPointBytes), Component{"light", gpu::SlotKind::Texture, gpu::Format::RGBA16Float, gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc}, bytes("work", sizeof(abi::StrandsWork))}, ""}, &error));
  require(r.add_form({kStrandShadeForm, {Component{"picture", gpu::SlotKind::Texture, gpu::Format::RG16Float, gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc}, bytes("shades", abi::kShadeBytes)}, ""}, &error));
  NodeKind k;
  k.id = kStrands;
  k.stage = Stage::Data;
  const auto port = [](const char* name) {
    PortDecl p;
    p.name = name, p.structure = Structure::Records, p.list = true;
    return p;
  };
  k.inputs = {port("rows"), port("bodies"), port("scene"), port("shade")};
  k.inputs[Bodies].structure = k.inputs[Shade].structure = Structure::PerPixel;  // for the picture among its parts
  const auto param = [](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    return p;
  };
  k.params = {param("view", ParamType::Hash), param("scene3", ParamType::Hash), param("width", ParamType::U32), param("height", ParamType::U32), param("drawn", ParamType::F32), param("light_width", ParamType::U32), param("light_height", ParamType::U32)};
  k.output = [](const TypeArgs& a) {
    ProductType t{Domain::Data, Structure::PerPixel, graph::Coverage::None, {}};
    t.raster.grid = Grid::extent(a.params[LightWidth].u, a.params[LightHeight].u);
    return t;
  };
  k.reuse = Reuse::Shared;
  require(r.add_kind(std::move(k), &error));
  Implementation i;
  i.kind = i.id = i.group = kStrands;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kStrandsForm, "", {{rows::kForm}, {kBodyForm}, {rays::kSceneForm}, {kStrandShadeForm}}};
  const auto first = shaders::first(), round = shaders::round(), picks = shaders::picks(), points = shaders::points();
  i.exec.modules = {first, round, picks, points};
  for (const auto& [module, entry] : {std::pair{first, "csOpen"}, {first, "csSeen"}, {first, "csWanted"}, {first, "csArgs"}, {first, "csFirst"}, {round, "csRound"},
                                      {picks, "csPick"}, {picks, "csSum"}, {picks, "csList"}, {points, "csPoints"}})
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("strands.") + entry});
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front()); };
  i.exec.sizes = sizes, i.exec.outputs = outputs, i.exec.cpu = upload, i.exec.record = record, i.exec.judge = judge;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kStrands, gpu::DeviceClass::VulkanCore, {kStrands}, &error));
}

}  // namespace palladion::render::strands
