#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "palladion/render/kept/nodes.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shadows/placed.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_kept_shaders.h"

namespace palladion::render::kept {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute, cp = gpu::kStageCopy;

const view3d::FrameData& view_of(const void* frame) {
  const auto* view = regions::FrameContext::from(frame).producers.view.get();
  if (!view) throw std::invalid_argument("light from keys: the frame context holds no view");
  return *view;
}
const FrameData& keys_of(const void* frame) {
  const auto* kept = regions::FrameContext::from(frame).producers.kept.get();
  if (!kept) throw std::invalid_argument("light from keys: the frame context holds no keys");
  return *kept;
}
U step_of(const Node& n, std::size_t param) { return n.params.at(param).u; }
view3d::SurfaceCamera camera_of(const view3d::FrameData& view, U step, U width) {
  const auto& steps = view.source->view->steps;
  return view3d::surface_camera(steps[std::min<std::size_t>(step, steps.size() - 1)], view.width, view.height, (width - view.width) / 2);
}
U groups(U n) { return (n + 7) / 8; }
A cells(U width, U height) { return A((width + 3) / 4) * ((height + 3) / 4) * 16; }  // there.slang, pixelIn: pixels, a cell's whole
UseTemplate own(U slot, gpu::Access access, U stages = cs) { return {SlotRef::own(slot), access, stages}; }
UseTemplate in(U port, std::int32_t element, U component, gpu::Access access = Read) { return {SlotRef::input(port, element, component), access, cs}; }
UseTemplate out(U component, gpu::Access access) { return {SlotRef::output(Port::Main, component), access, cs}; }
PassTemplate pass(std::string name, std::vector<UseTemplate> uses, gpu::PassKind kind = gpu::PassKind::Compute) {
  PassTemplate p;
  p.name = std::move(name), p.kind = kind, p.uses = std::move(uses);
  return p;
}
SlotTemplate stream(const char* name) { return {name, gpu::SlotKind::Bytes, gpu::Memory::Stream}; }
/// The bytes of the slot that a pass uses, by what it names it as.
A bytes_of(const RecordContext& c, const SlotRef& at) {
  const auto it = std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot);
  if (it == c.tmpl.uses.end()) return 0;
  const auto& uses = c.uses[std::size_t(it - c.tmpl.uses.begin())];
  return uses.empty() ? 0 : c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + uses[0]].slot].bytes;
}
struct Recorder {  // a pass, open: what its kernel reads, by name
  RecordContext& c;
  gpu::PassEncoder* e;
  explicit Recorder(RecordContext& of) : c(of), e(of.open()) {}
  ~Recorder() { if (e) e->end(); }
  const std::vector<U>* uses(const SlotRef& at) const {
    const auto it = std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot);
    return it == c.tmpl.uses.end() ? nullptr : &c.uses[std::size_t(it - c.tmpl.uses.begin())];
  }
  A address(const SlotRef& at) const {
    const auto* u = uses(at);
    return u && !u->empty() ? e->address(u->front()) : 0;
  }
  A handle(const SlotRef& at) const {
    const auto* u = uses(at);
    return u && !u->empty() ? e->handle(u->front()) : 0;
  }
};

