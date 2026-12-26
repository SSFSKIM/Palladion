#include "palladion/render/traced/traced.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/images_step.h"
#include "../../view3d/src/lit_step.h"
#include "palladion/graph/forms.h"
#include "palladion/ir/look.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/light/lamps.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/render/view3d/takes.h"
#include "palladion/shaders/pld_traced_shaders.h"

namespace palladion::render::traced {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
namespace id_step = view3d::id_step;

enum Param : U { kViewHash, kScene, kStep, kThrough, kShown, kLook, kPart };  // the first three are engine.view3d's, which id_step reads
enum Port : U { Formulas, Seen, Casters, Veils, Rows, Before };
enum Slot : U { StepRecord, Records, Addresses, Meshes, Values, RowsAt, More, Pieces, Work, LitPlaces };
enum Part : U { Light, Shown, Squares, PlacesOf, StateOf, Learned };
constexpr U kCells = 1 << 16, kCellRows = 512;  // traced_learned.slang's
#ifndef WAYS_ACROSS
#define WAYS_ACROSS 8
#endif
constexpr A kHeard = 12 * WAYS_ACROSS * WAYS_ACROSS, kCell = 2 * WAYS_ACROSS * (WAYS_ACROSS + 1) + 8;
constexpr U kBeams = 1 << 15, kLit = 1 << 19;  // traced_lit.slang's
constexpr A kBeam = 8, kFalls = 4, kPlaceLit = 32 + 80, kLearned = kCells * (kHeard + kCell) + kBeams * (kBeam + kFalls);
constexpr U kDispatches = 4, kBins = 256, kPiece = 32, kPieces = 16384;  // traced_state.slang's
enum Pass : U { WriteAddresses, Clear, Begin, Groups, Recall, RecallBeams, Fall, Paths, Measure, Round, Level, Learn, LearnBeams };

// traced.slang's.
struct Moment {
  view3d::SurfaceCamera camera;
  float overhead[4], horizon[4], ground[4], mirrored[3][4];
  float near, far;
  U lamps, bit;  // the shutter's moment that a structure knows it by
};
static_assert(sizeof(Moment) == 176);
struct Frame {
  U seed, lamps, lobes, takes, things, has, reach, casting, steps;
  float guided, wide;
  U none;
  float background[4];
  Moment moment[rays::kMoments];
};
static_assert(sizeof(Frame) == 64 + 8 * 176);
constexpr U kLampCasts = 1u << 7;  // of a lamp's flags
constexpr A kQuarters = 64, kSquare = 4;  // bytes of a pixel's records
constexpr A kPlace = 12, kMore = 16, kInPieces = 8;  // and of eight by eight pixels'
constexpr A kWork = 16 + 16 * kDispatches + 4 * kBins;
struct Push {
  A frame, shaded, light, shown, squares, more, pieces, work, seen, casters, veils, rows, heard, cells, lit;
  U dispatch, none;
};
static_assert(sizeof(Push) == shaders::push::traced::g::size && sizeof(Push) <= gpu::kPushBytes);
struct SumsPush {
  A light, shown, squares, places, state, before_light, before_shown, before_squares, before_places, before_state, in_pieces, pieces, work;
  U budget, size, look;
  float background[3];
};
static_assert(sizeof(SumsPush) == shaders::push::traced_sums::g::size && sizeof(SumsPush) <= gpu::kPushBytes);
struct LearnPush {
  A before, now, cells, beams_before, beams_now, falls;
  U part;
  float power;
};
static_assert(sizeof(LearnPush) == shaders::push::traced_learn::g::size);
struct ShowPush {
  A light, shown, squares, places, store, state, told, ow, s, edge;
  U width, height;
  float background[4];
};
static_assert(sizeof(ShowPush) == shaders::push::traced_show::g::size && sizeof(ShowPush) <= gpu::kPushBytes);
static_assert(sizeof(State) == 32);
// A node's samples of all pixels together, about: 60 to 120 ms of an L4 for three scenes, and what an edit waits for.
constexpr U kSamples = 16 << 20;
static_assert(kPieces >= 2 * kSamples / 64 / kPiece);  // each place's last may be a small one
// Of each pixel by the first node: enough to tell how far off eight by eight of them are, and for a large picture as many as it has time for:
// the second node brings each place to eight (traced_sums.slang, kFewest).
float tried(const char* name, float or_else) {
  const char* v = std::getenv(name);
  return v ? std::strtof(v, nullptr) : or_else;
}
// For trials: a module's words from PLD_SPV/<its id>.spv, where there is one.
std::shared_ptr<const gpu::ShaderModule> swapped(std::shared_ptr<const gpu::ShaderModule> m) {
  const char* from = std::getenv("PLD_SPV");
  std::FILE* f = from ? std::fopen((std::string(from) + "/" + m->id + ".spv").c_str(), "rb") : nullptr;
  if (!f) return m;
  auto out = std::make_shared<gpu::ShaderModule>(*m);
  out->spirv.clear();
  for (int b; (b = std::fgetc(f)) != EOF;) out->spirv.push_back(std::uint8_t(b));
  std::fclose(f);
  return out;
}
U first_samples(A width, A height) { return U(std::clamp<A>(kSamples / (width * height), 4, 8)) / 4 * 4; }
A places_of(A width, A height) { return ((width + 7) / 8) * ((height + 7) / 8); }

view3d::Takes taken_by(const scene::Scene3& s) {
  return view3d::takes_of(s, [](const scene::Draw3&) { return true; });
}
bool shows_some(const scene::Scene3& s) {
  return std::ranges::any_of(s.runs, [](const auto& p) { return p.run->display; });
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

// Where what follows a Frame begins, in bytes.
struct Places {
  std::size_t lamps = 0, lobes = 0, takes = 0, reach = 0, casting = 0, things = 0, bytes = 0;  // `takes`, `reach`, `casting`: 0 for none
};
Places places(const Node& n, const view3d::FrameData& view) {
  const auto even = [](std::size_t b) { return (b + 15) & ~std::size_t(15); };
  const auto& s = *view.source->scene3;
  Places p;
  p.lamps = even(sizeof(Frame)), p.lobes = p.lamps + steps_of(*view.source).size() * view.view3d.lights * sizeof(light::LampRecord);
  p.bytes = even(p.lobes + light::lobe_table().size_bytes());
  if (n.params[kThrough].hash != ir::Hash{}) p.takes = p.bytes, p.bytes = even(p.bytes + taken_by(s).bytes());
  if (const std::size_t words = reach_of(s).size()) p.reach = p.bytes, p.bytes = even(p.bytes + words * sizeof(U)), p.casting = p.bytes, p.bytes = even(p.bytes + 2 * sizeof(U) * s.draw_count);
  p.things = p.bytes, p.bytes += rays::met::bytes(view);
  return p;
}

Fragment plan(std::span<const NodeShape> nodes) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const NodeShape& n = nodes.front();
  Fragment f;
  f.cpu = true;
  const auto view = id_step::slots();
  f.slots = {view[0], view[1], view[id_step::kAddresses], {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"rows", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"more"}, {"pieces"}, {"work"}, {"places"}};
  const auto pass = [](const char* name) { return PassTemplate{name, gpu::PassKind::Compute}; };
  const auto uses = [&](PassTemplate& p, std::initializer_list<Part> parts, gpu::Access how) {
    for (const U part : parts) p.uses.push_back({SlotRef::output(graph::Port::Main, part), how, cs});
  };
  const auto before = [&](PassTemplate& p, std::initializer_list<Part> parts) {
    if (!n.inputs[Before].empty())
      for (const U part : parts) p.uses.push_back({SlotRef::input(Before, 0, part), Read, cs});
  };
  f.passes.push_back(id_step::addresses_pass(n, {StepRecord, Records, Addresses, Meshes}));
  f.passes.push_back({"light.clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Work), Write, copy}}, {}, {}});
  auto begin = pass("light.begin");
  uses(begin, {Light, Shown, Squares, PlacesOf}, Write), before(begin, {Light, Shown, Squares, PlacesOf, StateOf});
  begin.uses.push_back({SlotRef::own(More), Write, cs}), begin.uses.push_back({SlotRef::own(Work), ReadWrite, cs});
  f.passes.push_back(std::move(begin));
  auto groups = pass("light.groups");
  groups.uses.push_back({SlotRef::own(Work), ReadWrite, cs});
  f.passes.push_back(std::move(groups));
  auto recall = pass("light.recall");
  uses(recall, {Learned}, Write), before(recall, {Learned});
  f.passes.push_back(recall);
  recall.name = "light.recall_beams";
  f.passes.push_back(std::move(recall));
  auto paths = pass("light.paths");
  paths.uses = id_step::uses(n);
  paths.uses.front().slot = SlotRef::own(Addresses);
  paths.uses.push_back({SlotRef::own(Values), Read, cs});
  for (const U port : {U(Seen), U(Casters), U(Veils)})
    if (!n.inputs[port].empty()) paths.uses.push_back({SlotRef::input(port, 0), Read, cs});
  paths.uses.push_back({SlotRef::own(RowsAt), Read, cs}), paths.table = RowsAt;
  for (U r = 0; r < n.inputs[Rows].size(); ++r) paths.uses.push_back({SlotRef::input(Rows, std::int32_t(r)), Read, cs});
  auto fall = paths;
  fall.name = "light.fall", before(fall, {Learned}), fall.uses.push_back({SlotRef::own(LitPlaces), Write, cs});
  f.passes.push_back(std::move(fall));
  paths.uses.push_back({SlotRef::own(LitPlaces), Read, cs});
  paths.uses.push_back({SlotRef::own(More), Read, cs}), paths.uses.push_back({SlotRef::own(Work), Read, cs | gpu::kStageIndirect});
  paths.uses.push_back({SlotRef::own(Pieces), Write, cs}), uses(paths, {Light, Shown, Squares, Learned}, ReadWrite), before(paths, {Learned});
  f.passes.push_back(std::move(paths));
  auto measure = pass("light.measure");
  uses(measure, {Light, Shown, Squares, PlacesOf}, ReadWrite);
  measure.uses.push_back({SlotRef::own(More), Read, cs}), measure.uses.push_back({SlotRef::own(Pieces), Read, cs});
  f.passes.push_back(std::move(measure));
  auto round = pass("light.round");
  uses(round, {PlacesOf}, ReadWrite), round.uses.push_back({SlotRef::own(Work), ReadWrite, cs});
  f.passes.push_back(std::move(round));
  auto level = pass("light.level");
  uses(level, {PlacesOf}, Read), uses(level, {StateOf}, Write), before(level, {StateOf}), level.uses.push_back({SlotRef::own(Work), Read, cs});
  f.passes.push_back(std::move(level));
  auto learn = pass("light.learn");
  uses(learn, {Learned}, ReadWrite);
  f.passes.push_back(learn);
  learn.name = "light.learn_beams";
  f.passes.push_back(std::move(learn));
  return f;
}
std::vector<std::vector<A>> outputs(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  const Node& n = *c.nodes[0];
  return {{pixels * kQuarters, n.params[kShown].u ? pixels * kQuarters : kQuarters, pixels * kSquare, places_of(c.width, c.height) * kPlace, told_bytes(n.params[kPart].u + 1), kLearned}};
}
Sizes sizes(const SizeContext& c) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (!s.error.empty()) return s;
  s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses], view.slots[view3d::raster_step::kMeshes], places(*c.nodes[0], view_of(c.frame)).bytes, sizeof(A) * std::max<std::size_t>(c.nodes[0]->inputs[Rows].size(), 1),
             places_of(c.width, c.height) * (kInPieces + kMore) + kPieces * kMore, kPieces * 64 * (kSquare + (c.nodes[0]->params[kShown].u ? 2 : 1) * kQuarters), kWork, kLit * kPlaceLit};
  if (c.dispatch_limit && std::max<A>((std::max(c.width, c.height) + 7) / 8, (places_of(c.width, c.height) + 63) / 64) > c.dispatch_limit) s.error = "all the light: a larger picture than one dispatch covers";
  else if (c.slot_bytes_limit && A(c.width) * c.height * kQuarters > c.slot_bytes_limit) s.error = "all the light: a slot exceeds the contiguous byte limit";
  return s;
}

