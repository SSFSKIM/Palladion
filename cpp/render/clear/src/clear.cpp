#include "palladion/render/clear/clear.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>

#include "../../view3d/src/images_step.h"
#include "frame.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/form.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/sent_grid.h"
#include "palladion/render/view3d/sent_places.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_clear_shaders.h"

namespace palladion::render::clear {
namespace {

using namespace graph;
using enum gpu::Access;
namespace id_step = view3d::id_step;

enum Param : U { kView, kScene, kStep, kLight, kWhole, kSeen, kDull };  // the first three are engine.view3d's, which id_step reads
enum Port : U { Formulas, Front, Opaque, Shares, Round, Mirrored, Thrown, Scene, Rows };
enum Slot : U { StepRecord, Records, Addresses, Meshes, Values, Table, Lists, Bodies, SeenAt, Soft, Fills, Sums, Missed, Ends, Mains, Groups, Report };
constexpr U kLevels = 8, kHead = 12;  // clear.slang's: of the soft pictures; words before the lists
constexpr A kSeenAt = 28, kMissed = 40, kMain = 24;  // bytes of SeenAt, Missed, Main there
constexpr U kRooms = 4;                // the head's: how many there were of each capacity, in their order; and from here on the rooms

struct ClearTable {
  A front_rest, seen_rest, round_rest, mirror_rest, rest;
  A front_k, front_s, seen_k, seen_s, front_more, seen_more, part, a, b, mirror, thrown, light, near, scene;
  U round_room, mirror_room, room, has, round_size, pad;
  view3d::LampShares shares;
  view3d::ManyShares many;
  A knots, rows, moved, sent, linear;
};
static_assert(sizeof(ClearTable) == 19 * 8 + 24 + sizeof(view3d::LampShares) + sizeof(view3d::ManyShares) + 40);
struct Push {
  A frame, shaded, table, lists, bodies, seen, soft, fills, sums, missed, ends, mains, groups;
  U pass, pad;
};
static_assert(sizeof(Push) == shaders::push::clear::g::size && sizeof(Push) <= gpu::kPushBytes);

// The passes, in order.
enum class Does : U { Addresses, Clear, Bodies, Seen, Softer, Fill, First, Between, Again, Follow, Groups, Missed, Join, Exact, ExactJoin, Report };
struct Step {
  Does does;
  U pass = 0;  // clear.slang's
};
std::vector<Step> steps_of(bool dull, bool between, bool soft, U exact) {
  std::vector<Step> out{{Does::Addresses}, {Does::Clear}, {Does::Bodies}, {Does::Seen}, {Does::Fill}, {Does::First, 0}};
  if (exact) {
    for (U k = 0; k < exact; ++k) out.push_back({Does::Exact, k});
    out.push_back({Does::Again, 1});  // for the other surfaces' count, which the judge asks for
    out.push_back({Does::Groups, 2}), out.push_back({Does::ExactJoin, exact}), out.push_back({Does::Report});
    return out;
  }
  if (dull || soft)
    for (U k = 1; k < kLevels; ++k) out.push_back({Does::Softer, k});
  out.push_back({Does::Groups, 0}), out.push_back({Does::Follow, 0});
  if (between) out.push_back({Does::Between, 3}), out.push_back({Does::Groups, 3}), out.push_back({Does::Follow, 3});
  for (const Step s : {Step{Does::Again, 1}, Step{Does::Groups, 1}, Step{Does::Follow, 1}, Step{Does::Groups, 2}, Step{Does::Missed, 2}, Step{Does::Join}, Step{Does::Report}}) out.push_back(s);
  return out;
}
constexpr const char* kEntries[] = {"csBodies", "csSeen", "csSofter", "csFill", "csFirst", "csBetween", "csAgain", "csFollow", "csGroups", "csMissed", "csJoin", "csExact", "csExactJoin"};  // Does' from Bodies on

Fragment plan(std::span<const NodeShape> nodes, bool between, bool soft, U exact) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  const NodeShape& n = nodes.front();
  const bool dull = n.param("dull")->u != 0;
  Fragment f;
  f.cpu = true;
  const auto view = id_step::slots();
  f.slots = {view[0], view[1], view[id_step::kAddresses], {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"table", gpu::SlotKind::Bytes, gpu::Memory::Stream},
             {"lists"}, {"bodies"}, {"seen"}, {"soft"}, {"fills"}, {"sums"}, {"missed"}, {"ends"}, {"mains"}, {"groups"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  const auto shades = [&](const char* name) {
    PassTemplate p{name, gpu::PassKind::Compute};
    auto uses = id_step::uses(n);
    uses.front().slot = SlotRef::own(Addresses);
    p.uses = std::move(uses);
    p.uses.push_back({SlotRef::own(Values), Read, cs});
    const auto reads = [&](U port, std::initializer_list<U> parts) {
      for (U e = 0; e < n.inputs[port].size(); ++e)
        for (const U part : parts) p.uses.push_back({SlotRef::input(port, std::int32_t(e), part), Read, cs});
    };
    for (const U port : {U(Front), U(Opaque)}) reads(port, {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest});
    if (!n.inputs[Formulas].empty()) reads(Opaque, {view3d::SurfacesMoved});
    if (!n.inputs[Shares].empty() && n.inputs[Shares][0].form == view3d::kManySharesForm) reads(Shares, {view3d::ManyLight, view3d::ManyRest, view3d::ManyTables});
    else reads(Shares, {view3d::LampSharesLight, view3d::LampSharesRest});
    for (U e = 0; e < n.inputs[Round].size(); ++e) {
      const std::string& form = n.inputs[Round][e].form;
      const bool grid = form == view3d::kSentGridForm;
      for (const U part : grid ? std::vector<U>{0} : std::vector<U>{view3d::AroundLightPart, view3d::AroundA, view3d::AroundB, view3d::AroundRest}) p.uses.push_back({SlotRef::input(Round, std::int32_t(e), part), Read, cs});
      if (form == view3d::kKnottedForm) p.uses.push_back({SlotRef::input(Round, std::int32_t(e), view3d::AroundKnots), Read, cs});
    }
    reads(Mirrored, {view3d::MirrorLight, view3d::MirrorRest});
    reads(Thrown, {view3d::MirrorLight}), reads(Scene, {0}), reads(Rows, {0});
    p.uses.push_back({SlotRef::own(Table), Read, cs}), p.table = U(Table);
    return p;
  };
  constexpr const char* kNames[] = {"clear.addresses", "clear.lists", "clear.bodies", "clear.seen", "clear.softer", "clear.fill", "clear.first", "clear.between", "clear.again", "clear.follow", "clear.groups", "clear.missed", "clear.join", "clear.exact", "clear.exact.join", "clear.report"};
  for (const Step s : steps_of(dull, between, soft, exact)) {
    if (s.does == Does::Addresses) { f.passes.push_back(id_step::addresses_pass(n, {StepRecord, Records, Addresses, Meshes})); continue; }
    if (s.does == Does::Clear) { f.passes.push_back({kNames[U(s.does)], gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Lists), Write, copy}}, {}, {}}); continue; }
    if (s.does == Does::Report) { f.passes.push_back({kNames[U(s.does)], gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Lists), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}}); continue; }
    PassTemplate p = shades(kNames[U(s.does)]);
    const auto of = [&](U slot, gpu::Access how, U stage = cs) { p.uses.push_back({SlotRef::own(slot), how, stage}); };
    switch (s.does) {
      case Does::Bodies: of(Bodies, Write); break;
      case Does::Seen: of(SeenAt, Write), of(Soft, Write); break;
      case Does::Softer: of(Soft, ReadWrite); break;
      case Does::Fill: of(Bodies, Read), of(Fills, Write); break;
      case Does::First: of(Lists, ReadWrite), of(Sums, Write), of(Ends, Write); break;
      case Does::Between: of(Lists, ReadWrite), of(Sums, ReadWrite), of(Ends, ReadWrite), of(Mains, Read), of(SeenAt, Read), of(Soft, Read); break;
      case Does::Again: of(Lists, ReadWrite), of(Sums, ReadWrite), of(Ends, ReadWrite); break;
      case Does::Groups: of(Lists, ReadWrite), of(Groups, s.pass && !exact ? ReadWrite : Write); break;
      case Does::Follow:
        of(Groups, Read, indirect), of(Lists, ReadWrite), of(Bodies, Read), of(SeenAt, Read), of(Fills, Read), of(Sums, ReadWrite), of(Missed, s.pass ? ReadWrite : Write), of(Ends, ReadWrite), of(Mains, s.pass ? ReadWrite : Write), of(Soft, Read);
        break;
      case Does::Missed: of(Groups, Read, indirect), of(Lists, Read), of(Bodies, Read), of(Fills, Read), of(Missed, Read), of(Sums, ReadWrite); break;
      case Does::Exact: of(Sums, ReadWrite), of(Ends, Read), of(Bodies, Read), of(SeenAt, Read), of(Soft, Read); break;
      default:
        of(Sums, Read), of(Ends, Read);
        if (!exact) of(Mains, Read), of(SeenAt, Read), of(Soft, Read);
        for (const U part : {view3d::MirrorLight, view3d::MirrorRest, view3d::MirrorNear}) p.uses.push_back({SlotRef::output(graph::Port::Main, part), Write, cs});
        break;
    }
    f.passes.push_back(std::move(p));
  }
  f.judged = {{"clear solids", {Report}}};
  f.capacities = {"pixels", "again", "missed", "rest"};
  return f;
}

