#include "palladion/render/sky/mirror.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>
#include <tuple>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/images_step.h"
#include "../../view3d/src/lit_step.h"
#include "frame.h"
#include "palladion/graph/neighbours.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/rays/parts.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/form.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/sent_grid.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_mirror_shaders.h"

namespace palladion::render::sky {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
namespace id_step = view3d::id_step;

enum Param : U { kView, kScene, kStep, kLight, kWhole, kThrough, kReach, kOpaque, kSheer, kSet };  // the first three are engine.view3d's, which id_step reads
enum Port : U { Formulas, Seen, Shares, Round, Scene, Casters, Veils, Materials, Rows, Hidden, Told, Others };  // the last two are the view's alone
enum Slot : U { StepRecord, Records, Addresses, Values, Own, Rays, More, Report, Table, Means, Sides, Meshes, Tiles };
enum Pass : U { WriteAddresses, Clear, ClearTiles, First, Share, List, OwnRays, Join, Tell, Find, Over, Spread = Over + 5, Copy };
constexpr char kRecordForm[] = "mirror_record.v1";
constexpr U kMostRecords = 6;

// mirror.slang's.
struct MirrorFrame {
  U first, own, steps;
  float least;
  U mask, room, list;
  float reach;
  U lit, lamps, glints, lights;
  U casts[2];
  U stands, takes, things;
  float seen;
  U times, set, overs, turn, records;
  float turns, found, bent, dulls, chance, far, slack;
  U patches;
  float alike;
  U alone, moves, sets, throws;
  U grid, begins, none[2];
};
static_assert(sizeof(MirrorFrame) == 160);
struct MirrorTable {
  A others, rest, round_rest, k, s, more, part, a, b, light, scene;
  std::array<A, view3d::kMostNodes> casters, veils;
  U round_room, has;
  view3d::LampShares shares;
  view3d::ManyShares many;
  A record, near;
  std::array<A, kMostRecords> of;
  A material_rest, material_first;
  U material_room, round_size;  // the last: of the picture, for the knots, width | height << 16
  A knots;                      // the round's, or 0
  A sent, linear;  // handles
  A moved;
  A rows, hidden;
};
static_assert(sizeof(MirrorTable) == 88 + 128 + 8 + sizeof(view3d::LampShares) + sizeof(view3d::ManyShares) + 136);
constexpr A kRay = 16, kKept = 20, kSide = 20, kTold = 32;  // bytes of Ray, Kept, Side, Told there
struct Push {
  A frame, shaded, own, rays, more, table, kept, sides, tiles;
  U pass, part;
};
static_assert(sizeof(Push) == shaders::push::mirror::g::size && sizeof(Push) <= gpu::kPushBytes);
constexpr A kOwnHead = 64;                                   // bytes
constexpr U kCount = 4, kRest = 5, kGiven = 6;               // words of it

// From these widths of a lobe on a metal and what is none ask nothing (mirror.slang's).
constexpr float kWide = .3f, kWidePlain = .25f;

bool makes_record(const Node& n) { return n.kind->id != kSkyMirror; }
// One place in so many pixels along and down has rays (mirror.slang's places): of a picture up to 810 high each pixel, else about as many as
// one of 540 has.
U grid_of(U width, U height) { return std::clamp((std::min(width, height) + 270) / 540, 1u, 4u); }
struct Grid {
  U width, height;
  A count() const { return A(width) * height; }
};
Grid places_of(U width, U height) {
  const U g = grid_of(width, height);
  return {(width + g - 1) / g, (height + g - 1) / g};
}
// A view's list holds a ray for each time that a surface stands in it, a record's all that a surface sends further.
U rays_of(const MirrorQuality& q, bool tells) { return tells ? q.own : std::min(q.own, 1u); }
// The passes of a node, in order; `own`: with further rays.
std::vector<U> passes_of(bool tells, bool own) {
  std::vector<U> out{WriteAddresses, Clear, ClearTiles};
  if (tells) out.insert(out.end(), {First, Share});
  else
    for (const U pass : {U(Find), U(Over), Over + 1, Over + 2, Over + 3, Over + 4, U(Spread)}) out.push_back(pass);
  if (tells && own) out.push_back(List);
  if (own) out.insert(out.end(), {OwnRays, Join});
  if (tells) out.push_back(Tell);
  out.push_back(Copy);
  return out;
}
U pass_of(U at, bool tells, bool own) { return passes_of(tells, own).at(at); }
constexpr U kEntries = Over - First + 2;  // of mirror.slang, csSpread the last

using By = rays::parts::Over;
constexpr U kHeld = 1u << 31;  // mirror.slang's
constexpr const char* kNames[] = {"mirror.first", "mirror.share", "mirror.list", "mirror.own", "mirror.join", "mirror.tell", "mirror.find", "mirror.over", "mirror.over2", "mirror.over4", "mirror.over8", "mirror.over16", "mirror.spread"};
// These go over the picture or its places, the others over a list.
By over_of(U pass) { return pass == First || pass == Find || pass == Spread ? By::Rows : By::List; }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc, bool own) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const U indirect = rays::parts::held(pc.device_class) ? cs : cs | gpu::kStageIndirect;
  const NodeShape& n = nodes.front();
  const bool tells = n.kind != kSkyMirror;
  Fragment f;
  f.cpu = true;
  const auto view = id_step::slots();
  f.slots = {view[0], view[1], view[id_step::kAddresses], {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"own"}, {"rays"}, {"more"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}, {"table", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"means"}, {"sides"}, {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles"}};
  // A film's first frame makes five records: one after another in one room (Form::together).
  for (const U s : {U(Rays), U(More), U(Means), U(Sides)}) f.slots[s].lifetime_local = true;
  const auto shades = [&](const char* name) {
    PassTemplate p{name, gpu::PassKind::Compute};
    auto uses = id_step::uses(n);
    uses.front().slot = SlotRef::own(Addresses);
    p.uses = std::move(uses);
    p.uses.push_back({SlotRef::own(Values), Read, cs});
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
    if (!n.inputs[Hidden].empty()) p.uses.push_back({SlotRef::input(Hidden, 0), Read, cs});
    p.uses.push_back({SlotRef::own(Table), Read, cs}), p.table = U(Table);
    return p;
  };
  for (const U pass : passes_of(tells, own)) {
    if (pass == WriteAddresses) f.passes.push_back(id_step::addresses_pass(n, {StepRecord, Records, Addresses, Meshes}));
    else if (pass == Clear) f.passes.push_back({"mirror.clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Own), Write, copy}}, {}, {}});
    else if (pass == ClearTiles) f.passes.push_back({"mirror.clear_tiles", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Tiles), Write, copy}}, {}, {}});
    else if (pass == Copy) f.passes.push_back({"mirror.report", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Own), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}});
    if (pass < First || pass == Copy) continue;
    PassTemplate p = shades(kNames[pass - First]);
    const auto of = [&](U slot, gpu::Access how, U stage = cs) { p.uses.push_back({SlotRef::own(slot), how, stage}); };
    const auto gives = [&](gpu::Access how) {
      if (tells) p.uses.push_back({SlotRef::output(), how, cs});
      else
        for (const U part : {view3d::MirrorLight, view3d::MirrorRest, view3d::MirrorNear}) p.uses.push_back({SlotRef::output(graph::Port::Main, part), how, cs});
    };
    switch (pass) {
      case First: of(Own, ReadWrite), of(Rays, Write), of(Sides, Write), of(Tiles, ReadWrite), gives(Write); break;
      case Share: of(Tiles, Read, indirect), of(Rays, Read), of(Means, Write); break;
      case List: of(Tiles, Read, indirect), of(Own, ReadWrite), of(Means, Read), of(Sides, Read); break;
      case OwnRays: of(Own, Read, indirect), of(More, Write); break;
      case Join:
        of(Own, Read, indirect), of(More, Read), of(Means, tells ? ReadWrite : Read);
        if (!tells) of(Sides, Read), gives(ReadWrite);
        break;
      case Tell: of(Tiles, Read, indirect), of(Means, Read), of(Sides, Read), gives(ReadWrite); break;
      case Find:
        of(Own, ReadWrite), of(Sides, Write), of(Tiles, ReadWrite), of(Means, Write);
        for (const U port : {U(Told), U(Others)})
          for (U e = 0; e < n.inputs[port].size(); ++e) p.uses.push_back({SlotRef::input(port, std::int32_t(e)), Read, cs});
        break;
      case Spread: of(Own, ReadWrite), of(Means, Read), of(Sides, ReadWrite), gives(Write); break;
      default: of(Tiles, Read, indirect), of(Means, ReadWrite), of(Sides, Read); break;
    }
    rays::parts::tell(p, pc.device_class, over_of(pass));
    f.passes.push_back(std::move(p));
  }
  f.judged = {{"sky mirror", {Report}}};
  f.capacities = {"own", "rest"};
  return f;
}