void put(const CpuContext& c) {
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
  f.has = (n.inputs[Casters].empty() ? 0 : 1) | (n.inputs[Veils].empty() ? 0 : 2) | (n.params[kShown].u ? 4 : 0);
  std::ranges::copy(background_of(*d.view), f.background);
  f.guided = tried("PLD_GUIDED", .7f), f.wide = tried("PLD_GUIDE_WIDE", 32), f.none = U(tried("PLD_TRIED", 0));

  const auto steps = steps_of(d);
  const U all = U(scene::scene3_steps(d));
  const auto casting = view3d::casting_lamps(s);
  std::vector<std::byte> one(view3d::lit_step::bytes(view));
  std::vector<view3d::SurfaceCamera> cameras;
  for (std::size_t k = 0; k < steps.size(); ++k) {
    view3d::lit_step::put(view, steps[k], std::min(steps[k], view.view3d.steps3d - 1), c.width, one.data());
    cameras.emplace_back();
    std::memcpy(&cameras.back(), one.data(), sizeof(view3d::SurfaceCamera));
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
    moment.camera = cameras[k], moment.lamps = U((at.lamps + k * f.lamps * sizeof(light::LampRecord)) / 4), moment.bit = 1u << m;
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
  if (at.takes) taken_by(s).put(&view, to, at.takes), f.takes = U(at.takes / 4);
  if (const auto reach = reach_of(s); !reach.empty()) std::memcpy(to + at.reach, reach.data(), reach.size() * sizeof(U)), f.reach = U(at.reach / 4);
  if (const auto& opaque = regions::FrameContext::from(c.frame).producers.rays->scenes; at.casting && !n.inputs[Casters].empty()) {
    const std::vector<U> casting = casting_of(*opaque.at(1), s.draw_count);
    std::memcpy(to + at.casting, casting.data(), casting.size() * sizeof(U)), f.casting = U(at.casting / 4);
  }
  f.things = U(at.things / 4);
  const std::vector<U> things = rays::met::things(c.frame, view, *regions::FrameContext::from(c.frame).producers.rays->scenes.at(0));
  std::memcpy(to + at.things, things.data(), things.size() * 4);
  std::memcpy(to, &f, sizeof f);
}

A address_of(const RecordContext& c, const gpu::PassEncoder& e, const SlotRef& at, bool handle = false) {
  const auto it = std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot);
  if (it == c.tmpl.uses.end()) return 0;
  const U use = c.uses[std::size_t(it - c.tmpl.uses.begin())].at(0);
  return handle ? e.handle(use) : e.address(use);
}