A roomier(A learned) { return learned + learned / 4; }
struct Rooms {
  A pixels, again, missed, rest;
};
Rooms rooms(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  const auto one = [&](std::size_t k, A first, A most) { return (std::min(most, c.learned[k] ? roomier(*c.learned[k]) : first) + 63) / 64 * 64; };
  return {one(0, view3d::first_room(pixels, 3, 360), pixels), one(1, view3d::first_room(pixels, 3, 360), 7 * pixels), one(2, view3d::first_room(pixels, 4, 360), 64 * pixels), one(3, view3d::first_rest(pixels), 3 * pixels)};
}
A soft_cells(A width, A height) {
  A all = width * height;
  for (U k = 1; k < kLevels; ++k) all += ((width >> k) + 1) * ((height >> k) + 1);
  return all;
}

Sizes sizes(const SizeContext& c) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (!s.error.empty()) return s;
  const auto& f = *context(c.frame).producers.view;
  const Solids& solids = solids_of(c.frame);
  if (view3d::sends(*f.source->scene3) > c.nodes[0]->inputs[Round].size()) { s.error = "clear solids: no grid of what the frame's surfaces send on (engine.sent_grid)"; return s; }
  const Rooms room = rooms(c);
  const A pixels = A(c.width) * c.height, bodies = solids.all.size();
  s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses], view.slots[view3d::raster_step::kMeshes], places(f, solids).bytes, sizeof(ClearTable) + sizeof(A) * c.nodes[0]->inputs[Rows].size(),
             4 * (kHead + room.pixels + room.again), kBody * bodies, kSeenAt * pixels, 8 * soft_cells(c.width, c.height), 192 * bodies, 12 * (4 * room.pixels + room.rest), kMissed * room.missed, 8 * pixels, kMain * room.pixels, 64, 4 * kHead};
  if (c.dispatch_limit && (std::max(c.width, c.height) + 7) / 8 > c.dispatch_limit) s.error = "clear solids: more tiles in a row than one dispatch covers";
  else if (pixels > 1u << 24) s.error = "clear solids: more pixels than their lists name";
  else if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "clear solids: a slot exceeds the contiguous byte limit";
  return s;
}