A roomier(A learned) { return learned + learned / 4; }
// The list's: a record has a place in it four times at most, by how uncertain it is; a view each surface of a pixel, of which there are up to
// one a sample, for each of four rays. What is seldom needed is what a frame then demands.
A own_room(const SizeContext& c) {
  const bool tells = makes_record(*c.nodes[0]);
  const A pixels = tells ? places_of(c.width, c.height).count() : A(c.width) * c.height, most = (tells ? 1 : 4) * 4 * pixels;
  return (std::min(most, c.learned[0] ? roomier(*c.learned[0]) : view3d::first_room(pixels, 4, 360)) + 63) / 64 * 64;
}
A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(3 * pixels, c.learned[1] ? roomier(*c.learned[1]) : view3d::first_rest(pixels));
}
const view3d::FrameData& view_of(const void* frame) {
  const auto& view = regions::FrameContext::from(frame).producers.view;
  if (!view) throw std::invalid_argument("sky mirror: the frame context holds no view");
  return *view;
}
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
// Where what follows a MirrorFrame begins, in bytes.
struct Places {
  std::size_t takes = 0, stands = 0, sets = 0, moves = 0, throws = 0, begins = 0, things = 0, bytes = 0;  // the first five: 0 for none
};
// Whether a draw is elsewhere, or of another shape, from one step of the shutter to another.
bool moves(const scene::Draw3& d) {
  return d.model.size() > 1 || (d.kind == scene::Draw3::Kind::Kernel && exprnodes::leaf_steps(d.kernel) > 1) || (d.kind == scene::Draw3::Kind::Shape && shapes::steps_of(*d.shape) > 1) ||
         (d.copied && (d.copied->below.size() > 1 || rows::layout_of(*d.copied->places).steps > 1));
}
constexpr std::size_t kManySetBytes = 64;  // a byte a lamp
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