void record(RecordContext& c) {
  const Node& n = *c.nodes[0];
  const U pass = c.template_index;
  if (pass == Clear) return void(c.list.fill(c.pass, 0, kWork, 0));
  const auto pipelines = view3d::images_step::of_frame(c, !view_of(c.frame).view3d.images.empty());
  if (pass == WriteAddresses) return id_step::record_addresses(c, pipelines[0]);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto own = [&](U slot) { return address_of(c, *e, SlotRef::own(slot)); };
  const auto sum = [&](U part) { return address_of(c, *e, SlotRef::output(graph::Port::Main, part)); };
  const auto before = [&](U part) { return address_of(c, *e, SlotRef::input(Before, 0, part)); };
  const bool shown = n.params[kShown].u != 0;
  if (pass == Recall || pass == Learn || pass == RecallBeams || pass == LearnBeams) {
    constexpr A beams = kCells * (kHeard + kCell);
    const LearnPush p{before(Learned), sum(Learned), sum(Learned) + kCells * kHeard, before(Learned) ? before(Learned) + beams : 0, sum(Learned) + beams, sum(Learned) + beams + kBeams * kBeam, n.params[kPart].u, tried("PLD_GUIDE_POWER", 0)};
    if (pass == Recall || pass == Learn) e->dispatch(pipelines[pass == Recall ? 8 : 9], &p, sizeof p, kCellRows, kCells / kCellRows);
    else e->dispatch(pipelines[pass == RecallBeams ? 10 : 11], &p, sizeof p, pass == RecallBeams ? kBeams / 64 : 1);
    return e->end();
  }
  if (pass != Paths && pass != Fall) {
    const auto& back = background_of(*view_of(c.frame).source->view);
    const SumsPush p{sum(Light), shown ? sum(Shown) : 0, sum(Squares), sum(PlacesOf), sum(StateOf), before(Light), shown ? before(Shown) : 0, before(Squares), before(PlacesOf), before(StateOf), own(More), own(Pieces), own(Work),
                     kSamples, c.width | c.height << 16, (tried("PLD_RELATIVE", 0) > 0 ? 7u : n.params[kLook].u) | first_samples(c.width, c.height) << 8, {back[0], back[1], back[2]}};
    const U wide = (c.width + 7) / 8, high = (c.height + 7) / 8;
    gpu::Pipeline* const by = pipelines[3 + (pass < Paths ? pass - Begin : pass - Measure + 2)];
    if (pass == Begin || pass == Measure) e->dispatch(by, &p, sizeof p, wide, high);
    else e->dispatch(by, &p, sizeof p, pass == Round ? (wide * high + 63) / 64 : 1);
    return e->end();
  }
  const auto scene = [&](U port) { return n.inputs[port].empty() ? A(0) : address_of(c, *e, SlotRef::input(port, 0), true); };
  const TableRow table = c.table(*e);
  for (std::size_t k = 0; k < n.inputs[Rows].size() && !table.bytes.empty(); ++k) {
    const A at = address_of(c, *e, SlotRef::input(Rows, std::int32_t(k)));
    std::memcpy(table.bytes.data() + k * sizeof at, &at, sizeof at);
  }
  Push p{own(Values), own(Addresses), sum(Light), sum(Shown), sum(Squares), own(More) + places_of(c.width, c.height) * kInPieces, own(Pieces), own(Work), scene(Seen), scene(Casters), scene(Veils), table.address, sum(Learned), before(Learned) ? before(Learned) + kCells * kHeard              : 0, before(Learned) && !(U(tried("PLD_TRIED", 0)) & 8) ? own(LitPlaces) : 0, 0, n.params[kPart].u};
  if (pass == Fall) {
    if (p.lit) e->dispatch(pipelines[n.params[kThrough].hash != ir::Hash{} ? 13 : 12], &p, sizeof p, kLit / 64);
    return e->end();
  }
  const auto work = std::ranges::find(c.tmpl.uses, SlotRef::own(Work), &UseTemplate::slot);
  // Each place, and each piece of one, is one group's alone, so these run into one another; and the card's others come between them.
  for (; p.dispatch < kDispatches; ++p.dispatch)
    e->dispatchIndirect(pipelines[1 + (n.params[kThrough].hash != ir::Hash{} ? 1 : 0)], &p, sizeof p, c.uses[std::size_t(work - c.tmpl.uses.begin())].at(0), 16 * (1 + p.dispatch));
  e->end();
}