void put(const CpuContext& c, const ClearQuality& q) {
  id_step::upload(c);
  const Node& n = *c.nodes[0];
  const U steps = U(scene::scene3_steps(*context(c.frame).producers.view->source));
  ClearFrame f{};
  if (!n.inputs[Shares].empty()) std::ranges::copy(view3d::shares_where(*context(c.frame).producers.view->source->scene3), f.casts);
  f.faces = steps > 1 ? std::max(q.faces / 2, 12u) : q.faces, f.places = q.places, f.least = f.least_there = float(q.least) / 1000, f.shared = float(q.shared) / 100, f.more = q.more, f.all = q.all;
  // A shutter's two views follow half as many rays each, and other pixels first.
  f.filters = q.between >> 1 & 1, f.between = q.between & 1 ? 1 | (n.params[kStep].u * 2 > steps ? 6 : 0) : 0, f.straight = float(q.straight) / 100, f.large = 1.4f, f.even = .02f;
  f.room = U(c.sizes.output_bytes[0][view3d::MirrorRest] / view3d::kMirrorBytes);
  f.missed = U(c.sizes.slots[Missed] / kMissed);
  f.pixels = U((c.sizes.slots[Sums] / 12 - f.room) / 4);
  f.listed = U(c.sizes.slots[Lists] / 4 - kHead - f.pixels);
  put_frame(c.frame, f, n.params[kStep].u, n.params[kLight].u, c.width, c.stream[Values].data());
}