/// The ports of a node that finds places: engine.copies, the rows of those that stand elsewhere, and the corners of what has other
/// shapes: the picture's own products (graph::formula_surfaces), and after them those of each key in which there are some.
struct Ports { U copies, rows, made; };
void use_places(std::vector<UseTemplate>& uses, const NodeShape& n, const Ports& ports) {
  if (!n.inputs[ports.copies].empty()) uses.push_back({SlotRef::input(ports.copies), Read, cs});
  for (const U port : {ports.rows, ports.made})
    for (U k = 0; k < n.inputs[port].size(); ++k)
      if (n.inputs[port][k].first_same == k) uses.push_back({SlotRef::input(port, std::int32_t(k)), Read, cs});
}
// What the node's table adds to a Tables, and after it the ReshapedThere and CopiedThere. False: what they name isn't there, and the recording is refused.
bool put_places(const Recorder& r, const Ports& ports, U step, const FrameData& from, Tables& t, std::byte* after) {
  const std::span<const Seen> keys = from.keys;
  const Node& n = *r.c.nodes[0];
  const auto& view = view_of(r.c.frame);
  if (!n.inputs[ports.copies].empty()) t.copies = r.address(SlotRef::input(ports.copies)), t.places = view3d::Copies::of_frame(r.c.frame, view).seen_at(step, {});
  const auto places = from.places(*view.source, step);
  const std::vector<Elsewhere>& there = places->elsewhere;
  if (there.empty()) return true;
  const auto product = [&](U port, std::size_t element) {  // one that stands twice in the list is used where it first does
    const auto& list = n.inputs[port];
    std::size_t same = 0;
    while (list[same].node != list.at(element).node) ++same;
    return r.address(SlotRef::input(port, std::int32_t(same)));
  };
  const auto works = works_there(there);
  std::array<std::size_t, kMostKeys> made{};  // where a key's products begin
  std::size_t next = view.view3d.list->surface_groups;
  for (const U k : reshaped_in(there)) made.at(k) = next, next += keys[k].view->view3d.list->surface_groups;
  for (const Elsewhere& of : there) {
    if (of.rows) {
      CopiedThere to = of.copied;
      const rows::Layout l = rows::layout_of(*of.rows);
      const A rows = product(ports.rows, std::size_t(std::ranges::find(works, of.rows->hash, [](const auto& w) { return w->hash; }) - works.begin()));
      to.which = rows + 4 * l.which, to.matrices = rows + 4 * l.matrices;
      std::memcpy(after, &to, sizeof to);
    } else {
      ReshapedThere to = of.reshaped;
      const auto *own = view.view3d.list->surface(of.draw), *theirs = keys[of.key].view->view3d.list->surface(of.other);
      if (own && theirs && own->indices() == theirs->indices()) {
        const U at = std::min(step, own->steps() - 1);
        const A streams = product(ports.made, own->group);
        to.now = streams + own->vertices(at), to.then = product(ports.made, made[of.key] + theirs->group) + theirs->vertices(0);
        to.corners = streams + own->triangles(at);
        if (own->is_mesh()) {
          const gpu::Pin faces = view.residents()->pin(r.c, view.residence->faces.at(own->faces));
          if (!faces.ok()) return false;
          to.corners = faces.address;
        }
        const auto& chunks = view.set->chunks;
        to.first = U(std::ranges::find(chunks, of.draw, &view3d::abi::Chunk::draw) - chunks.begin());
      }
      std::memcpy(after, &to, sizeof to);
    }
    after += sizeof(CopiedThere);
  }
  return true;
}
A tables_bytes(const view3d::FrameData& view, U step, const FrameData& keys) { return sizeof(Tables) + keys.places(*view.source, step)->elsewhere.size() * sizeof(CopiedThere); }

// ---- engine.light_key ----------------------------------------------------------------------------------------------------------------

namespace key {

enum Port : U { Surfaces, Shares, Round };
struct Pack {  // pack.slang's
  U width = 0, height = 0, nodes = 0, stride = 0, around = 0, pad[3]{};
  A shares[view3d::kMostNodes]{};
  A pixels = 0, knots = 0, part = 0, a = 0, b = 0;
};
struct Push {
  A f, lamps, round, k, s;
};
static_assert(sizeof(Push) == shaders::push::pack::g::size && sizeof(Pack) == 32 + 8 * view3d::kMostNodes + 40);

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  const auto& inputs = nodes[0].inputs;
  Fragment f;
  f.slots = {stream("table")};
  std::vector<UseTemplate> uses{own(0, Read), in(Surfaces, 0, view3d::SurfacesK), in(Surfaces, 0, view3d::SurfacesS), out(KeyLamps, Write), out(KeyRound, Write)};
  for (std::size_t k = 0; k < inputs[Shares].size(); ++k) uses.push_back(in(Shares, std::int32_t(k), view3d::LampSharesLight));
  if (!inputs[Round].empty()) {
    if (inputs[Round][0].form == sky::kKeyForm) uses.push_back(in(Round, 0, sky::KeyPixels));
    else
      for (const U part : {view3d::AroundLightPart, view3d::AroundA, view3d::AroundB}) uses.push_back(in(Round, 0, part));
    if (inputs[Round][0].form == view3d::kKnottedForm) uses.push_back(in(Round, 0, view3d::AroundKnots));
  }
  f.passes = {pass("light_key.pack", std::move(uses))};
  f.passes[0].table = 0;
  return f;
}
std::vector<std::vector<A>> outputs(const SizeContext& c) {
  const Node& n = *c.nodes[0];
  const A pixels = cells(c.width, c.height);
  return {{pixels * 16 * stride_of(U(n.inputs[Shares].size())), n.inputs[Round].empty() ? 0 : pixels * 16}};
}
void record(RecordContext& c) {
  Recorder r(c);
  if (!r.e) return;
  const Node& n = *c.nodes[0];
  Pack p;
  p.width = c.width, p.height = c.height, p.nodes = U(n.inputs[Shares].size()), p.stride = stride_of(p.nodes);
  for (U k = 0; k < p.nodes; ++k) p.shares[k] = r.handle(SlotRef::input(Shares, std::int32_t(k), view3d::LampSharesLight));
  if (!n.inputs[Round].empty()) {
    const auto has = [&](U component) { return r.uses(SlotRef::input(Round, 0, component)) != nullptr; };
    const bool images = has(view3d::AroundA);
    p.around = !images ? 1 : has(view3d::AroundKnots) ? 2 : 3;
    if (!images) p.pixels = r.address(SlotRef::input(Round, 0, sky::KeyPixels));
    else p.part = r.handle(SlotRef::input(Round, 0, view3d::AroundLightPart)), p.a = r.handle(SlotRef::input(Round, 0, view3d::AroundA)), p.b = r.handle(SlotRef::input(Round, 0, view3d::AroundB));
    if (p.around == 2) p.knots = r.address(SlotRef::input(Round, 0, view3d::AroundKnots));
  }
  const TableRow row = c.table(*r.e);
  if (row.bytes.empty()) return;
  std::memcpy(row.bytes.data(), &p, sizeof p);
  const Push push{row.address, r.address(SlotRef::output(graph::Port::Main, KeyLamps)), r.address(SlotRef::output(graph::Port::Main, KeyRound)),
                  r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesK)), r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesS))};
  r.e->dispatch(c.pipelines[0], &push, sizeof push, groups(c.width), groups(c.height));
}

}  // namespace key