Sizes sizes(const SizeContext& c, const MirrorQuality& q) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (!s.error.empty()) return s;
  const auto& f = view_of(c.frame);
  const bool tells = makes_record(*c.nodes[0]);
  const Grid grid = places_of(c.width, c.height);
  const A places_all = grid.count(), pixels = A(c.width) * c.height, own = own_room(c), rest = tells ? 0 : rest_room(c);
  if (view3d::sends(*f.source->scene3) > c.nodes[0]->inputs[Round].size()) s.error = "sky mirror: no grid of what the frame's surfaces send on (engine.sent_grid)";
  if (f.view3d.around.size() <= c.nodes[0]->params[kLight].u) s.error = "sky mirror: the frame has no light from all round";
  s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses], places(*c.nodes[0], f).bytes, kOwnHead + 8 * own, tells ? kRay * q.first * places_all : 16, std::max<A>(kRay * rays_of(q, tells) * own, 16), kOwnHead, sizeof(MirrorTable) + sizeof(A) * c.nodes[0]->inputs[Rows].size(), (tells ? 1 : 2) * kKept * places_all, kSide * places_all + (tells ? 0 : 4 * pixels), view.slots[view3d::raster_step::kMeshes], 16 + 4 * ((A(grid.width) + 7) / 8) * ((A(grid.height) + 7) / 8)};
  s.counts = view.counts;
  // On a Mac, about: a ray that a surface sends, with those that follow it from what it meets.
  const A tiles = ((A(grid.width) + 7) / 8) * ((A(grid.height) + 7) / 8), groups = own / 64;  // of places
  const A sent = rays::parts::kRay * (c.nodes[0]->params[kThrough].hash != ir::Hash{} ? 2 : 1) * (2 + 2 * std::min(q.steps, 3u));
  using rays::parts::kPixel, rays::parts::kFiltered;
  const auto say = [&](U pass, A many, A pixel) { rays::parts::count(s, kNames[pass - First], many, 64 * pixel); };
  const A down = (A(grid.height) + 7) / 8, across = (A(grid.width) + 7) / 8;
  if (tells) {
    say(First, down, across * (kPixel + q.first * sent)), say(Share, tiles, kPixel + (1 + q.first) * kFiltered);
    if (q.own) say(List, tiles, kFiltered);
    say(Tell, tiles, kPixel);
  } else {
    say(Find, down, across * (kPixel + (c.nodes[0]->inputs[Told].size() + c.nodes[0]->inputs[Others].size()) * kFiltered));
    for (U k = 0; k < 5; ++k) say(Over + k, tiles, kFiltered);
    say(Spread, (A(c.height) + 7) / 8, (A(c.width) + 7) / 8 * (kPixel + 2 * kFiltered));
  }
  if (q.own) say(OwnRays, groups, kPixel + rays_of(q, tells) * sent), say(Join, groups, kPixel + rays_of(q, tells) * q.times * kPixel);
  if (c.dispatch_limit && (c.width + 7) / 8 > c.dispatch_limit) s.error = "sky mirror: more tiles in a row than one dispatch covers";
  else if (std::max(q.first * places_all, pixels + rest) > UINT32_MAX) s.error = "sky mirror: more surfaces than 32 bits count";
  else if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "sky mirror: a slot exceeds the contiguous byte limit";
  return s;
}