void record(RecordContext& c, bool between, bool soft, U exact) {
  const Node& n = *c.nodes[0];
  const bool dull = n.params[kDull].u != 0;
  const Step step = steps_of(dull, between, soft, exact).at(c.template_index);
  const auto pipelines = view3d::images_step::of_frame(c, !context(c.frame).producers.view->view3d.images.empty());
  switch (step.does) {
    case Does::Addresses: return id_step::record_addresses(c, pipelines[0]);
    case Does::Clear: c.list.fill(c.pass, 0, 4 * kHead, 0); return;
    case Does::Report: c.list.copy(c.pass, 0, 0, 4 * kHead); return;
    default: break;
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto find = [&](const SlotRef& at) { return U(std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot) - c.tmpl.uses.begin()); };
  const auto address = [&](const SlotRef& at) -> A {
    const U u = find(at);
    return u < c.tmpl.uses.size() ? e->address(c.uses[u].at(0)) : 0;
  };
  const auto handle = [&](const SlotRef& at) -> A {
    const U u = find(at);
    return u < c.tmpl.uses.size() ? e->handle(c.uses[u].at(0)) : 0;
  };
  const auto in = [](U port, U part = 0, U element = 0) { return SlotRef::input(port, std::int32_t(element), part); };
  const auto out = [](U part) { return SlotRef::output(graph::Port::Main, part); };
  const auto bytes_of = [&](const SlotRef& at) -> A {
    const U u = find(at);
    return u < c.tmpl.uses.size() ? c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + u].slot].bytes : 0;
  };
  ClearTable to{};
  to.front_rest = address(in(Front, view3d::SurfacesRest)), to.front_k = handle(in(Front, view3d::SurfacesK)), to.front_s = handle(in(Front, view3d::SurfacesS)), to.front_more = handle(in(Front, view3d::SurfacesMore));
  to.seen_rest = address(in(Opaque, view3d::SurfacesRest)), to.seen_k = handle(in(Opaque, view3d::SurfacesK)), to.seen_s = handle(in(Opaque, view3d::SurfacesS)), to.seen_more = handle(in(Opaque, view3d::SurfacesMore));
  const auto& view = *context(c.frame).producers.view;
  const bool sends = view3d::sends(*view.source->scene3);  // the grid of that is the last of its port
  if (n.inputs[Round].size() > sends)
    to.round_rest = address(in(Round, view3d::AroundRest)), to.part = handle(in(Round, view3d::AroundLightPart)), to.a = handle(in(Round, view3d::AroundA)), to.b = handle(in(Round, view3d::AroundB)),
    to.round_room = U(bytes_of(in(Round, view3d::AroundRest)) / view3d::kAroundBytes), to.has |= 1,
    to.knots = address(in(Round, view3d::AroundKnots)), to.round_size = [&] {
      const auto& of = c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + find(in(Round, view3d::AroundLightPart))].slot].texture;
      return of.width | of.height << 16;
    }();
  if (sends) to.sent = handle(in(Round, 0, U(n.inputs[Round].size()) - 1)), to.linear = view.smooth();
  if (!n.inputs[Mirrored].empty())
    to.mirror_rest = address(in(Mirrored, view3d::MirrorRest)), to.mirror = handle(in(Mirrored, view3d::MirrorLight)), to.mirror_room = U(bytes_of(in(Mirrored, view3d::MirrorRest)) / view3d::kMirrorBytes), to.has |= 2;
  if (!n.inputs[Thrown].empty()) to.thrown = handle(in(Thrown, view3d::MirrorLight)), to.has |= 4;
  to.rest = address(out(view3d::MirrorRest)), to.light = handle(out(view3d::MirrorLight)), to.near = handle(out(view3d::MirrorNear));
  to.room = U(bytes_of(out(view3d::MirrorRest)) / view3d::kMirrorBytes);
  if (!n.inputs[Scene].empty()) to.scene = handle(in(Scene));
  if (!n.inputs[Shares].empty() && find(in(Shares, view3d::ManyTables)) < c.tmpl.uses.size()) {
    const auto of = [&](U part) { return in(Shares, part); };
    const view3d::ManyPlaces t = view3d::ManyPlaces::of(c.width, c.height);
    to.many = {address(of(view3d::ManyTables)), address(of(view3d::ManyRest)), handle(of(view3d::ManyLight)), U(bytes_of(of(view3d::ManyRest)) / 8), U(t.blocks), U(t.alone),
               U((bytes_of(of(view3d::ManyTables)) - t.alone) / view3d::kManyAloneBytes), t.across, t.down};
    to.has |= 8;
  } else if (const U nodes = U(n.inputs[Shares].size())) {
    to.has |= 16;
    to.shares.room = UINT32_MAX;
    for (U k = 0; k < nodes; ++k) {
      to.shares.room = U(std::min<A>(to.shares.room, bytes_of(in(Shares, view3d::LampSharesRest, k)) / 4));
      to.shares.part[k] = {address(in(Shares, view3d::LampSharesRest, k)), handle(in(Shares, view3d::LampSharesLight, k))};
    }
  }
  if (bytes_of(in(Opaque, view3d::SurfacesMoved)) > sizeof(U)) to.moved = address(in(Opaque, view3d::SurfacesMoved));  // else a word that says nothing
  const TableRow row = c.table(*e);
  if (!row.bytes.empty()) {
    to.rows = row.address + sizeof to;  // they follow
    std::memcpy(row.bytes.data(), &to, sizeof to);
    for (U k = 0; k < n.inputs[Rows].size(); ++k) {
      const A at = address(in(Rows, 0, k));
      std::memcpy(row.bytes.data() + sizeof to + k * sizeof at, &at, sizeof at);
    }
  }
  const auto own = [&](U slot) { return address(SlotRef::own(slot)); };
  const Push p{own(Values), own(Addresses), row.address, own(Lists), own(Bodies), own(SeenAt), own(Soft), own(Fills), own(Sums), own(Missed), own(Ends), own(Mains), own(Groups), step.pass, 0};
  const U entry = U(step.does) - U(Does::Bodies);
  gpu::Pipeline* pipeline = pipelines[1 + (dull ? std::size(kEntries) - (exact ? 0 : 2) : 0) + entry];
  const U bodies = U(solids_of(c.frame).all.size());
  switch (step.does) {
    case Does::Bodies: e->dispatch(pipeline, &p, sizeof p, (bodies + 15) / 16, 1); break;
    case Does::Fill: e->dispatch(pipeline, &p, sizeof p, bodies, 1); break;
    case Does::Groups: e->dispatch(pipeline, &p, sizeof p, 1, 1); break;
    case Does::Softer: e->dispatch(pipeline, &p, sizeof p, ((c.width >> step.pass) + 8) / 8, ((c.height >> step.pass) + 8) / 8); break;
    case Does::Follow:
    case Does::Missed: e->dispatchIndirect(pipeline, &p, sizeof p, c.uses[find(SlotRef::own(Groups))].at(0), 16 * step.pass); break;
    default: e->dispatch(pipeline, &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8); break;
  }
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, kHead> w{};
  if (!words.empty() && words[0].size() >= sizeof w) std::memcpy(w.data(), words[0].data(), sizeof w);
  for (U k = 0; k < kRooms; ++k) {
    if (w[k] > w[kRooms + k]) j.overflowed(k, w[k]);
    else j.needed(k, w[k]);
  }
  return j;
}

}  // namespace