Fragment show_plan(std::span<const NodeShape>) {
  constexpr U cs = gpu::kStageCompute;
  Fragment f;
  f.slots = {{"told", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  PassTemplate show{"light.show", gpu::PassKind::Compute}, tell{"light.tell", gpu::PassKind::Compute};
  for (const U part : {Light, Shown, Squares, PlacesOf}) show.uses.push_back({SlotRef::input(0, 0, part), Read, cs});
  for (U part = 0; part < 4; ++part) show.uses.push_back({SlotRef::output(graph::Port::Main, part), Write, cs});
  tell.uses = {{SlotRef::input(0, 0, StateOf), Read, cs}, {SlotRef::input(0, 0, PlacesOf), Read, cs}, {SlotRef::own(0), Write, cs}};
  f.passes = {std::move(show), std::move(tell)};
  f.judged = {{graph::kToldPoint, {0}}};
  return f;
}
void record_show(RecordContext& c) {
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const Node& n = *c.nodes[0];
  const auto in = [&](U part) { return address_of(c, *e, SlotRef::input(0, 0, part)); };
  const auto out = [&](U part, bool handle = true) { return address_of(c, *e, SlotRef::output(graph::Port::Main, part), handle); };
  ShowPush p{in(Light), n.params[1].u ? in(Shown) : 0, in(Squares), in(PlacesOf), out(3, false), in(StateOf), address_of(c, *e, SlotRef::own(0)), out(0), out(1), out(2), c.width, c.height, {}};
  std::memcpy(p.background, n.params[0].f.data(), 3 * sizeof(float));
  if (c.template_index == 0) e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  else e->dispatch(c.pipelines[1], &p, sizeof p, U(((told_bytes(n.params[2].u) + places_of(c.width, c.height) * kPlace) / 4 + 63) / 64));
  e->end();
}

}  // namespace

U at_once(U width, U height, A limit) {
  const A sum = A(width) * height * (2 * kQuarters + kSquare) + places_of(width, height) * kPlace;
  return U(std::clamp<A>(limit / 4 * 3 / sum, 1, 3) - 1);  // the rest is for the scene's structures; two keep the card busy: a part is long
}
A told_bytes(U sums) { return sizeof(State) + sizeof(State::After) * A(sums); }
U most_sums(U width, U height, U samples) {
  const U doublings = std::bit_width(samples);  // no place gets more at once than it had
  return U(std::min<A>((A(width) * height * samples + kSamples - 1) / kSamples + doublings, 1 << 14));
}

std::string refusal(const scene::FrameDescription& d) {
  const scene::Scene3& s = *d.scene3;
  const auto some = [&](auto&& of) { return std::ranges::any_of(s.runs, [&](const auto& p) { return std::ranges::any_of(p.run->draws, of); }); };
  std::vector<const char*> what;
  const auto has = [&](bool is, const char* name) { if (is) what.push_back(name); };
  has(!s.fill.dark(), "a fill light (it has to be described with all the light)");
  has(!s.cards.empty(), "drawings or text on cards in the world");
  has(!s.densities.empty(), "light or mist in the air");
  has(!d.world.empty(), "layers in the world");
  has(s.picture.has_value(), "a sky that is a picture");
  has(s.lamps.size() > ir::kMostLampBits && std::ranges::any_of(s.lamps, [](const scene::Lamp& l) { return !l.stands_in.empty(); }), "a lamp that stands in a thing beside more than 64 lamps");
  has(some([](const scene::Draw3& w) { return w.shader != nullptr; }), "a surface with a shader of the package");
  has(some([](const scene::Draw3& w) { return w.lines.has_value(); }), "lines on a surface");
  has(some([](const scene::Draw3& w) { return w.kind == scene::Draw3::Kind::Kernel && exprnodes::leaf_steps(w.kernel) > 1; }), "a surface that changes its shape while the shutter is open");
  has(d.overlay.size() > 1 && steps_of(d).size() > 1, "drawings that move over 3D that moves, while the shutter is open");  // one view stands under all of the overlay's steps
  if (what.empty()) return "";
  std::string all = "ALL_LIGHT_UNSUPPORTED: all the light isn't followed yet in a frame with ";
  for (std::size_t k = 0; k < what.size(); ++k) all += (k == 0 ? "" : k + 1 < what.size() ? ", " : " and ") + std::string(what[k]);
  return all;
}

Things Things::of(const std::shared_ptr<const scene::FrameDescription>& d, std::function<std::size_t(const ir::Hash&)> mesh_bytes) {
  Things out;
  const U steps = U(scene::scene3_steps(*d));
  rays::Casters::Choice choice;
  choice.bytes = std::move(mesh_bytes);
  if (shadows::casts(*d)) out.casters = rays::Scenes::of(d, steps, choice);
  choice.seen = true;
  out.seen = rays::Casters::of(d, steps, rays::kMoments, choice);
  return out;
}
std::vector<std::shared_ptr<const rays::Casters>> Things::all() const {
  std::vector<std::shared_ptr<const rays::Casters>> out{seen};
  for (auto& c : casters.all()) out.push_back(std::move(c));
  return out;
}

NodeRef add_view(GraphBuilder& b, const scene::FrameDescription& d, const Things& things, const std::vector<Input>& formulas, std::string_view view_transform, U sums) {
  const auto scene = [&](const std::shared_ptr<const rays::Casters>& c) { return c ? std::vector{Input::of(rays::add_scene(b, *c))} : std::vector<Input>{}; };
  if (!things.seen) throw std::invalid_argument("ALL_LIGHT_UNSUPPORTED: a frame whose 3D shows no surface");
  const auto seen = scene(things.seen), casters = scene(things.casters.opaque), veils = scene(things.casters.translucent);
  const U steps = U(scene::scene3_steps(d));
  const bool shown = shows_some(*d.scene3);
  const ir::Hash through = taken_by(*d.scene3).hash;
  const std::vector<Input> rows = rays::met::add_looks(b, *d.scene3);
  schema::Look look = schema::Look::Film;
  for (const ir::Look& l : ir::kLooks)
    if (l.view_transform == ir::shown_by(view_transform, d.view->look)) look = l.id;
  std::vector<Input> before;
  sums = std::max(sums, 1u);
  for (U part = 0; part < sums; ++part)
    before = {Input::of(b.add(kLightSum, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(steps / 2), Value::of(through), Value::boolean(shown), Value::u32(U(look)), Value::u32(part)},
                              {formulas, seen, casters, veils, rows, before}))};
  return b.add(kView, {Value::f32s(background_of(*d.view)), Value::boolean(shown), Value::u32(sums)}, {before});
}