void put(const CpuContext& c, const MirrorQuality& q) {
  id_step::upload(c);
  const Node& n = *c.nodes[0];
  const auto& view = view_of(c.frame);
  const auto& d = *view.source;
  const auto& s = *d.scene3;
  const U step = n.params[kStep].u, light = n.params[kLight].u;
  const Places at = places(n, view);
  std::byte* to = c.stream[Values].data();
  MirrorFrame f{};
  f.first = q.first, f.own = rays_of(q, makes_record(n)), f.grid = grid_of(c.width, c.height), f.steps = q.steps, f.least = std::max(q.least, 1u) / 1000.f, f.seen = q.seen / 10.f, f.times = q.times;
  f.overs = f.grid > 1 ? 4 : 5, f.turns = .5f, f.found = .5f, f.bent = .5f, f.dulls = .5f, f.chance = 2, f.far = .02f, f.slack = .5f, f.patches = 3, f.alike = 3;
  f.turn = makes_record(n) ? n.params[kSet].u : 0, f.records = makes_record(n) ? 0 : U(n.inputs[Told].size() + n.inputs[Others].size());
  f.set = set_of(d.view->steps[std::min<std::size_t>(step, d.view->steps.size() - 1)]);
  f.mask = moments_of(step, U(scene::scene3_steps(d)), makes_record(n) || n.params[kWhole].u != 0);
  const U steps = U(scene::scene3_steps(d));
  f.alone = 1u << std::min((2 * step + 1) * rays::kMoments / (2 * steps), rays::kMoments - 1);
  f.reach = n.params[kReach].f[0];
  f.room = makes_record(n) ? 0 : U(c.sizes.output_bytes[0][view3d::MirrorRest] / view3d::kMirrorBytes), f.list = U((c.sizes.slots[Own] - kOwnHead) / 8);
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

void record(RecordContext& c, bool own) {
  const Node& n = *c.nodes[0];
  const U pass = pass_of(U(c.template_index), makes_record(n), own);
  const bool glass = n.params[kThrough].hash != ir::Hash{};
  const auto pipelines = view3d::images_step::of_frame(c, !view_of(c.frame).view3d.images.empty());
  switch (pass) {
    case WriteAddresses: return id_step::record_addresses(c, pipelines[0]);
    case Clear: c.list.fill(c.pass, 0, kOwnHead, 0); return;
    case ClearTiles: c.list.fill(c.pass, 0, 16, 0); return;
    case Copy: c.list.copy(c.pass, 0, 0, kOwnHead); return;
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
  const auto seen = [](U part) { return SlotRef::input(Seen, 0, part); };
  // The last of that port is the grid of what surfaces send on, where the scene has it; before it, or not, how much of the light arrives.
  const auto& view = view_of(c.frame);
  const bool sends = view3d::sends(*view.source->scene3), lit = n.inputs[Round].size() > sends;
  const auto round = [&](U part) { return SlotRef::input(Round, lit ? 0 : -1, part); };
  const auto out = [](U part) { return SlotRef::output(graph::Port::Main, part); };
  const auto scene = [&](U port) { return n.inputs[port].empty() ? A(0) : handle(SlotRef::input(port, 0)); };
  MirrorTable to{address(seen(view3d::SurfacesRest)), address(out(view3d::MirrorRest)), address(round(view3d::AroundRest)),
                 handle(seen(view3d::SurfacesK)), handle(seen(view3d::SurfacesS)), handle(seen(view3d::SurfacesMore)), handle(round(view3d::AroundLightPart)), handle(round(view3d::AroundA)), handle(round(view3d::AroundB)),
                 handle(out(view3d::MirrorLight)), scene(Scene), {}, {}, 0, 0, {}, {}, 0, 0, {}, 0, 0, 0, 0, address(round(view3d::AroundKnots)), 0, 0, 0};
  if (!n.inputs[Hidden].empty()) to.hidden = address(SlotRef::input(Hidden, 0));
  if (makes_record(n)) {
    to.rest = to.light = 0, to.record = address(SlotRef::output());
  } else {
    U k = 0;
    to.near = handle(out(view3d::MirrorNear));
    for (const U port : {U(Told), U(Others)})
      for (U e = 0; e < n.inputs[port].size(); ++e) to.of.at(k++) = address(SlotRef::input(port, std::int32_t(e)));
  }
  const auto bytes_of = [&](U use) { return c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes; };
  if (sends) to.sent = handle(SlotRef::input(Round, std::int32_t(n.inputs[Round].size()) - 1, 0)), to.linear = view.smooth();
  if (!n.inputs[Materials].empty()) {
    const auto made = [](U part) { return SlotRef::input(Materials, 0, part); };
    to.material_rest = address(made(view3d::MaterialsRest)), to.material_first = handle(made(view3d::MaterialsFirst)), to.material_room = U(bytes_of(find(made(view3d::MaterialsRest))) / 16);
  }
  if (const U moved = find(seen(view3d::SurfacesMoved)); moved < c.tmpl.uses.size() && bytes_of(moved) > sizeof(U)) to.moved = address(seen(view3d::SurfacesMoved));  // else a word that says nothing
  if (lit) {
    to.round_room = U(bytes_of(find(round(view3d::AroundRest))) / view3d::kAroundBytes);
    const auto& of = c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + find(round(view3d::AroundLightPart))].slot].texture;
    to.round_size = of.width | of.height << 16;
  }
  if (const SlotRef tables = SlotRef::input(Shares, 0, view3d::ManyTables); find(tables) < c.tmpl.uses.size()) {
    const auto of = [](U part) { return SlotRef::input(Shares, 0, part); };
    const view3d::ManyPlaces t = view3d::ManyPlaces::of(c.width, c.height);
    to.many = {address(of(view3d::ManyTables)), address(of(view3d::ManyRest)), handle(of(view3d::ManyLight)), U(bytes_of(find(of(view3d::ManyRest))) / 8), U(t.blocks), U(t.alone),
               U((bytes_of(find(of(view3d::ManyTables))) - t.alone) / view3d::kManyAloneBytes), t.across, t.down};
  } else if (const U nodes = U(n.inputs[Shares].size())) {
    to.shares.room = UINT32_MAX;
    for (U e = 0; e < nodes; ++e) {
      const SlotRef rest = SlotRef::input(Shares, std::int32_t(e), view3d::LampSharesRest);
      to.shares.room = U(std::min<A>(to.shares.room, bytes_of(find(rest)) / 4));
      to.shares.part[e] = {address(rest), handle(SlotRef::input(Shares, std::int32_t(e), view3d::LampSharesLight))};
    }
  }
  // What is in the way of each of the lamps' nodes, by its place among those that the ports have: node k's in kOpaque's digit k, from 1.
  to.has = lit ? 4 : 0;
  for (const auto& [port, param, all, bit] : {std::tuple{U(Casters), kOpaque, &to.casters, 8u}, std::tuple{U(Veils), kSheer, &to.veils, 16u}})
    for (U k = 0; k < view3d::kMostNodes; ++k)
      if (const U which = n.params[param].u >> 4 * k & 15) (*all)[k] = handle(SlotRef::input(port, std::int32_t(which - 1))), to.has |= 1u << (bit + k);
  const TableRow row = c.table(*e);
  if (!row.bytes.empty()) {
    to.rows = row.address + sizeof to;  // they follow
    std::memcpy(row.bytes.data(), &to, sizeof to);
    for (U k = 0; k < n.inputs[Rows].size(); ++k) {
      const A at = address(SlotRef::input(Rows, std::int32_t(k)));
      std::memcpy(row.bytes.data() + sizeof to + k * sizeof at, &at, sizeof at);
    }
  }
  const By over = over_of(pass);
  const auto part = rays::parts::part(c, over);
  const Push p{address(SlotRef::own(Values)), address(SlotRef::own(Addresses)), address(SlotRef::own(Own)), address(SlotRef::own(Rays)), address(SlotRef::own(More)), row.address, address(SlotRef::own(Means)), address(SlotRef::own(Sides)), address(SlotRef::own(Tiles)), (pass >= Over && pass < Spread ? pass - Over : 0) | (part[1] ? kHeld : 0), part[0]};
  gpu::Pipeline* pipeline = pipelines[1 + (glass ? kEntries : 0) + (pass == Spread ? kEntries - 1 : std::min(pass, U(Over)) - First)];
  const U sizes = over == By::Rows ? 0 : c.uses[find(SlotRef::own(pass == OwnRays || pass == Join ? Own : Tiles))].at(0);
  const Grid grid = pass == Spread ? Grid{c.width, c.height} : places_of(c.width, c.height);
  rays::parts::dispatch(c, *e, pipeline, &p, sizeof p, over, (grid.width + 7) / 8, (grid.height + 7) / 8, sizes);
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, kOwnHead / 4> w{};
  if (!words.empty() && words[0].size() >= kOwnHead) std::memcpy(w.data(), words[0].data(), kOwnHead);
  for (const U k : {0u, 1u}) {
    if (w[kCount + k] > w[kGiven + k]) j.overflowed(k, w[kCount + k]);
    else j.needed(k, w[kCount + k]);
  }
  return j;
}