std::string clear_group(const ClearQuality& q) { return std::to_string(q.faces) + "." + std::to_string(q.places) + "." + std::to_string(q.more) + "." + std::to_string(q.all) + "." + std::to_string(q.least) + "." + std::to_string(q.shared) + "." + std::to_string(q.between) + "." + std::to_string(q.straight); }

NodeRef Solids::add(GraphBuilder& b, const scene::FrameDescription& d, const std::vector<Input>& formulas, NodeRef front, NodeRef drawn, const std::vector<Input>& shares, const std::vector<Input>& around,
                    const std::vector<Input>& mirrored, const std::vector<Input>& thrown, U step, U light, bool whole) const {
  if (!seen) throw std::logic_error("clear solids: a view with one shows none");
  return b.add(kClear, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(step), Value::u32(light), Value::boolean(whole), Value::of(seen->key), Value::boolean(dull)},
               {formulas, {Input::of(front)}, {Input::of(drawn)}, shares, around, mirrored, thrown, {Input::of(rays::add_scene(b, *seen))}, rays::met::add_looks(b, d)});
}

void register_clear(Registry& r, bool quick) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_clear: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  if (!view || !r.kind(view3d::kLit) || !r.kind(rays::kSceneRays)) throw std::logic_error("register_clear: after the lit view's kinds and the rays'");
  PortDecl front, opaque, shares, around, mirrored, thrown, scene, rows;
  front.name = "front", opaque.name = "seen";
  shares.name = "shares", around.name = "around", mirrored.name = "mirrored", thrown.name = "thrown", scene.name = "scene", rows.name = "rows";
  for (PortDecl* p : {&shares, &around, &mirrored, &thrown, &scene, &rows}) p->list = true;
  scene.structure = rows.structure = Structure::Records;
  NodeKind k;
  k.id = kClear;
  k.stage = Stage::Data;
  k.inputs = {view->inputs.at(0), front, opaque, shares, around, mirrored, thrown, scene, rows};
  k.params = view->params;
  const auto param = [&](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  };
  param("light", ParamType::U32), param("whole", ParamType::Bool), param("seen", ParamType::Hash), param("dull", ParamType::Bool), k.params.back().shape = true;
  k.output = as_port(Front);  // as large as the surfaces
  k.reuse = Reuse::Frame;     // it has records beside its surfaces' own
  require(r.add_kind(k, &error));

  view3d::ensure_surface_forms(r);
  for (const ClearQuality& quality : kClearQualities) require(r.add_implementation(clear_implementation(quality), &error));
  require(r.prefer(kClear, gpu::DeviceClass::VulkanCore, {clear_group(kClearQualities[quick])}, &error));
  register_thrown(r, quick), register_hidden(r);
}

