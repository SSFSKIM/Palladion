#include "sends.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <tuple>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/lit_step.h"
#include "frame.h"
#include "palladion/ir/hash.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/sent_grid.h"
#include "palladion/render/view3d/surfaces.h"

namespace palladion::render::sky::sends {
using namespace graph;
using enum gpu::Access;
namespace id_step = view3d::id_step;

NodeKind kind(const Registry& r) {
  const NodeKind* view = r.kind("engine.view3d");
  if (!view) throw std::logic_error("a node of a view's rays: after the view");
  PortDecl seen, shares, round, scene, casters, veils, materials, rows;
  shares.name = "shares", shares.list = true;
  round.name = "around", round.list = true;
  seen.name = "seen", scene.name = "scene", scene.structure = Structure::Records;
  casters = scene, veils = scene, casters.name = "casters", veils.name = "veils", casters.list = veils.list = true;
  materials.name = "materials", materials.list = true;
  rows = scene, rows.name = "rows", rows.list = true;
  NodeKind k;
  k.stage = Stage::Data;
  k.inputs = {view->inputs.at(0), seen, shares, round, scene, casters, veils, materials, rows};
  k.params = view->params;
  const auto param = [&](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  };
  param("light", ParamType::U32), param("whole", ParamType::Bool), param("through", ParamType::Hash), param("reach", ParamType::F32), param("casters", ParamType::U32), param("veils", ParamType::U32);
  k.output = as_port(Seen);
  return k;
}
std::vector<std::vector<std::string>> forms() {
  return {view3d::surface_forms(), {view3d::kSurfacesForm, view3d::kDrawnForm}, {view3d::kLampSharesForm, view3d::kManySharesForm}, {view3d::kAroundForm, view3d::kKnottedForm, view3d::kSentGridForm}, {rays::kSceneForm}, {rays::kSceneForm}, {rays::kSceneForm}, {view3d::kMaterialsForm}, {rows::kForm}};
}
Made made(GraphBuilder& b, const scene::FrameDescription& d, const std::vector<Input>& formulas, NodeRef surfaces, const std::optional<NodeRef>& scene, const std::vector<Input>& materials, U step, U light, bool whole, std::span<const std::array<std::optional<NodeRef>, 2>> casters) {
  // The scenes of the lamps' nodes, each once.
  std::array<std::vector<Input>, 2> scenes;
  std::array<U, 2> which{};
  for (std::size_t k = 0; k < casters.size(); ++k)
    for (const std::size_t sheer : {0, 1}) {
      if (!casters[k][sheer]) continue;
      auto& all = scenes[sheer];
      std::size_t at = 0;
      while (at < all.size() && all[at].node.index != casters[k][sheer]->index) ++at;
      if (at == all.size()) all.push_back(Input::of(*casters[k][sheer]));
      which[sheer] |= U(at + 1) << 4 * k;
    }
  return {{Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(step), Value::u32(light), Value::boolean(whole), Value::of(taken_by(*d.scene3).hash), Value::f32(d.around->sky ? d.around->reach : -d.around->reach), Value::u32(which[0]), Value::u32(which[1])},
          {formulas, {Input::of(surfaces)}, {}, {}, scene ? std::vector{Input::of(*scene)} : std::vector<Input>{}, scenes[0], scenes[1], materials, rays::met::add_looks(b, *d.scene3)}};
}

const view3d::FrameData& view_of(const void* frame) {
  const auto& view = regions::FrameContext::from(frame).producers.view;
  if (!view) throw std::invalid_argument("sky mirror: the frame context holds no view");
  return *view;
}
namespace {
// Other numbers for each place that a camera stands in, so that grain is another one from frame to frame while it moves, which the
// eye averages; and the same where it rests, whatever the shutter, where what is still would else shimmer.
U set_of(const scene::CameraStep& c) {
  std::array<float, 18> words;
  std::ranges::copy(c.view_from_world, words.begin());
  words[16] = c.vertical_fov, words[17] = c.ortho_height;
  const auto bytes = std::as_bytes(std::span(words));
  U out;
  std::memcpy(&out, ir::blake3({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()}).bytes.data(), sizeof out);
  return out;
}
// Whether a draw is elsewhere, or of another shape, from one step of the shutter to another.
bool moves(const scene::Draw3& d) {
  return d.model.size() > 1 || (d.kind == scene::Draw3::Kind::Kernel && exprnodes::leaf_steps(d.kernel) > 1) || (d.kind == scene::Draw3::Kind::Shape && shapes::steps_of(*d.shape) > 1) ||
         (d.copied && (d.copied->below.size() > 1 || rows::layout_of(*d.copied->places).steps > 1));
}
constexpr std::size_t kManySetBytes = 64;  // a byte a lamp
}  // namespace
Places places(const Node& n, const view3d::FrameData& view) {
  const auto even = [](std::size_t b) { return (b + 15) & ~std::size_t(15); };
  const auto& s = *view.source->scene3;
  Places p;
  p.bytes = even(sizeof(MirrorFrame) + view3d::lit_step::bytes(view));
  if (n.params[kThrough].hash != ir::Hash{}) p.takes = p.bytes, p.bytes = even(p.bytes + taken_by(s).bytes());
  if (std::ranges::any_of(s.lamps, [](const scene::Lamp& l) { return !l.stands_in.empty(); })) p.stands = p.bytes, p.bytes = even(p.bytes + (view3d::many_lamps(s) ? 2 : 1) * sizeof(U) * s.draw_count);
  if (view3d::many_lamps(s)) p.sets = p.bytes, p.bytes = even(p.bytes + kManySetBytes);
  bool some = false, throws = false;
  s.each_draw([&](U, const scene::Draw3& d) { some = some || moves(d), throws = throws || d.material.throws != 1; });
  if (some) p.moves = p.bytes, p.bytes = even(p.bytes + sizeof(U) * ((s.draw_count + 31) / 32));
  if (throws) p.throws = p.bytes, p.bytes = even(p.bytes + sizeof(float) * s.draw_count);
  p.begins = p.bytes, p.bytes = even(p.bytes + sizeof(float) * s.draw_count);
  p.things = p.bytes, p.bytes += rays::met::bytes(view);
  return p;
}

void put(const CpuContext& c, MirrorFrame f, std::byte* to, bool whole) {
  const Node& n = *c.nodes[0];
  const auto& view = view_of(c.frame);
  const auto& d = *view.source;
  const auto& s = *d.scene3;
  const U step = n.params[kStep].u, light = n.params[kLight].u;
  const Places at = places(n, view);
  f.set = set_of(d.view->steps[std::min<std::size_t>(step, d.view->steps.size() - 1)]);
  f.mask = moments_of(step, U(scene::scene3_steps(d)), whole || n.params[kWhole].u != 0);
  const U steps = U(scene::scene3_steps(d));
  f.alone = 1u << std::min((2 * step + 1) * rays::kMoments / (2 * steps), rays::kMoments - 1);
  f.reach = std::abs(n.params[kReach].f[0]);
  f.lit = sizeof f / 4, f.lamps = view.view3d.lights, f.glints = U((sizeof f + view3d::lit_step::glints_at(view)) / 4), f.lights = view3d::lit_step::reach_at(view) ? U((sizeof f + view3d::lit_step::reach_at(view)) / 4) : 0;
  if (at.sets) {
    f.sets = U(at.sets / 4);
    std::array<std::uint8_t, kManySetBytes> by{};
    const auto sets = view3d::share_nodes(s, U(kManySetBytes));
    for (std::size_t k = 0; k < sets.size(); ++k)
      for (const U lamp : sets[k]) by.at(lamp) = std::uint8_t(k + 1);
    std::memcpy(to + at.sets, by.data(), by.size());
  } else if (!n.inputs[Casters].empty() || !n.inputs[Veils].empty()) {
    std::ranges::copy(view3d::shares_where(s), f.casts);
  }
  view3d::lit_step::put(view, step, light, c.width, to + sizeof f);
  if (at.takes) taken_by(s).put(&view, step, to, at.takes), f.takes = U(at.takes / 4);
  if (at.stands) {
    f.stands = U(at.stands / 4);
    const std::size_t words = at.sets ? 2 : 1;  // a draw
    std::vector<U> in(words * s.draw_count);
    for (std::size_t k = 0; k < std::min<std::size_t>(s.lamps.size(), 32 * words); ++k)
      for (const U draw : s.lamps[k].stands_in) in.at(words * draw + k / 32) |= 1u << k % 32;
    std::memcpy(to + at.stands, in.data(), in.size() * sizeof(U));
  }
  if (at.moves) {
    f.moves = U(at.moves / 4);
    std::vector<U> which((s.draw_count + 31) / 32);
    s.each_draw([&](U i, const scene::Draw3& d) { which[i / 32] |= U(moves(d)) << i % 32; });
    std::memcpy(to + at.moves, which.data(), which.size() * sizeof(U));
  }
  const auto seen_by = view3d::surface_camera(d.view->steps[std::min<std::size_t>(step, d.view->steps.size() - 1)], c.width, c.height);
  if (const std::vector<float> starts = view3d::draw_starts(view, seen_by, step); !starts.empty()) {
    f.begins = U(at.begins / 4);
    std::memcpy(to + at.begins, starts.data(), starts.size() * sizeof(float));
  }
  if (at.throws) {
    f.throws = U(at.throws / 4);
    s.each_draw([&](U i, const scene::Draw3& d) { std::memcpy(to + at.throws + 4 * std::size_t(i), &d.material.throws, 4); });
  }
  f.things = U(at.things / 4);
  const std::vector<U> things = rays::met::things(c.frame, view, *regions::FrameContext::from(c.frame).producers.around->scenes.at(0));
  std::memcpy(to + at.things, things.data(), things.size() * 4);
  std::memcpy(to, &f, sizeof f);
}

std::vector<UseTemplate> uses(const NodeShape& n, SlotRef addresses, SlotRef values) {
  constexpr U cs = gpu::kStageCompute;
  PassTemplate p;
  auto uses = id_step::uses(n);
  uses.front().slot = addresses;
  p.uses = std::move(uses);
  p.uses.push_back({values, Read, cs});
  for (const U part : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) p.uses.push_back({SlotRef::input(Seen, 0, part), Read, cs});
  if (!n.inputs[Formulas].empty()) p.uses.push_back({SlotRef::input(Seen, 0, view3d::SurfacesMoved), Read, cs});
  for (U e = 0; e < n.inputs[Shares].size(); ++e)
    for (U part = 0; part < (n.inputs[Shares][e].form == view3d::kManySharesForm ? 3 : 2); ++part) p.uses.push_back({SlotRef::input(Shares, std::int32_t(e), part), Read, cs});
  for (U e = 0; e < n.inputs[Round].size(); ++e) {
    const std::string& form = n.inputs[Round][e].form;
    if (form == view3d::kSentGridForm) p.uses.push_back({SlotRef::input(Round, std::int32_t(e), 0), Read, cs});
    else
      for (const U part : {view3d::AroundLightPart, view3d::AroundA, view3d::AroundB, view3d::AroundRest}) p.uses.push_back({SlotRef::input(Round, std::int32_t(e), part), Read, cs});
    if (form == view3d::kKnottedForm) p.uses.push_back({SlotRef::input(Round, std::int32_t(e), view3d::AroundKnots), Read, cs});
  }
  if (!n.inputs[Materials].empty())
    for (const U part : {view3d::MaterialsFirst, view3d::MaterialsRest}) p.uses.push_back({SlotRef::input(Materials, 0, part), Read, cs});
  for (const U port : {U(Scene), U(Casters), U(Veils)})
    for (U e = 0; e < n.inputs[port].size(); ++e) p.uses.push_back({SlotRef::input(port, std::int32_t(e)), Read, cs});
  for (U e = 0; e < n.inputs[Rows].size(); ++e) p.uses.push_back({SlotRef::input(Rows, std::int32_t(e)), Read, cs});
  return std::move(p.uses);
}

U Reads::find(const SlotRef& at) const { return U(std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot) - c.tmpl.uses.begin()); }
A Reads::address(const SlotRef& at) const {
  const U u = find(at);
  return u < c.tmpl.uses.size() ? e.address(c.uses[u].at(0)) : 0;
}
A Reads::handle(const SlotRef& at) const {
  const U u = find(at);
  return u < c.tmpl.uses.size() ? e.handle(c.uses[u].at(0)) : 0;
}
// A pass's uses are fewer than its template's where two of those name one slot, as a lamp's scene and that of all things can.
const gpu::SlotDecl& Reads::slot(U use) const { return c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + c.uses[use].at(0)].slot]; }
A Reads::bytes(const SlotRef& at) const {
  const U u = find(at);
  return u < c.tmpl.uses.size() ? slot(u).bytes : 0;
}
MirrorTable table(const Reads& r, bool sent) {
  RecordContext& c = r.c;
  const Node& n = *c.nodes[0];
  const auto seen = [](U part) { return SlotRef::input(Seen, 0, part); };
  // The last of that port is the grid; before it, or not, how much of the light arrives.
  const bool lit = n.inputs[Round].size() > sent;
  const auto round = [&](U part) { return SlotRef::input(Round, lit ? 0 : -1, part); };
  MirrorTable to{};
  to.others = r.address(seen(view3d::SurfacesRest)), to.k = r.handle(seen(view3d::SurfacesK)), to.s = r.handle(seen(view3d::SurfacesS)), to.more = r.handle(seen(view3d::SurfacesMore));
  to.round_rest = r.address(round(view3d::AroundRest)), to.part = r.handle(round(view3d::AroundLightPart)), to.a = r.handle(round(view3d::AroundA)), to.b = r.handle(round(view3d::AroundB)), to.knots = r.address(round(view3d::AroundKnots));
  if (!n.inputs[Scene].empty()) to.scene = r.handle(SlotRef::input(Scene, 0));
  if (sent) to.sent = r.handle(SlotRef::input(Round, std::int32_t(n.inputs[Round].size()) - 1, 0)), to.linear = view_of(c.frame).smooth();
  if (!n.inputs[Materials].empty()) {
    const auto made = [](U part) { return SlotRef::input(Materials, 0, part); };
    to.material_rest = r.address(made(view3d::MaterialsRest)), to.material_first = r.handle(made(view3d::MaterialsFirst)), to.material_room = U(r.bytes(made(view3d::MaterialsRest)) / 16);
  }
  if (const SlotRef moved = seen(view3d::SurfacesMoved); r.bytes(moved) > sizeof(U)) to.moved = r.address(moved);  // else a word that says nothing
  if (lit) {
    to.round_room = U(r.bytes(round(view3d::AroundRest)) / view3d::kAroundBytes);
    const auto& of = r.slot(r.find(round(view3d::AroundLightPart))).texture;
    to.round_size = of.width | of.height << 16;
  }
  if (const SlotRef tables = SlotRef::input(Shares, 0, view3d::ManyTables); r.find(tables) < c.tmpl.uses.size()) {
    const auto of = [](U part) { return SlotRef::input(Shares, 0, part); };
    const view3d::ManyPlaces t = view3d::ManyPlaces::of(c.width, c.height);
    to.many = {r.address(of(view3d::ManyTables)), r.address(of(view3d::ManyRest)), r.handle(of(view3d::ManyLight)), U(r.bytes(of(view3d::ManyRest)) / 8), U(t.blocks), U(t.alone),
               U((r.bytes(of(view3d::ManyTables)) - t.alone) / view3d::kManyAloneBytes), t.across, t.down};
  } else if (const U nodes = U(n.inputs[Shares].size())) {
    to.shares.room = UINT32_MAX;
    for (U e = 0; e < nodes; ++e) {
      const SlotRef rest = SlotRef::input(Shares, std::int32_t(e), view3d::LampSharesRest);
      to.shares.room = U(std::min<A>(to.shares.room, r.bytes(rest) / 4));
      to.shares.part[e] = {r.address(rest), r.handle(SlotRef::input(Shares, std::int32_t(e), view3d::LampSharesLight))};
    }
  }
  // What is in the way of each of the lamps' nodes, by its place among those that the ports have: node k's in kOpaque's digit k, from 1.
  to.has = lit ? 4 : 0;
  for (const auto& [port, param, all, bit] : {std::tuple{U(Casters), kOpaque, &to.casters, 8u}, std::tuple{U(Veils), kSheer, &to.veils, 16u}})
    for (U k = 0; k < view3d::kMostNodes; ++k)
      if (const U which = n.params[param].u >> 4 * k & 15) (*all)[k] = r.handle(SlotRef::input(port, std::int32_t(which - 1))), to.has |= 1u << (bit + k);
  return to;
}
TableRow put_table(const Reads& r, MirrorTable to) {
  const Node& n = *r.c.nodes[0];
  const TableRow row = r.c.table(r.e);
  if (!row.bytes.empty()) {
    to.rows = row.address + sizeof to;  // they follow
    std::memcpy(row.bytes.data(), &to, sizeof to);
    for (U k = 0; k < n.inputs[Rows].size(); ++k) {
      const A at = r.address(SlotRef::input(Rows, std::int32_t(k)));
      std::memcpy(row.bytes.data() + sizeof to + k * sizeof at, &at, sizeof at);
    }
  }
  return row;
}

}  // namespace palladion::render::sky::sends