// The nodes' implementations: those of a frame where nothing wears a package's shader, and those of one where something does,
// whose kernels read what that says of its surface.
void add_members(Registry& r, bool worn) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_mirror: " + error); };
  view3d::ensure_surface_forms(r);
  const auto addresses = id_step::addresses_pipeline();
  for (const MirrorQuality& quality : kMirrorQualities)
    for (const char* kind : {kSkyMirror, kMirrorRays, kRecord}) {
    const bool tells = kind != kSkyMirror;
    Implementation i;
    i.kind = kind;
    i.group = mirror_group(quality), i.id = worn ? i.group + ".materials" : i.group;
    i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.forms = {tells ? kRecordForm : view3d::kMirrorForm, "", {view3d::surface_forms(), {view3d::kSurfacesForm, view3d::kDrawnForm}, {view3d::kLampSharesForm, view3d::kManySharesForm}, {view3d::kAroundForm, view3d::kKnottedForm, view3d::kSentGridForm}, {rays::kSceneForm}, {rays::kSceneForm}, {rays::kSceneForm}, {view3d::kMaterialsForm}, {rows::kForm, shapes::kTableForm}, {view3d::kHiddenForm}}};
    if (!tells) i.forms.inputs.insert(i.forms.inputs.end(), 2, {kRecordForm});
    auto& x = i.exec;
    x.modules = worn ? decltype(x.modules){addresses.module, shaders::mirror_materials(), shaders::mirror_materials_glass()} : decltype(x.modules){addresses.module, shaders::mirror(), shaders::mirror_glass()};
    x.fits = [worn](const FitContext& c) { return c.within(worn ? "surfaces without a package's shader" : "surfaces that wear a package's shader", c.nodes[0]->inputs[Materials].empty() == worn, 0); };
    x.pipelines = {addresses};
    for (const U glass : {1u, 2u})
      for (const char* entry : {"csFirst", "csShare", "csList", "csOwn", "csJoin", "csTell", "csFind", "csOver", "csSpread"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[glass], entry, std::string("sky_mirror.") + entry});
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{shaders::mirror(), shaders::mirror_images()}, {shaders::mirror_glass(), shaders::mirror_glass_images()},
        {shaders::mirror_materials(), shaders::mirror_materials_images()}, {shaders::mirror_materials_glass(), shaders::mirror_materials_glass_images()}};
    view3d::images_step::with_images(x, pairs);
    const bool own = quality.own != 0;
    x.plan = [own](std::span<const NodeShape> nodes, const PlanContext& pc) { return plan(nodes, pc, own); };
    x.outputs = [tells](const SizeContext& c) { return std::vector<std::vector<A>>{tells ? std::vector<A>{sizeof(view3d::SurfaceCamera) + kTold * places_of(c.width, c.height).count()} : std::vector<A>{0, rest_room(c) * view3d::kMirrorBytes, 0}}; };
    x.sizes = [quality](const SizeContext& c) { return sizes(c, quality); }, x.judge = judge;
    x.cpu = [quality](const CpuContext& c) { put(c, quality); };
    x.record = [own](RecordContext& c) { record(c, own); };
    require(r.add_implementation(std::move(i), &error));
  }
}

}  // namespace

