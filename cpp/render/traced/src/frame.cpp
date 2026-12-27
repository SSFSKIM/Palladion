#include "frame.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <ranges>
#include <stdexcept>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/lit_step.h"
#include "palladion/graph/today.h"
#include "palladion/render/light/lamps.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"

namespace palladion::render::traced::frame {
using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
namespace id_step = view3d::id_step;
namespace {

// traced_walk.slang's.
struct Moment {
  view3d::SurfaceCamera camera;
  float overhead[4], horizon[4], ground[4], mirrored[3][4];
  float near, far;
  U lamps, bit;  // the shutter's moment that a structure knows it by
  view3d::GlintLight::Picture picture;
};
static_assert(sizeof(Moment) == 256);
struct Frame {
  U seed, lamps, lobes, takes, things, has, reach, casting, steps;
  float cell;
  U veiled, none;
  float background[4];
  Moment moment[rays::kMoments];
};
static_assert(sizeof(Frame) == 64 + 8 * 256);
constexpr U kLampCasts = 1u << 7;  // of a lamp's flags
// Which lamps light what and what is in their way, in light/reach.slang's form; none where every one has to do with all. What a lamp
// stands in is not in its way.
std::vector<U> reach_of(const scene::Scene3& s) {
  if (s.lamps_of.empty() && std::ranges::none_of(s.lamps, [](const scene::Lamp& l) { return !l.stands_in.empty(); })) return {};
  std::vector<ir::DrawLamps> at(s.draw_count);
  for (U d = 0; d < s.draw_count; ++d) at[d] = s.lamps_at(d);
  for (U l = 0; l < std::min<std::size_t>(s.lamps.size(), ir::kMostLampBits); ++l)
    for (const U d : s.lamps[l].stands_in) at.at(d).casts &= ~(std::uint64_t(1) << l);
  constexpr U kBefore = 2;  // kReachRows
  std::vector<U> out(kBefore), rows;
  std::map<std::pair<std::uint64_t, std::uint64_t>, U> known;
  for (const ir::DrawLamps& one : at) {
    const auto [row, fresh] = known.try_emplace({one.lights, one.casts}, U(known.size()));
    if (fresh) out.insert(out.end(), {U(one.lights), U(one.lights >> 32), U(one.casts), U(one.casts >> 32)});
    rows.push_back(row->second);
  }
  if (known.size() > 0xffff) throw std::invalid_argument("ALL_LIGHT_UNSUPPORTED: more than 65,535 kinds of things by the lamps that light them");
  out[0] = U(out.size());
  for (std::size_t d = 0; d < rows.size(); d += 2) out.push_back(rows[d] | (d + 1 < rows.size() ? rows[d + 1] << 16 : 0));
  return out;
}

// Whose draw a hit of the opaque casters is: for each first draw of a structure where the others of it are listed. They stand together
// otherwise than those that a view shows, some of which throw no shadow.
std::vector<U> casting_of(const rays::Casters& c, U draws) {
  std::vector<U> out(draws);
  std::vector<std::uint8_t> follows(draws);
  for (const U k : c.next)
    if (k < draws) follows[k] = 1;
  for (U i = 0; i < draws; ++i) {
    out[i] = U(out.size());
    if (!follows[i])
      for (U k = c.next.at(i); k < draws; k = c.next[k]) out.push_back(k);
  }
  return out;
}

// For each draw its first copy among what lets some of a lamp's light through; the others have 0.
std::vector<U> veiled_of(const rays::Casters& c, U draws) {
  std::vector<U> out(draws);
  for (const rays::CopiesOf& one : std::views::reverse(c.copies))  // of several steps' the first
    if (const U draw = one.index & 0xffffff; draw < draws) out[draw] = one.first;
  return out;
}

}  // namespace

view3d::Takes taken_by(const scene::Scene3& s) {
  return view3d::takes_of(s, [](const scene::Draw3&) { return true; });
}
// A frame's background, which it states as sRGB encodes it, as a view shows it.
std::array<float, 3> background_of(const scene::View& v) {
  std::array<float, 3> out;
  for (std::size_t k = 0; k < 3; ++k) {
    const double e = v.background[k];
    out[k] = float(_Float16(float(e <= .04045 ? e / 12.92 : std::pow((e + .055) / 1.055, 2.4))));
  }
  return out;
}
const view3d::FrameData& view_of(const void* frame) {
  const auto& view = regions::FrameContext::from(frame).producers.view;
  if (!view) throw std::invalid_argument("all the light: the frame context holds no view");
  return *view;
}
std::vector<U> steps_of(const scene::FrameDescription& d) { return rays::moment_steps(U(scene::scene3_steps(d))); }

namespace {
// Where what follows a Frame begins, in bytes.
struct Places {
  std::size_t lamps = 0, lobes = 0, takes = 0, reach = 0, casting = 0, veiled = 0, things = 0, bytes = 0;  // `takes`, `reach`, `casting`, `veiled`: 0 for none
};
Places places(const Node& n, const view3d::FrameData& view) {
  const auto even = [](std::size_t b) { return (b + 15) & ~std::size_t(15); };
  const auto& s = *view.source->scene3;
  Places p;
  p.lamps = even(sizeof(Frame)), p.lobes = p.lamps + steps_of(*view.source).size() * view.view3d.lights * sizeof(light::LampRecord);
  p.bytes = even(p.lobes + light::lobe_table().size_bytes());
  if (n.params[kThrough].hash != ir::Hash{}) p.takes = p.bytes, p.bytes = even(p.bytes + taken_by(s).bytes());
  if (const std::size_t words = reach_of(s).size()) p.reach = p.bytes, p.bytes = even(p.bytes + words * sizeof(U)), p.casting = p.bytes, p.bytes = even(p.bytes + 2 * sizeof(U) * s.draw_count);
  if (!n.inputs[Veils].empty()) p.veiled = p.bytes, p.bytes = even(p.bytes + sizeof(U) * s.draw_count);
  p.things = p.bytes, p.bytes += rays::met::bytes(view);
  return p;
}
}  // namespace

std::vector<SlotTemplate> slots() {
  const auto view = id_step::slots();
  return {view[0], view[1], view[id_step::kAddresses], {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"rows", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
}
PassTemplate addresses_pass(const NodeShape& n) { return id_step::addresses_pass(n, {StepRecord, Records, Addresses, Meshes}); }
PassTemplate follows(const char* name, const NodeShape& n) {
  constexpr U cs = gpu::kStageCompute;
  PassTemplate p{name, gpu::PassKind::Compute};
  p.uses = id_step::uses(n);
  p.uses.front().slot = SlotRef::own(Addresses);
  p.uses.push_back({SlotRef::own(Values), Read, cs});
  for (const U port : {U(Seen), U(Casters), U(Veils)})
    if (!n.inputs[port].empty()) p.uses.push_back({SlotRef::input(port, 0), Read, cs});
  p.uses.push_back({SlotRef::own(RowsAt), Read, cs}), p.table = RowsAt;
  for (U r = 0; r < n.inputs[Rows].size(); ++r) p.uses.push_back({SlotRef::input(Rows, std::int32_t(r)), Read, cs});
  return p;
}
Sizes sizes(const SizeContext& c) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (s.error.empty())
    s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses], view.slots[view3d::raster_step::kMeshes], places(*c.nodes[0], view_of(c.frame)).bytes, sizeof(A) * std::max<std::size_t>(c.nodes[0]->inputs[Rows].size(), 1)};
  return s;
}