// ---- engine.light_span ---------------------------------------------------------------------------------------------------------------

namespace span {

enum Port : U { Surfaces, Other, Own, Copied, Rows, Scenes, Made };
constexpr Ports kPlaces{Copied, Rows, Made};
enum Slot : U { Values, Table, Grown, Frames };
enum Param : U { Reach, Seeds, Differs, Places, Opaque, Glass, Between };
enum Pipe : U { Hold, Grow, Close, Ask, AskGlass };
struct Head {  // span.slang's Span, before its Finder
  U nodes = 0, round = 0, reach = 0, seeds = 0;
  float differs = 0;
  U places = 0, pad[2]{};
};
struct Push {
  A f, t, map, grown, k, s;
};
struct AskPush {  // between.slang's
  A f, t, frame, map, k, s, scene, glass;
  U key, node;
};
static_assert(sizeof(Push) == shaders::push::span::g::size && sizeof(Head) == 32 && sizeof(AskPush) == shaders::push::between::g::size);

/// Which instants and lamps are asked, a pass each: those with anything in their way.
struct Asks {
  U instant = 0, node = 0;
  std::int32_t opaque = -1, glass = -1;  // of the port of scenes
};
std::vector<Asks> asks_of(U opaque, U glass) {
  std::vector<Asks> out;
  std::int32_t at = 0;
  for (U k = 0; k < kMostBetween * view3d::kMostNodes; ++k) {
    const bool has = opaque >> k & 1, sheer = glass >> k & 1;
    if (!has && !sheer) continue;
    Asks a{k / view3d::kMostNodes, k % view3d::kMostNodes};
    if (has) a.opaque = at++;
    if (sheer) a.glass = at++;
    out.push_back(a);
  }
  return out;
}
std::vector<Asks> asks_of(const Node& n) { return asks_of(n.params[Opaque].u, n.params[Glass].u); }
shadows::placed::How how(const Asks& a) { return {0, false, a.glass >= 0, false}; }
const scene::FrameDescription& then_of(const FrameData& keys, const Asks& a) { return *keys.keys.at(2 + a.instant).seen; }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  const auto& inputs = nodes[0].inputs;
  Fragment f;
  f.cpu = true;
  f.slots = {stream("values"), stream("table"), {"grown"}, stream("frames")};
  std::vector<UseTemplate> uses{own(Values, Read), own(Table, Read), out(0, Write), in(Surfaces, 0, view3d::SurfacesK), in(Surfaces, 0, view3d::SurfacesS)};
  for (const U port : {Other, Own})
    for (const U component : {KeyLamps, KeyRound}) uses.push_back(in(port, 0, component));
  use_places(uses, nodes[0], kPlaces);
  f.passes = {pass("light_span.hold", uses)};
  uses[2] = out(0, ReadWrite), uses.push_back(own(Frames, Read));
  for (const Asks& a : asks_of(nodes[0].param("opaque")->u, nodes[0].param("glass")->u)) {
    std::vector<UseTemplate> more = uses;
    for (const std::int32_t scene : {a.opaque, a.glass})
      if (scene >= 0) more.push_back({SlotRef::input(Scenes, scene), Read, cs});
    f.passes.push_back(pass("light_span.between", std::move(more)));
  }
  for (PassTemplate& p : f.passes) p.table = Table;
  f.passes.push_back(pass("light_span.grow", {own(Values, Read), out(0, Read), own(Grown, Write)}));
  f.passes.push_back(pass("light_span.close", {own(Values, Read), out(0, ReadWrite), own(Grown, Read)}));
  return f;
}
A frame_room(const FrameData& keys, const Asks& a) { return (shadows::placed::frame_bytes(then_of(keys, a), how(a)) + 255) / 256 * 256; }
Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const auto& view = view_of(c.frame);
    const auto& keys = keys_of(c.frame);
    const auto asks = asks_of(*c.nodes[0]);
    A frames = 0;
    for (const Asks& a : asks) {
      if (2 + a.instant >= keys.keys.size() || a.instant >= keys.between.size()) throw std::invalid_argument("light from keys: a span's instants are not the node's");
      frames += frame_room(keys, a);
    }
    s.slots = {sizeof(Head) + finder_bytes(view, keys.keys.size()), tables_bytes(view, 0, keys), 4 * tiles_of(c.width, c.height), frames};
    if (asks.empty()) s.absent = {Frames};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}