std::string mirror_group(const MirrorQuality& q) { return std::to_string(q.first) + "." + std::to_string(q.own) + "." + std::to_string(q.times) + "." + std::to_string(q.steps) + "." + std::to_string(q.least) + "." + std::to_string(q.seen); }

std::optional<NodeRef> Lit::mirror(GraphBuilder& b, const std::vector<Input>& formulas, NodeRef surfaces, const std::vector<Input>& shares, NodeRef around, const std::vector<Input>& sent, const std::vector<Input>& materials, const std::vector<Input>& hidden, U step, U light, bool whole, std::span<const std::array<std::optional<NodeRef>, 2>> casters) {
  if (!all_) return std::nullopt;  // with nothing in the way the closed form is all
  bool some = false;
  // What is alone has only itself to mirror, which shows on a metal; a graph's surface or a solid by itself pays for no rays.
  U things = 0;
  d_->scene3->each_draw([&](U, const scene::Draw3& d) { things += d.copied ? 2 : 1; });
  d_->scene3->each_draw([&](U, const scene::Draw3& d) {
    if (some || d.domain != schema::RadiometricDomain::SceneReferred || d.translucent || scene::answers_light(d)) return;
    if (d.shader) {  // what it says of its surface is known on the GPU alone
      some = !materials.empty();
      return;
    }
    const auto& m = d.material;
    if (things == 1 && d.maps.empty() && m.metalness == 0) return;
    // A map's own words, or a row's, are known on the GPU alone.
    some = m.roughness * m.roughness < (m.metalness > 0 ? kWide : kWidePlain) || std::ranges::any_of(d.maps, [](const scene::SurfaceMap& map) { return map.kind == schema::SurfaceMapKind::MetalRoughness; }) ||
           (d.copied && d.copied->looks && (d.copied->own[1] != eval::kNone || d.copied->own[2] != eval::kNone));
  });
  if (!some) return std::nullopt;
  if (!all_at_) all_at_ = rays::add_scene(b, *all_);
  const auto of = [](const std::optional<NodeRef>& n) { return n ? std::vector{Input::of(*n)} : std::vector<Input>{}; };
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
  const Params params{Value::of(d_->view->hash), Value::of(d_->scene3->hash), Value::u32(step), Value::u32(light), Value::boolean(whole), Value::of(taken_by(*d_->scene3).hash), Value::f32(d_->around->reach), Value::u32(which[0]), Value::u32(which[1])};
  const std::vector<Input> rows = rays::met::add_looks(b, *d_);
  std::vector<Input> told, lit_by{Input::of(around)};
  lit_by.insert(lit_by.end(), sent.begin(), sent.end());
  const auto rays_of_it = [&](bool shared) {
    // Its rays are lit as the view has it where that says how much arrives. One for other frames to read is made of the scene alone:
    // each of those would else have to know what arrives in this one.
    Params record = params;
    record.push_back(Value::u32(0));
    std::vector<std::vector<Input>> reads{formulas, {Input::of(surfaces)}, shared ? std::vector<Input>{} : shares, shared ? sent : lit_by, of(all_at_), scenes[0], scenes[1], materials, rows, hidden};
    return shared ? b.add(kRecord, std::move(record), std::move(reads), kRecordPlace) : b.add(kMirrorRays, std::move(record), std::move(reads));
  };
  if (!record_) record_ = {rays_of_it(beside_), step};
  // Another view of the frame has moved by a part of the shutter, and what moves fast mirrors something else in it: it sends rays of its own too.
  else if (record_->second != step) told.push_back(Input::of(rays_of_it(false)));
  told.push_back(Input::of(record_->first));
  return b.add(kSkyMirror, params, {formulas, {Input::of(surfaces)}, shares, lit_by, of(all_at_), scenes[0], scenes[1], materials, rows, hidden, std::move(told), {}});
}