void register_traced(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_traced: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  if (!view || !r.kind(rays::kSceneRays)) throw std::logic_error("register_traced: after the view's kinds and the rays'");
  const auto param = [](const char* name, ParamType type, std::uint8_t count = 1) {
    ParamDecl p;
    p.name = name, p.type = type, p.count = count;
    return p;
  };
  const auto bytes = [](const char* name, U record) { return Component{name, gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, record}; };
  Form form{kSumForm, {bytes("light", kQuarters), bytes("shown", kQuarters), bytes("squares", kSquare), bytes("places", 4), bytes("state", 4), bytes("learned", 4)}, ""};
  form.for_later = true;
  require(r.add_form(std::move(form), &error));
  Raster raster;
  raster.grid = Grid::frame();
  const ProductType sum_type{Domain::Data, Structure::PerPixel, Coverage::None, raster};
  NodeKind sum;
  sum.id = kLightSum, sum.stage = Stage::Data;
  PortDecl scene, before;
  scene.structure = Structure::Records, scene.list = true, before.name = "before", before.list = true;
  PortDecl casters = scene, veils = scene, rows = scene;
  scene.name = "seen", casters.name = "casters", veils.name = "veils", rows.name = "rows";
  sum.inputs = {view->inputs.at(0), scene, casters, veils, rows, before};
  sum.params = view->params;
  sum.params.push_back(param("through", ParamType::Hash)), sum.params.push_back(param("shown", ParamType::Bool)), sum.params.push_back(param("look", ParamType::U32)), sum.params.push_back(param("part", ParamType::U32));
  sum.output = fixed(sum_type), sum.reuse = Reuse::Shared;
  require(r.add_kind(std::move(sum), &error));
  NodeKind show;
  show.id = kView, show.stage = Stage::Scene, show.conversion = view->conversion;
  PortDecl of;
  of.name = "sum";
  of.list = true;
  show.inputs = {of};
  show.params = {param("background", ParamType::F32, 3), param("shown", ParamType::Bool), param("sums", ParamType::U32)};
  show.output = view->output;
  require(r.add_kind(std::move(show), &error));

  view3d::ensure_surface_forms(r);
  const auto addresses = id_step::addresses_pipeline();
  {
    Implementation i;
    i.kind = kLightSum, i.id = "traced.paths";
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.forms = {kSumForm, "", {view3d::surface_forms(), {rays::kSceneForm}, {rays::kSceneForm}, {rays::kSceneForm}, {rows::kForm}, {kSumForm}}};
    auto& x = i.exec;
    x.modules = {addresses.module, swapped(shaders::traced()), swapped(shaders::traced_glass()), swapped(shaders::traced_sums()), swapped(shaders::traced_learn())};
    x.pipelines = {addresses};
    for (const U glass : {1u, 2u}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[glass], "csPaths", glass == 2 ? "traced.paths.glass" : "traced.paths"});
    for (const char* entry : {"csBegin", "csGroups", "csMeasure", "csRound", "csLevel"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], entry, std::string("traced.") + entry});
    for (const char* entry : {"csRecall", "csLearn", "csRecallBeams", "csLearnBeams"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[4], entry, std::string("traced.") + entry});
    for (const U glass : {1u, 2u}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[glass], "csFall", glass == 2 ? "traced.fall.glass" : "traced.fall"});
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{x.modules[1], swapped(shaders::traced_images())}, {x.modules[2], swapped(shaders::traced_glass_images())}};
    view3d::images_step::with_images(x, pairs);
    x.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes); };
    x.outputs = outputs, x.sizes = sizes, x.cpu = put, x.record = record;
    require(r.add_implementation(std::move(i), &error));
    require(r.prefer(kLightSum, gpu::DeviceClass::VulkanCore, {"traced.paths"}, &error));
  }
  Implementation i;
  i.kind = kView, i.id = "traced.show";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kStoredView, "", {{kSumForm}}};
  auto& x = i.exec;
  x.modules = {shaders::traced_show()};
  x.pipelines = {gpu::ComputePipelineDesc{x.modules[0], "csShow", "traced.show"}, gpu::ComputePipelineDesc{x.modules[0], "csTell", "traced.tell"}};
  x.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return show_plan(nodes); };
  x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, 0, 0, A(c.width) * c.height * 64}}; };
  x.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {told_bytes(c.nodes[0]->params[2].u) + places_of(c.width, c.height) * kPlace};
    return s;
  };
  x.judge = [](std::uint32_t, std::span<const std::span<const std::byte>>) { return Judgement{}; };
  x.record = record_show;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kView, gpu::DeviceClass::VulkanCore, {"traced.show"}, &error));
}

}  // namespace palladion::render::traced