void cpu(const CpuContext& c) {
  const Node& n = *c.nodes[0];
  const auto& view = view_of(c.frame);
  const auto& keys = keys_of(c.frame);
  const auto &mine = *keys.keys.at(1).seen, &other = *keys.keys.at(0).seen;
  Head h;
  h.nodes = U(nodes_of(*mine.scene3).size()), h.round = mine.around && other.around;
  h.reach = n.params[Reach].u, h.seeds = n.params[Seeds].u, h.differs = n.params[Differs].f[0], h.places = n.params[Places].u;
  std::byte* to = c.stream[Values].data();
  std::memcpy(to, &h, sizeof h);
  put_finder(view, 0, camera_of(view, 0, c.width), keys, to + sizeof h);
  A at = 0;
  for (const Asks& a : asks_of(n)) {
    shadows::placed::put(keys.between.at(a.instant)->context(), how(a), a.node, a.opaque >= 0, a.glass >= 0, c.stream[Frames].data() + at);
    at += frame_room(keys, a);
  }
}
void record(RecordContext& c) {
  Recorder r(c);
  if (!r.e) return;
  const Node& n = *c.nodes[0];
  const auto& keys = keys_of(c.frame);
  const std::string_view name = c.tmpl.name;
  const A values = r.address(SlotRef::own(Values)), map = r.address(SlotRef::output(graph::Port::Main, 0));
  if (name == "light_span.grow" || name == "light_span.close") {
    const Push p{values, 0, map, r.address(SlotRef::own(Grown)), 0, 0};
    return r.e->dispatch(c.pipelines[name == "light_span.grow" ? Grow : Close], &p, sizeof p, groups(groups(c.width)), groups(groups(c.height)));
  }
  const TableRow row = c.table(*r.e);
  if (row.bytes.empty()) return;
  Tables t{};
  for (const U port : {Other, Own}) t.key[port - Other] = {r.address(SlotRef::input(port, 0, KeyLamps)), r.address(SlotRef::input(port, 0, KeyRound))};
  if (!put_places(r, kPlaces, 0, keys, t, row.bytes.data() + sizeof t)) return;
  std::memcpy(row.bytes.data(), &t, sizeof t);
  const A k = r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesK)), s = r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesS));
  if (c.template_index == 0) {
    const Push p{values, row.address, map, 0, k, s};
    return r.e->dispatch(c.pipelines[Hold], &p, sizeof p, groups(c.width), groups(c.height));
  }
  const auto asks = asks_of(n);
  const Asks& a = asks.at(c.template_index - 1);
  AskPush p{values, row.address, r.address(SlotRef::own(Frames)), map, k, s, 0, 0, 2 + a.instant, a.node};
  for (std::size_t before = 0; before + 1 < c.template_index; ++before) p.frame += frame_room(keys, asks[before]);
  if (a.opaque >= 0) p.scene = r.handle(SlotRef::input(Scenes, a.opaque));
  if (a.glass >= 0) p.glass = r.handle(SlotRef::input(Scenes, a.glass));
  if (a.opaque < 0) p.scene = p.glass;
  if (a.glass < 0) p.glass = p.scene;
  r.e->dispatch(c.pipelines[a.glass >= 0 ? AskGlass : Ask], &p, sizeof p, groups(groups(c.width)), groups(groups(c.height)));
}

}  // namespace span