void put(const CpuContext& c, bool shown) {
  id_step::upload(c);
  const Node& n = *c.nodes[0];
  const auto& view = view_of(c.frame);
  const auto& d = *view.source;
  const auto& s = *d.scene3;
  const Places at = places(n, view);
  std::byte* to = c.stream[Values].data();
  Frame f{};
  f.lamps = view.view3d.lights;
  std::memcpy(&f.seed, n.params[kViewHash].hash.bytes.data(), sizeof f.seed);
  f.has = (n.inputs[Casters].empty() ? 0 : 1) | (n.inputs[Veils].empty() ? 0 : 2) | (shown ? 4 : 0);
  std::ranges::copy(background_of(*d.view), f.background);
  f.cell = float(c.height) / 6;

  const auto steps = steps_of(d);
  const U all = U(scene::scene3_steps(d));
  const auto casting = view3d::casting_lamps(s);
  std::vector<std::byte> one(view3d::lit_step::bytes(view));
  std::vector<view3d::SurfaceCamera> cameras;
  std::vector<view3d::GlintLight::Picture> pictures(steps.size());
  for (std::size_t k = 0; k < steps.size(); ++k) {
    view3d::lit_step::put(view, steps[k], std::min(steps[k], view.view3d.steps3d - 1), c.width, one.data());
    cameras.emplace_back();
    std::memcpy(&cameras.back(), one.data(), sizeof(view3d::SurfaceCamera));
    if (s.picture && !view.view3d.glints.empty()) std::memcpy(&pictures[k], one.data() + view3d::lit_step::glints_at(view) + offsetof(view3d::GlintLight, picture), sizeof pictures[k]);
    for (U l = 0; l < f.lamps; ++l) {
      light::LampRecord lamp;
      std::memcpy(&lamp, one.data() + sizeof(view3d::SurfaceCamera) + l * sizeof lamp, sizeof lamp);
      if (std::ranges::contains(casting, l)) lamp.flags |= kLampCasts;
      std::memcpy(to + at.lamps + (k * f.lamps + l) * sizeof lamp, &lamp, sizeof lamp);
    }
  }
  const double exposure = 1 / (1.2 * std::exp2(double(d.view->exposure_ev100)));
  f.steps = U(steps.size());  // each has as many of the samples, however many of the moments show it
  for (U k = 0; k < f.steps; ++k) {
    const U step = steps[k];
    Moment& moment = f.moment[k];
    U m = 0;
    while (rays::moment_step(m, all) != step) ++m;
    moment.camera = cameras[k], moment.picture = pictures[k], moment.lamps = U((at.lamps + k * f.lamps * sizeof(light::LampRecord)) / 4), moment.bit = 1u << m;
    const auto& sky = s.sky.at(step);
    const std::array<std::array<float, 3>, 3> matte{sky.overhead, sky.horizon, sky.ground};
    for (std::size_t i = 0; i < 3; ++i)
      for (std::size_t c = 0; c < 3; ++c) {
        const float light = float(matte[i][c] * exposure);
        (i == 0 ? moment.overhead : i == 1 ? moment.horizon : moment.ground)[c] = light;
        moment.mirrored[i][c] = sky.apart != 0 ? float(sky.mirrored[i][c] * exposure) : light;
      }
    const auto& eye = d.view->steps[std::min<std::size_t>(step, d.view->steps.size() - 1)];
    const double unit = view3d::unit_ahead(eye);
    moment.near = float(eye.near * unit), moment.far = float(eye.far * unit);
  }
  const auto table = light::lobe_table();
  std::memcpy(to + at.lobes, table.data(), table.size_bytes());
  f.lobes = U(at.lobes / 4);
  if (at.takes) taken_by(s).put(&view, steps[steps.size() / 2], to, at.takes), f.takes = U(at.takes / 4);
  if (const auto reach = reach_of(s); !reach.empty()) std::memcpy(to + at.reach, reach.data(), reach.size() * sizeof(U)), f.reach = U(at.reach / 4);
  if (const auto& opaque = regions::FrameContext::from(c.frame).producers.rays->scenes; at.casting && !n.inputs[Casters].empty()) {
    const std::vector<U> casting = casting_of(*opaque.at(1), s.draw_count);
    std::memcpy(to + at.casting, casting.data(), casting.size() * sizeof(U)), f.casting = U(at.casting / 4);
  }
  if (at.veiled) {
    const std::vector<U> veiled = veiled_of(*regions::FrameContext::from(c.frame).producers.rays->scenes.at(n.inputs[Casters].empty() ? 1 : 2), s.draw_count);  // Things::all's order
    std::memcpy(to + at.veiled, veiled.data(), veiled.size() * sizeof(U)), f.veiled = U(at.veiled / 4);
  }
  f.things = U(at.things / 4);
  const std::vector<U> things = rays::met::things(c.frame, view, *regions::FrameContext::from(c.frame).producers.rays->scenes.at(0));
  std::memcpy(to + at.things, things.data(), things.size() * 4);
  std::memcpy(to, &f, sizeof f);
}