void register_mirror(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_mirror: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  if (!view || !r.kind(kSkyLight)) throw std::logic_error("register_mirror: after register_sky");
  require(r.add_form({.id = kRecordForm, .components = {{.name = "told", .kind = gpu::SlotKind::Bytes, .record_bytes = 4}}, .rounding = "", .together = true}, &error));
  PortDecl seen, shares, round, scene, casters, veils, materials, rows, hidden, told, others;
  shares.name = "shares", shares.list = true;
  round.name = "around", round.list = true;
  seen.name = "seen", scene.name = "scene", scene.structure = Structure::Records;
  casters = scene, veils = scene, casters.name = "casters", veils.name = "veils", casters.list = veils.list = true;
  materials.name = "materials", materials.list = true;
  rows = scene, rows.name = "rows", rows.list = true;
  hidden.name = "hidden", hidden.list = true;
  told.name = "records", told.list = true;
  others.name = "others", others.list = others.other_frames = true;
  NodeKind k;
  k.stage = Stage::Data;
  k.inputs = {view->inputs.at(0), seen, shares, round, scene, casters, veils, materials, rows, hidden};
  k.params = view->params;
  const auto param = [&](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  };
  param("light", ParamType::U32), param("whole", ParamType::Bool), param("through", ParamType::Hash), param("reach", ParamType::F32), param("casters", ParamType::U32), param("veils", ParamType::U32);
  k.output = as_port(Seen);  // as large as the surfaces
  k.id = kSkyMirror;
  k.reuse = Reuse::Frame;  // it has records beside its surfaces' own, as kSkyLight has
  k.inputs.push_back(told), k.inputs.push_back(others);
  require(r.add_kind(k, &error));
  k.inputs.resize(Told);
  param("set", ParamType::U32);
  k.id = kMirrorRays;
  require(r.add_kind(k, &error));
  k.id = kRecord, k.reuse = Reuse::Shared;
  require(r.add_kind(k, &error));

  add_members(r, false);
  for (const char* kind : {kSkyMirror, kMirrorRays, kRecord})
    for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(kind, cls, {mirror_group(kMirrorQualities[0])}, &error));
}

void add_mirror_materials(Registry& r) {
  if (r.kind(kSkyMirror) && r.kind(view3d::kMaterials)) add_members(r, true);
}

}  // namespace palladion::render::sky