// ---- engine.light_kept ---------------------------------------------------------------------------------------------------------------

namespace read {

enum Port : U { Surfaces, Keys, Spans, Copied, Rows, Made };
constexpr Ports kPlaces{Copied, Rows, Made};
enum Slot : U { Values, Table, Work, Counts, Report };
enum Param : U { Step, Nodes, Round, Levels, Apart, Fine };
struct Level {
  U before = 0, after = 0, map = kNoMap;
  float weight = 0;
};
struct Head {  // read.slang's Read, before its Finder
  U nodes = 0, lamps = 0, levels = 0, round = 0;
  float apart = 0, fine = 0;
  U room = 0, round_room = 0;
  Level level[kMostLevels];
};
struct Push {
  A f, t, others, asked, shares, shares_rest, knots, round, round_rest, work, report, k, s, more;
};
static_assert(sizeof(Push) == shaders::push::read::g::size && sizeof(Push) <= gpu::kPushBytes && sizeof(Head) == 80);
constexpr A kReport = 16;

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  const auto& inputs = nodes[0].inputs;
  const bool round = nodes[0].param("round")->u != 0;
  Fragment f;
  f.cpu = true;
  f.slots = {stream("values"), stream("table"), {"work"}, {"counts"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  const auto uses = [&](std::vector<UseTemplate> more) {
    std::vector<UseTemplate> all{own(Values, Read), own(Table, Read)};
    for (const U component : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) all.push_back(in(Surfaces, 0, component));
    for (std::size_t k = 0; k < inputs[Keys].size(); ++k)
      for (const U component : {KeyLamps, KeyRound}) all.push_back(in(Keys, std::int32_t(k), component));
    for (std::size_t k = 0; k < inputs[Spans].size(); ++k)
      if (inputs[Spans][k].from != InputShape::From::Absent) all.push_back(in(Spans, std::int32_t(k), 0));
    use_places(all, nodes[0], kPlaces);
    all.insert(all.end(), more.begin(), more.end());
    return all;
  };
  f.passes.push_back(pass("light_kept.clear", {{SlotRef::output(graph::Port::Main, KeptAsked), Write, cp}}, gpu::PassKind::Fill));
  f.passes.push_back(pass("light_kept.clear", {own(Counts, Write, cp)}, gpu::PassKind::Fill));
  if (round) f.passes.push_back(pass("light_kept.knots", uses({out(KeptKnots, Write), own(Work, Write)})));
  std::vector<UseTemplate> all = uses({out(KeptAsked, ReadWrite), out(KeptShares, Write), out(KeptSharesRest, Write), out(KeptRound, Write), out(KeptRoundRest, Write), own(Counts, ReadWrite)});
  all.push_back(out(KeptKnots, round ? ReadWrite : Write));
  if (round) all.push_back(own(Work, Read));
  f.passes.push_back(pass("light_kept.read", std::move(all)));
  f.passes.push_back(pass("light_kept.report", {own(Counts, Read, cp), own(Report, Write, cp)}, gpu::PassKind::Copy));
  for (PassTemplate& p : f.passes)
    if (p.kind == gpu::PassKind::Compute) p.table = Table;
  f.judged = {{"light kept", {Report}}};
  f.capacities = {"rest"};
  return f;
}
A room_of(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return (std::min(3 * pixels, c.learned[0] ? *c.learned[0] + *c.learned[0] / 4 : view3d::first_rest(pixels)) + 3) / 4 * 4;
}
std::vector<std::vector<A>> outputs(const SizeContext& c) {
  const Node& n = *c.nodes[0];
  const A nodes = n.params[Nodes].u, pixels = A(c.width) * c.height, room = room_of(c);
  const bool round = n.params[Round].u != 0;
  return {{asked_of_round(c.width, c.height, U(nodes)) + (round ? asked_bytes(c.width, c.height, kBitsOfRound) : 0), 4 * nodes * pixels, 4 * nodes * room,
           round ? view3d::knots_bytes(c.width, c.height) : 0, round ? 16 * pixels : 0, round ? 16 * room : 0}};
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const Node& n = *c.nodes[0];
    const auto& view = view_of(c.frame);
    const auto& keys = keys_of(c.frame);
    if (keys.keys.size() != n.inputs[Keys].size() || keys.levels.size() != n.inputs[Spans].size()) throw std::invalid_argument("light from keys: the frame's keys are not the node's");
    if (c.width < view.width || c.height < view.height || (c.width - view.width) % 2 || c.width - view.width != c.height - view.height) throw std::invalid_argument("light from keys: a view that is not the frame's with a margin");
    s.slots = {sizeof(Head) + finder_bytes(view, keys.keys.size()), tables_bytes(view, step_of(n, Step), keys),
               8 * A((c.width - 1) / view3d::kKnotsApart + 1) * ((c.height - 1) / view3d::kKnotsApart + 1), kReport, kReport};
    if (!n.params[Round].u) s.absent = {Work};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}
void cpu(const CpuContext& c) {
  const Node& n = *c.nodes[0];
  const auto& view = view_of(c.frame);
  const auto& keys = keys_of(c.frame);
  Head h;
  h.nodes = n.params[Nodes].u, h.round = n.params[Round].u, h.levels = U(keys.levels.size());
  h.apart = n.params[Apart].f[0], h.fine = n.params[Fine].f[0];
  if (h.nodes) {
    const auto nodes = nodes_of(*view.source->scene3);
    for (std::size_t k = 0; k < nodes.size(); ++k)
      for (std::size_t j = 0; j < nodes[k].size(); ++j) h.lamps |= 1u << (k * view3d::kNodeLamps + j);
  }
  h.room = U(shares_room(c.sizes.output_bytes[0][KeptSharesRest], h.nodes)), h.round_room = U(round_room(c.sizes.output_bytes[0][KeptRoundRest]));
  for (std::size_t l = 0; l < keys.levels.size(); ++l) h.level[l] = {keys.levels[l].before, keys.levels[l].after, keys.levels[l].map, keys.levels[l].weight};
  std::byte* to = c.stream[Values].data();
  std::memcpy(to, &h, sizeof h);
  const U step = step_of(n, Step);
  put_finder(view, step, camera_of(view, step, c.width), keys, to + sizeof h);
}
void record(RecordContext& c) {
  const Node& n = *c.nodes[0];
  const std::string_view name = c.tmpl.name;
  if (c.tmpl.kind == gpu::PassKind::Fill) return void(c.list.fill(c.pass, 0, bytes_of(c, c.tmpl.uses[0].slot), 0));
  if (c.tmpl.kind == gpu::PassKind::Copy) return void(c.list.copy(c.pass, 0, 0, kReport));
  Recorder r(c);
  if (!r.e) return;
  const TableRow row = c.table(*r.e);
  if (row.bytes.empty()) return;
  const auto& keys = keys_of(c.frame);
  Tables t{};
  for (std::size_t k = 0; k < keys.keys.size(); ++k) t.key[k] = {r.address(SlotRef::input(Keys, std::int32_t(k), KeyLamps)), r.address(SlotRef::input(Keys, std::int32_t(k), KeyRound))};
  for (std::size_t l = 0; l < keys.levels.size(); ++l) t.span[l] = r.address(SlotRef::input(Spans, std::int32_t(l), 0));
  if (!put_places(r, kPlaces, step_of(n, Step), keys, t, row.bytes.data() + sizeof t)) return;
  std::memcpy(row.bytes.data(), &t, sizeof t);
  const auto kept = [&](U component) { return r.address(SlotRef::output(graph::Port::Main, component)); };
  const Push p{r.address(SlotRef::own(Values)), row.address, r.address(SlotRef::input(Surfaces, 0, view3d::SurfacesRest)), kept(KeptAsked), kept(KeptShares), kept(KeptSharesRest), kept(KeptKnots),
               kept(KeptRound), kept(KeptRoundRest), r.address(SlotRef::own(Work)), r.address(SlotRef::own(Counts)), r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesK)),
               r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesS)), r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesMore))};
  if (name == "light_kept.knots") r.e->dispatch(c.pipelines[0], &p, sizeof p, groups((c.width - 1) / view3d::kKnotsApart + 1), groups((c.height - 1) / view3d::kKnotsApart + 1));
  else r.e->dispatch(c.pipelines[1], &p, sizeof p, groups(c.width), groups(c.height));
}
// Records of the pixels' other surfaces: what a pixel names. The product's room is what its size was made from.
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  std::array<U, kReport / 4> w{};
  std::memcpy(w.data(), words[0].data(), kReport);
  Judgement j;
  if (w[0] > w[1]) j.overflowed(0, w[0]);
  else j.needed(0, w[0]);
  return j;
}

}  // namespace read

}  // namespace