A address_of(const RecordContext& c, const gpu::PassEncoder& e, const SlotRef& at, bool handle) {
  const auto it = std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot);
  if (it == c.tmpl.uses.end()) return 0;
  const U use = c.uses[std::size_t(it - c.tmpl.uses.begin())].at(0);
  return handle ? e.handle(use) : e.address(use);
}
Reads reads(RecordContext& c, const gpu::PassEncoder& e) {
  const Node& n = *c.nodes[0];
  const auto scene = [&](U port) { return n.inputs[port].empty() ? A(0) : address_of(c, e, SlotRef::input(port, 0), true); };
  const TableRow table = c.table(e);
  for (std::size_t k = 0; k < n.inputs[Rows].size() && !table.bytes.empty(); ++k) {
    const A at = address_of(c, e, SlotRef::input(Rows, std::int32_t(k)));
    std::memcpy(table.bytes.data() + k * sizeof at, &at, sizeof at);
  }
  return {address_of(c, e, SlotRef::own(Values)), address_of(c, e, SlotRef::own(Addresses)), scene(Seen), scene(Casters), scene(Veils), table.address};
}

std::vector<ParamDecl> params(const NodeKind& view) {
  std::vector<ParamDecl> out = view.params;
  ParamDecl through;
  through.name = "through", through.type = ParamType::Hash;
  out.push_back(through);
  return out;
}
std::vector<PortDecl> ports(const NodeKind& view) {
  std::vector<PortDecl> out{view.inputs.at(0)};
  for (const char* name : {"seen", "casters", "veils", "rows"}) {
    PortDecl p;
    p.name = name, p.structure = Structure::Records, p.list = true;
    out.push_back(std::move(p));
  }
  return out;
}
std::vector<std::vector<std::string>> forms() { return {view3d::surface_forms(), {rays::kSceneForm}, {rays::kSceneForm}, {rays::kSceneForm}, {rows::kForm}}; }

}  // namespace palladion::render::traced::frame