Implementation clear_implementation(const ClearQuality& quality, const ExactKernels& exact) {
  const auto addresses = id_step::addresses_pipeline();
  const U passes = exact.passes;
  const bool between = (quality.between & 1) && !passes, soft = quality.between & 2;
  Implementation i;
  i.kind = kClear;
  i.group = i.id = passes ? "exact." + std::to_string(passes * quality.faces) : clear_group(quality);
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
  i.forms = {view3d::kMirrorForm, "", {view3d::surface_forms(), {view3d::kSurfacesForm}, {view3d::kSurfacesForm, view3d::kDrawnForm}, {view3d::kLampSharesForm, view3d::kManySharesForm}, {view3d::kAroundForm, view3d::kKnottedForm, view3d::kSentGridForm}, {view3d::kMirrorForm}, {view3d::kMirrorForm}, {rays::kSceneForm}, {rows::kForm, shapes::kTableForm}}};
  auto& x = i.exec;
  x.modules = {addresses.module, passes ? exact.plain : shaders::clear(), passes ? exact.dull : shaders::clear_dull()};
  x.pipelines = {addresses};
  for (const U dull : {1u, 2u})
    for (const char* entry : std::span(kEntries).first(std::size(kEntries) - (passes ? 0 : 2))) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[dull], entry, std::string(dull == 2 ? "clear.dull." : "clear.") + entry});
  const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{x.modules[1], passes ? exact.plain_images : shaders::clear_images()}, {x.modules[2], passes ? exact.dull_images : shaders::clear_dull_images()}};
  view3d::images_step::with_images(x, pairs);
  x.plan = [=](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, between, soft, passes); };
  if (passes) x.plan_reads = "passes " + std::to_string(passes);  // the exact ones' name has their product with the faces
  x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rooms(c).rest * view3d::kMirrorBytes, 0}}; };
  x.sizes = sizes, x.judge = judge;
  x.record = [=](RecordContext& c) { record(c, between, soft, passes); };
  x.cpu = [quality](const CpuContext& c) { put(c, quality); };
  return i;
}

}  // namespace palladion::render::clear