NodeRef add_key(GraphBuilder& b, NodeRef surfaces, std::span<const NodeRef> shares, std::optional<NodeRef> round) {
  std::vector<Input> of, around;
  for (const NodeRef n : shares) of.push_back(Input::of(n));
  if (round) around.push_back(Input::of(*round));
  return b.add(kLightKey, {}, {{Input::of(surfaces)}, std::move(of), std::move(around)});
}

namespace {
struct Reads { std::vector<Input> rows, made; };
Reads reads_of(GraphBuilder& b, const scene::FrameDescription& d, U step, const FrameData& from) {
  Reads out;
  const auto places = from.places(d, step);
  const std::vector<Elsewhere>& there = places->elsewhere;
  const graph::Sized of_no_picture(b);  // as every reader of a table or of corners has it: those of the instant that they are of
  for (const auto& w : works_there(there)) out.rows.push_back(Input::of(b.add(rows::kKind, {Value::of(w->hash)})));
  if (const auto reshaped = reshaped_in(there); !reshaped.empty()) {
    out.made = graph::formula_surfaces(b, *d.scene3);
    for (const U k : reshaped) std::ranges::copy(graph::formula_surfaces(b, *from.keys[k].seen->scene3), std::back_inserter(out.made));
  }
  return out;
}
std::vector<Input> list(const std::optional<NodeRef>& n) { return n ? std::vector{Input::of(*n)} : std::vector<Input>{}; }
}  // namespace

NodeRef add_span(GraphBuilder& b, const scene::FrameDescription& mine, NodeRef surfaces, const FrameData& keys, NodeRef others_light, NodeRef light, std::optional<NodeRef> copies,
                 std::span<const std::vector<shadows::CastScenes>> scenes, const SpanRules& rules) {
  if (keys.keys.size() != 2 + scenes.size() || scenes.size() > kMostBetween) throw std::invalid_argument("light from keys: a span with other instants than those it has scenes of");
  U opaque = 0, glass = 0;
  std::vector<Input> way;
  std::vector<ir::Hash> then;  // where the lamps are, which no scene says
  for (std::size_t k = 0; k < scenes.size(); ++k) {
    if (nodes_of(*keys.keys[2 + k].seen->scene3).empty()) continue;  // very many lamps
    for (std::size_t node = 0; node < scenes[k].size() && node < view3d::kMostNodes; ++node) {
      const U bit = 1u << (k * view3d::kMostNodes + node);
      if (const auto& s = scenes[k][node].opaque) opaque |= bit, way.push_back(Input::of(*s));
      if (const auto& s = scenes[k][node].translucent) glass |= bit, way.push_back(Input::of(*s));
    }
    then.push_back(keys.keys[2 + k].seen->digest);
  }
  Reads reads = reads_of(b, mine, 0, keys);
  const ir::Hash between = then.empty() ? ir::Hash{} : ir::blake3({reinterpret_cast<const std::uint8_t*>(then.data()), then.size() * sizeof(ir::Hash)});
  return b.add(kLightSpan, {Value::u32(rules.reach), Value::u32(rules.seeds), Value::f32(rules.differs), Value::u32(rules.places), Value::u32(opaque), Value::u32(glass), Value::of(between)},
               {{Input::of(surfaces)}, {Input::of(others_light)}, {Input::of(light)}, list(copies), std::move(reads.rows), std::move(way), std::move(reads.made)});
}

NodeRef add_kept(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, U step, const FrameData& keys, std::span<const NodeRef> lights, std::span<const std::optional<NodeRef>> spans,
                 std::optional<NodeRef> copies, const ReadRules& rules) {
  std::vector<Input> of, told;
  for (const NodeRef n : lights) of.push_back(Input::of(n));
  for (const auto& s : spans) told.push_back(s ? Input::of(*s) : Input::absent());
  std::array<float, 16> levels{};
  for (std::size_t l = 0; l < keys.levels.size(); ++l) {
    const auto& v = keys.levels[l];
    levels[4 * l] = float(v.before), levels[4 * l + 1] = float(v.after), levels[4 * l + 2] = float(v.map == kNoMap ? 2 : v.map), levels[4 * l + 3] = v.weight;
  }
  Reads reads = reads_of(b, d, step, keys);
  return b.add(kLightKept, {Value::u32(step), Value::u32(rules.lamps ? U(nodes_of(*d.scene3).size()) : 0), Value::u32(rules.round), Value::f32s(levels), Value::f32(rules.apart), Value::f32(rules.fine)},
               {{Input::of(surfaces)}, std::move(of), std::move(told), list(copies), std::move(reads.rows), std::move(reads.made)});
}

void register_kept(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_kept: " + error); };
  const auto form = [&](const char* id, std::initializer_list<const char*> names) {
    Form f;
    f.id = id, f.lies_as_inputs = false;
    for (const char* name : names) {
      Component c;
      c.name = name, c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4;
      f.components.push_back(c);
    }
    require(r.add_form(std::move(f), &error));
  };
  form(kLightKeyForm, {"lamps", "round"});
  form(kLightSpanForm, {"map"});  // kLightKeptForm is register_sky's: its reader comes first

  const auto port = [](const char* name, bool records = false, bool is_list = false) {
    PortDecl p;
    p.name = name, p.list = is_list, p.optional = is_list;
    if (records) p.structure = Structure::Records;
    return p;
  };
  const auto param = [](const char* name, ParamType type, bool shape = false, std::uint8_t count = 1) {
    ParamDecl p;
    p.name = name, p.type = type, p.shape = shape, p.count = count;
    return p;
  };
  const std::vector<std::string> surfaces{view3d::kSurfacesForm, view3d::kDrawnForm};
  const auto add = [&](NodeKind k, Implementation i) {
    k.stage = Stage::Data, k.output = as_port(0);  // as large as the surfaces
    i.kind = k.id, i.id = "keys", i.classes = {gpu::DeviceClass::VulkanCore};
    const std::string id = k.id;
    require(r.add_kind(std::move(k), &error));
    require(r.add_implementation(std::move(i), &error));
    require(r.prefer(id, gpu::DeviceClass::VulkanCore, {"keys"}, &error));
  };
  {
    NodeKind k;
    k.id = kLightKey, k.reuse = Reuse::Shared;
    k.inputs = {port("surfaces"), port("shares", false, true), port("round", false, true)};
    Implementation i;
    i.forms = {kLightKeyForm, "", {surfaces, {view3d::kLampSharesForm}, {sky::kKeyForm, view3d::kKnottedForm, view3d::kAroundForm}}};
    i.exec.modules = {shaders::pack()};
    i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "csPack", "light_key.pack"}};
    i.exec.plan = key::plan, i.exec.outputs = key::outputs, i.exec.record = key::record;
    i.exec.sizes = [](const SizeContext&) { Sizes s; s.slots = {sizeof(key::Pack)}; return s; };
    add(std::move(k), std::move(i));
  }
  {
    NodeKind k;
    k.id = kLightSpan, k.reuse = Reuse::Shared;
    k.inputs = {port("surfaces"), port("other"), port("light"), port("copies", true, true), port("rows", true, true), port("scenes", true, true), port("made", true, true)};
    k.params = {param("reach", ParamType::U32), param("seeds", ParamType::U32), param("differs", ParamType::F32), param("places", ParamType::U32), param("opaque", ParamType::U32, true), param("glass", ParamType::U32, true), param("between", ParamType::Hash)};
    Implementation i;
    i.forms = {kLightSpanForm, "", {surfaces, {kLightKeyForm}, {kLightKeyForm}, {view3d::kCopiesForm}, {rows::kForm}, {rays::kSceneForm}, view3d::surface_forms()}};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.exec.modules = {shaders::span(), shaders::between(), shaders::between_glass()};
    for (const char* entry : {"csHold", "csGrow", "csClose"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{i.exec.modules[0], entry, std::string("light_span.") + entry});
    for (std::size_t m = 1; m < 3; ++m) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{i.exec.modules[m], "csBetween", "light_span.csBetween"});
    i.exec.plan = span::plan, i.exec.sizes = span::sizes, i.exec.cpu = span::cpu, i.exec.record = span::record;
    i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{4 * tiles_of(c.width, c.height)}}; };
    add(std::move(k), std::move(i));
  }
  {
    NodeKind k;
    k.id = kLightKept, k.reuse = Reuse::Frame;
    k.inputs = {port("surfaces"), port("keys", false, true), port("spans", false, true), port("copies", true, true), port("rows", true, true), port("made", true, true)};
    k.params = {param("step", ParamType::U32), param("nodes", ParamType::U32), param("round", ParamType::U32, true), param("levels", ParamType::F32, false, 16), param("apart", ParamType::F32), param("fine", ParamType::F32)};
    Implementation i;
    i.forms = {kLightKeptForm, "", {surfaces, {kLightKeyForm}, {kLightSpanForm}, {view3d::kCopiesForm}, {rows::kForm}, view3d::surface_forms()}};
    i.exec.modules = {shaders::read()};
    for (const char* entry : {"csKnots", "csRead"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{i.exec.modules[0], entry, std::string("light_kept.") + entry});
    i.exec.plan = read::plan, i.exec.outputs = read::outputs, i.exec.sizes = read::sizes, i.exec.cpu = read::cpu, i.exec.record = read::record, i.exec.judge = read::judge;
    add(std::move(k), std::move(i));
  }
}

}  // namespace palladion::render::kept
