#include "palladion/render/traced/traced.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <stdexcept>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/images_step.h"
#include "../../view3d/src/lit_step.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/today.h"
#include "palladion/ir/look.h"
#include "palladion/render/light/lamps.h"
#include "palladion/render/materials/asked.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/render/view3d/takes.h"
#include "palladion/scene/cutting.h"
#include "palladion/scene/moments.h"
#include "palladion/shaders/pld_traced_shaders.h"

namespace palladion::render::traced {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
namespace id_step = view3d::id_step;

enum Param : U { kViewHash, kScene, kStep, kThrough, kShown, kLook, kPart, kRounds };  // the first three are engine.view3d's, which id_step reads; the last one's kLightSumMaterials' alone
enum Port : U { Formulas, Seen, Casters, Veils, Rows, Before, Textures };  // likewise
enum Slot : U { StepRecord, Records, Addresses, Meshes, Values, RowsAt, More, Pieces, Work, kAsked };  // from there on materials::Asked's
enum Part : U { Light, Shown, Squares, PlacesOf, StateOf, Learned };
constexpr U kCells = 1 << 16, kCellRows = 512, kWaysAcross = 8;  // traced_learned.slang's
constexpr A kHeard = 16 * kWaysAcross * kWaysAcross + 12, kCell = 2 * kWaysAcross * (kWaysAcross + 1) + 8, kLearned = kCells * (kHeard + kCell);
constexpr U kDispatches = 4, kBins = 256, kPiece = 32, kPieces = 32768;  // traced_state.slang's
enum Pass : U { WriteAddresses, Clear, Begin, Groups, Recall, Paths, Measure, Round, Level, Learn };
// Where surfaces wear shaders, Paths is so many passes: for each round of the list's places a first wave of paths, and then kWaves times how many asked
// (materials::Asked), what the shaders say, and a further wave.
enum Wave : U { AskedGroups, Answers, Further, kInWave };
constexpr U kWaves = 64;             // even: a round begins with the lists of turn 0, which the last groups of the one before have made empty
constexpr U kRoundOf = 1 << 14, kMostRounds = 64, kWaits = 64, kAskersAcross = 128;  // traced_state.slang's and traced.slang's
constexpr U kAskedPiece = 8;         // samples that one thread follows there: in a room each asks five or ten times
constexpr U kAskedSamples = 8 << 20; // and a node's of all pixels
constexpr U in_round() { return 1 + kInWave * kWaves; }

// traced.slang's.
struct Moment {
  view3d::SurfaceCamera camera;
  float overhead[4], horizon[4], ground[4], mirrored[3][4];
  float near, far;
  U lamps, bit;  // by which the structures of its set know it
  U later;       // from the number of a mesh that is made for the frame to that of the same at this moment (id_step::Later)
  float sends;
  U set;
  U none;
};
static_assert(sizeof(Moment) == 192);
struct Frame {
  U seed, lamps, lobes, takes, things, has, reach, casting, steps;
  float cell;
  U still, says;
  U sets;     // of moments: each has structures of its own (rays::Casters::Choice::sets)
  U handles;  // where those of all sets are told, among what `rows` leads to: how many words of 8 bytes come before; three for each set
  U none[2];
  float background[4];  // and then a Moment for each of `steps`
};
static_assert(sizeof(Frame) == 80 && kMostSets * rays::kMoments == 256);
constexpr std::array<U, 3> kAsked3{Seen, Casters, Veils};  // of a set, in this order
constexpr U kLampCasts = 1u << 7;  // of a lamp's flags
constexpr A kQuarters = 64, kLights = 96, kSquare = 8;  // bytes of a pixel's records
constexpr A kPlace = 12, kMore = 16, kInPieces = 8;  // and of eight by eight pixels'
constexpr A kWork = 16 + 16 * kMostRounds + 4 * kBins;
struct Push {
  A frame, shaded, light, shown, squares, more, pieces, work, seen, casters, veils, rows, heard, cells;
  U dispatch, wave;
};
struct AskingPush : Push {
  A asks;
};
static_assert(sizeof(AskingPush) == shaders::push::traced_asks::g::size && sizeof(AskingPush) <= gpu::kPushBytes);
enum WaveBits : U { kTurn = 1, kResumes = 2, kAsksNoMore = 4 };
constexpr U kInRounds = 1u << 31;  // of SumsPush::look
static_assert(sizeof(Push) == shaders::push::traced::g::size && sizeof(Push) <= gpu::kPushBytes);
struct SumsPush {
  A light, shown, squares, places, state, before_light, before_shown, before_squares, before_places, before_state, in_pieces, pieces, work;
  U budget, size, look;
  float background[3];
};
static_assert(sizeof(SumsPush) == shaders::push::traced_sums::g::size && sizeof(SumsPush) <= gpu::kPushBytes);
struct LearnPush {
  A before, now, cells;
  U part, none;
};
static_assert(sizeof(LearnPush) == shaders::push::traced_learn::g::size);
struct ShowPush {
  A light, shown, squares, places, store, state, told, ow, s, edge;
  U width, height;
  float background[3];
  U look;
};
static_assert(sizeof(ShowPush) == shaders::push::traced_show::g::size && sizeof(ShowPush) <= gpu::kPushBytes);
static_assert(sizeof(State) == 32);
// A node's samples of all pixels together, about: 60 to 120 ms of an L4 for three scenes, and what an edit waits for.
constexpr U kSamples = 16 << 20;
static_assert(kPieces >= 2 * kSamples / 64 / kPiece);  // each place's last may be a small one
// Of each pixel by the first node: enough to tell how far off eight by eight of them are, and for a large picture as many as it has time for:
// the second node brings each place to eight (traced_sums.slang, kFewest).
U first_samples(A width, A height, A all) { return U(std::clamp<A>(all / (width * height), 4, 8)) / 4 * 4; }
A places_of(A width, A height) { return ((width + 7) / 8) * ((height + 7) / 8); }
// The most groups of samples that a node's list has where shaders are asked: each place's last, and those that are full.
A most_groups(A width, A height) { return places_of(width, height) + kAskedSamples / 64 / kAskedPiece; }
static_assert(kPieces >= 2 * kAskedSamples / 64 / kAskedPiece);
materials::Asked::Room room_of(A width, A height) { return {.slots = 64 * std::min<A>(most_groups(width, height), kRoundOf), .own = kWaits}; }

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
// How many moments a node's samples are spread over: as many as there are steps of those, or a whole number of times so many.
template <class Node>
U sets_of(const Node& n) { return std::max(U(n.inputs[Seen].size()), 1u); }
// Those of them at which the kernel finds what is made for the frame: none where it has one shape for all.
std::vector<U> shape_steps(const view3d::FrameData& view) {
  return std::ranges::any_of(view.view3d.list->surfaces, [](const auto& s) { return s.steps() > 1; }) ? steps_of(*view.source) : std::vector<U>{};
}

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
  std::size_t lamps = 0, lobes = 0, takes = 0, reach = 0, casting = 0, says = 0, things = 0, bytes = 0;  // `takes`, `reach`, `casting`, `says`: 0 for none
};
// Whether a thing keeps light out, a lamp's and the sky's (rays::Casters).
bool keeps_out(const scene::Draw3& d) { return d.domain == schema::RadiometricDomain::SceneReferred && d.casts_shadows; }
// Whether light comes from behind such a one.
bool past_things(const scene::Scene3& s) {
  bool some = false;
  if (!s.sky.dark()) s.each_draw([&](U, const scene::Draw3& d) { some = some || !keeps_out(d); });
  return some;
}
bool says_some(const scene::Scene3& s) {
  bool some = past_things(s);
  s.each_draw([&](U, const scene::Draw3& d) { some = some || d.material.throws != 1; });
  return some;
}
Places places(const Node& n, const view3d::FrameData& view) {
  const auto even = [](std::size_t b) { return (b + 15) & ~std::size_t(15); };
  const auto& s = *view.source->scene3;
  Places p;
  const std::size_t moments = steps_of(*view.source).size() * sets_of(n);
  p.lamps = even(sizeof(Frame) + moments * sizeof(Moment)), p.lobes = p.lamps + moments * view.view3d.lights * sizeof(light::LampRecord);
  p.bytes = even(p.lobes + light::lobe_table().size_bytes());
  if (n.params[kThrough].hash != ir::Hash{}) p.takes = p.bytes, p.bytes = even(p.bytes + taken_by(s).bytes());
  if (const std::size_t words = reach_of(s).size()) p.reach = p.bytes, p.bytes = even(p.bytes + words * sizeof(U)), p.casting = p.bytes, p.bytes = even(p.bytes + 2 * sizeof(U) * s.draw_count);
  if (says_some(s)) p.says = p.bytes, p.bytes = even(p.bytes + sizeof(float) * s.draw_count);
  p.things = p.bytes, p.bytes += rays::met::bytes(view);
  return p;
}

Fragment plan(std::span<const NodeShape> nodes, const materials::Asked* asked) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const NodeShape& n = nodes.front();
  Fragment f;
  f.cpu = true;
  const auto view = id_step::slots();
  f.slots = {view[0], view[1], view[id_step::kAddresses], {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"rows", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"more"}, {"pieces"}, {"work"}};
  if (asked)
    for (auto& slot : asked->slots()) f.slots.push_back(std::move(slot));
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
  f.passes.push_back(std::move(recall));
  if (asked)
    for (auto& p : asked->begin(n)) f.passes.push_back(std::move(p));
  auto paths = pass("light.paths");
  paths.uses = id_step::uses(n);
  paths.uses.front().slot = SlotRef::own(Addresses);
  paths.uses.push_back({SlotRef::own(Values), Read, cs});
  for (const U port : kAsked3)
    for (U set = 0; set < n.inputs[port].size(); ++set) paths.uses.push_back({SlotRef::input(port, std::int32_t(set)), Read, cs});
  paths.uses.push_back({SlotRef::own(RowsAt), Read, cs}), paths.table = RowsAt;
  for (U r = 0; r < n.inputs[Rows].size(); ++r) paths.uses.push_back({SlotRef::input(Rows, std::int32_t(r)), Read, cs});
  paths.uses.push_back({SlotRef::own(More), Read, cs}), paths.uses.push_back({SlotRef::own(Work), Read, cs | gpu::kStageIndirect});
  paths.uses.push_back({SlotRef::own(Pieces), Write, cs}), uses(paths, {Light, Shown, Squares, Learned}, ReadWrite), before(paths, {Learned});
  if (asked) {
    paths.uses.push_back({SlotRef::own(kAsked + materials::Asked::Work), ReadWrite, cs});
    const auto pieces = std::ranges::find(paths.uses, SlotRef::own(Pieces), &UseTemplate::slot) - paths.uses.begin();
    PassTemplate further = paths;
    further.name = "light.further";
    further.uses.push_back({SlotRef::own(kAsked + materials::Asked::Groups), Read, cs | gpu::kStageIndirect});
    further.uses[pieces].access = ReadWrite;
    for (U round = 0; round < n.param("rounds")->u; ++round) {
      f.passes.push_back(paths), paths.uses[pieces].access = ReadWrite;  // the first round's is the first to write them
      for (U wave = 0; wave < kWaves; ++wave) f.passes.push_back(asked->groups()), f.passes.push_back(asked->answers(n)), f.passes.push_back(further);
    }
  } else {
    f.passes.push_back(std::move(paths));
  }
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
  f.passes.push_back(std::move(learn));
  return f;
}
// Of how many sets the structures are told beside the rows: a node with one has it in its push.
U told_sets(const Node& n) { return sets_of(n) > 1 ? sets_of(n) : 0; }

std::vector<std::vector<A>> outputs(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  const Node& n = *c.nodes[0];
  return {{pixels * kLights, n.params[kShown].u ? pixels * kQuarters : kQuarters, pixels * kSquare, places_of(c.width, c.height) * kPlace, told_bytes(n.params[kPart].u + 1), kLearned}};
}
Sizes sizes(const SizeContext& c, const materials::Asked* asked) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (!s.error.empty()) return s;
  const A later = id_step::later_bytes(view_of(c.frame), shape_steps(view_of(c.frame)).size());
  s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses] + later, view.slots[view3d::raster_step::kMeshes] + later, places(*c.nodes[0], view_of(c.frame)).bytes, sizeof(A) * std::max<std::size_t>(c.nodes[0]->inputs[Rows].size() + told_sets(*c.nodes[0]) * kAsked3.size(), 1),
             places_of(c.width, c.height) * (kInPieces + kMore) + kPieces * kMore, kPieces * 64 * (kSquare + kLights + (c.nodes[0]->params[kShown].u ? kQuarters : 0)), kWork};
  if (c.dispatch_limit && std::max<A>((std::max(c.width, c.height) + 7) / 8, (places_of(c.width, c.height) + 63) / 64) > c.dispatch_limit) s.error = "all the light: a larger picture than one dispatch covers";
  else if (c.slot_bytes_limit && A(c.width) * c.height * kLights > c.slot_bytes_limit) s.error = "all the light: a slot exceeds the contiguous byte limit";
  else if (asked && c.nodes[0]->params[kRounds].u != rounds(c.width, c.height)) s.error = "all the light: the graph was made for a picture of another size";
  else if (asked && rounds(c.width, c.height) > kMostRounds) s.error = "all the light: a larger picture than the rounds cover in which shaders are asked";
  else if (asked) asked->sizes(c, room_of(c.width, c.height), s);
  return s;
}

// A lamp at any time of the shutter that it is known at eight steps of: it goes as a thing does (scene::Along), a rectangle turns as one, and what it gives goes
// evenly from step to step. Of two steps at which it is another kind of light the nearer one's holds.
class LampWay {
 public:
  explicit LampWay(std::vector<light::LampRecord> steps) : steps_(std::move(steps)) {
    if (std::ranges::all_of(steps_, [&](const auto& l) { return l == steps_[0]; })) return;
    std::vector<scene::Along::Place> places;
    for (const light::LampRecord& l : steps_) places.push_back(place(l));
    way_.emplace(std::move(places));
  }
  light::LampRecord at(double time) const {
    if (!way_) return steps_[0];
    light::LampRecord out = steps_[std::size_t(std::clamp(std::floor(time + .5), 0., double(steps_.size() - 1)))];
    const auto [step, share] = way_->part(time);
    if (!share) return out;
    const light::LampRecord &a = steps_[step], &b = steps_[step + 1];
    constexpr U kSaid = (1u << light::kWithinFrom) - 1;  // over those stands what it is within
    if (a.kind != b.kind || ((a.flags ^ b.flags) & kSaid)) return out;
    const auto mixed = [&](float x, float y) { return float(std::max(double(x) + (double(y) - x) * *share, double(std::min(x, y)) / 4)); };  // no less than nothing
    for (std::size_t k = 0; k < 3; ++k) out.light[k] = mixed(a.light[k], b.light[k]);
    out.size = mixed(a.size, b.size), out.less = mixed(a.less, b.less);
    const scene::Along::Place at = way_->at(time);
    out.at = column(at, 3);
    if (a.kind == light::kDirectional || a.kind == light::kSun) out.at = unit(out.at);
    if (a.kind == light::kRectangle) out.x = column(at, 0), out.y = column(at, 1);
    if (a.kind == light::kSphere && (a.flags & light::kCone)) {
      for (std::size_t k = 0; k < 3; ++k) out.x[k] = float(a.x[k] + (double(b.x[k]) - a.x[k]) * *share);
      out.x = unit(out.x), out.y = {mixed(a.y[0], b.y[0]), mixed(a.y[1], b.y[1]), 0};
    }
    return out;
  }

 private:
  static light::Vec3 column(const scene::Along::Place& m, std::size_t k) { return {float(m[4 * k]), float(m[4 * k + 1]), float(m[4 * k + 2])}; }
  static light::Vec3 unit(light::Vec3 v) {
    const float length = std::hypot(v[0], v[1], v[2]);
    for (float& x : v) x /= length;
    return v;
  }
  // Where it stands or, of a sun, where it shines from; with a rectangle's two sides and the way it faces.
  static scene::Along::Place place(const light::LampRecord& l) {
    if (l.kind != light::kRectangle) return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, l.at[0], l.at[1], l.at[2], 1};
    std::array<double, 3> n{double(l.x[1]) * l.y[2] - double(l.x[2]) * l.y[1], double(l.x[2]) * l.y[0] - double(l.x[0]) * l.y[2], double(l.x[0]) * l.y[1] - double(l.x[1]) * l.y[0]};
    const double length = std::hypot(n[0], n[1], n[2]);
    for (double& x : n) x = length > 0 ? x / length : 0;
    return {l.x[0], l.x[1], l.x[2], 0, l.y[0], l.y[1], l.y[2], 0, n[0], n[1], n[2], 0, l.at[0], l.at[1], l.at[2], 1};
  }
  std::vector<light::LampRecord> steps_;
  std::optional<scene::Along> way_;
};

void put(const CpuContext& c, const materials::Asked* asked) {
  if (asked) asked->put(c, room_of(c.width, c.height), c.nodes[0]->params[kStep].u);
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
  f.cell = float(c.height) / 6;

  const auto steps = steps_of(d);
  const U all = U(scene::scene3_steps(d));
  const auto casting = view3d::casting_lamps(s);
  std::vector<std::byte> one(view3d::lit_step::bytes(view));
  std::vector<view3d::SurfaceCamera> cameras;
  std::vector<std::vector<light::LampRecord>> lamps(f.lamps);  // each at every step
  for (std::size_t k = 0; k < steps.size(); ++k) {
    view3d::lit_step::put(view, steps[k], std::min(steps[k], view.view3d.steps3d - 1), c.width, one.data());
    cameras.emplace_back();
    std::memcpy(&cameras.back(), one.data(), sizeof(view3d::SurfaceCamera));
    for (U l = 0; l < f.lamps; ++l) {
      light::LampRecord& lamp = lamps[l].emplace_back();
      std::memcpy(&lamp, one.data() + sizeof(view3d::SurfaceCamera) + l * sizeof lamp, sizeof lamp);
      if (std::ranges::contains(casting, l)) lamp.flags |= kLampCasts;
    }
  }
  const double exposure = 1 / (1.2 * std::exp2(double(d.view->exposure_ev100)));
  f.sets = sets_of(n), f.handles = U(n.inputs[Rows].size());
  f.steps = U(steps.size()) * f.sets;  // each has as many of the samples, however many of the moments show it
  const id_step::Later later = id_step::later(view);
  f.still = shape_steps(view).empty() ? ~0u : later.still;
  // Between the steps, where they are too few.
  const bool finer = f.sets > 1;
  const auto& eyes = d.view->steps;
  std::optional<scene::EyeAlong> eye_way;
  if (finer && eyes.size() > 1) eye_way.emplace(eyes);
  std::vector<LampWay> lamp_ways;
  if (finer)
    for (auto& l : lamps) lamp_ways.emplace_back(std::move(l));
  std::vector<Moment> moments(f.steps);
  for (U number = 0; number < f.steps; ++number) {
    const U k = number / f.sets, step = steps[k];
    Moment& moment = moments[number];
    U m = 0, set = 0;
    if (finer) m = number % rays::kMoments, set = number / rays::kMoments;
    else
      while (rays::moment_step(m, all) != step) ++m;
    const double time = rays::moment_time(m, set, f.sets);
    for (U l = 0; l < f.lamps; ++l) {
      const light::LampRecord lamp = finer ? lamp_ways[l].at(time) : lamps[l][k];
      std::memcpy(to + at.lamps + (std::size_t(number) * f.lamps + l) * sizeof lamp, &lamp, sizeof lamp);
    }
    scene::CameraStep eye = eyes[std::min<std::size_t>(step, eyes.size() - 1)];
    moment.camera = cameras[k];
    if (eye_way) eye = eye_way->at(time), moment.camera = view3d::surface_camera(eye, view.width, view.height, (c.width - view.width) / 2);
    moment.lamps = U((at.lamps + std::size_t(number) * f.lamps * sizeof(light::LampRecord)) / 4), moment.bit = 1u << m, moment.set = set;
    moment.later = later.first + k * later.each - later.still;
    moment.sends = s.sends;
    const auto& sky = s.sky.at(step);
    const std::array<std::array<float, 3>, 3> matte{sky.overhead, sky.horizon, sky.ground};
    for (std::size_t i = 0; i < 3; ++i)
      for (std::size_t c = 0; c < 3; ++c) {
        const float light = float(matte[i][c] * exposure);
        (i == 0 ? moment.overhead : i == 1 ? moment.horizon : moment.ground)[c] = light;
        moment.mirrored[i][c] = sky.apart != 0 ? float(sky.mirrored[i][c] * exposure) : light;
      }
    const double unit = view3d::unit_ahead(eye);
    moment.near = float(eye.near * unit), moment.far = float(eye.far * unit);
  }
  const auto table = light::lobe_table();
  std::memcpy(to + at.lobes, table.data(), table.size_bytes());
  f.lobes = U(at.lobes / 4);
  if (at.takes) taken_by(s).put(&view, steps[steps.size() / 2], to, at.takes), f.takes = U(at.takes / 4);
  if (const auto reach = reach_of(s); !reach.empty()) std::memcpy(to + at.reach, reach.data(), reach.size() * sizeof(U)), f.reach = U(at.reach / 4);
  // What a structure is of doesn't differ from one set to another.
  if (const auto& opaque = regions::FrameContext::from(c.frame).producers.rays->scenes; at.casting && !n.inputs[Casters].empty()) {
    const std::vector<U> casting = casting_of(*opaque.at(1), s.draw_count);
    std::memcpy(to + at.casting, casting.data(), casting.size() * sizeof(U)), f.casting = U(at.casting / 4);
  }
  if (at.says) {
    f.says = U(at.says / 4);
    s.each_draw([&](U i, const scene::Draw3& d) {
      const float says = std::copysign(d.material.throws, keeps_out(d) ? 1.f : -1.f);
      std::memcpy(to + at.says + sizeof says * std::size_t(i), &says, sizeof says);
    });
  }
  f.things = U(at.things / 4);
  const std::vector<U> things = rays::met::things(c.frame, view, *regions::FrameContext::from(c.frame).producers.rays->scenes.at(0));
  std::memcpy(to + at.things, things.data(), things.size() * 4);
  std::memcpy(to, &f, sizeof f), std::memcpy(to + sizeof f, moments.data(), moments.size() * sizeof(Moment));
}

A address_of(const RecordContext& c, const gpu::PassEncoder& e, const SlotRef& at, bool handle = false) {
  const auto it = std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot);
  if (it == c.tmpl.uses.end()) return 0;
  const U use = c.uses[std::size_t(it - c.tmpl.uses.begin())].at(0);
  return handle ? e.handle(use) : e.address(use);
}

// Where shaders are asked the pipelines are those of `traced.paths`, but for the paths' own: without images and with them.
void record(RecordContext& c, const materials::Asked* asked) {
  const Node& n = *c.nodes[0];
  U pass = c.template_index, round = 0, wave = 0;  // the paths' own `wave`, from 0 to kWaves
  if (asked) {
    const U before = n.inputs[Textures].empty() ? 1 : 2, rounds = n.params[kRounds].u;
    if (pass >= Paths && pass < Paths + before) return asked->record_begin(c, pass - Paths);
    if (pass >= Paths + before + rounds * in_round()) {
      pass -= before + rounds * in_round() - 1;
    } else if (pass >= Paths) {
      const U at = pass - Paths - before;
      round = at / in_round(), pass = Paths;
      if (const U in = at % in_round()) {
        wave = (in - 1) / kInWave + 1;
        const U turn = (wave - 1) & 1, what = (in - 1) % kInWave;
        if (what == AskedGroups) return asked->record_groups(c, room_of(c.width, c.height), turn, kAskersAcross);
        if (what == Answers) return asked->record_answers(c, room_of(c.width, c.height), turn);
      }
    }
  }
  if (pass == Clear) return void(c.list.fill(c.pass, 0, kWork, 0));
  const bool images = !view_of(c.frame).view3d.images.empty();
  const auto pipelines = asked ? c.pipelines : view3d::images_step::of_frame(c, images);
  if (pass == WriteAddresses) return id_step::record_addresses(c, pipelines[0], false, false, shape_steps(view_of(c.frame)));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto own = [&](U slot) { return address_of(c, *e, SlotRef::own(slot)); };
  const auto sum = [&](U part) { return address_of(c, *e, SlotRef::output(graph::Port::Main, part)); };
  const auto before = [&](U part) { return address_of(c, *e, SlotRef::input(Before, 0, part)); };
  const bool shown = n.params[kShown].u != 0;
  if (pass == Recall || pass == Learn) {
    const LearnPush p{before(Learned), sum(Learned), sum(Learned) + kCells * kHeard, n.params[kPart].u, 0};
    e->dispatch(pipelines[pass == Recall ? 8 : 9], &p, sizeof p, kCellRows, kCells / kCellRows);
    return e->end();
  }
  if (pass != Paths) {
    const auto& back = background_of(*view_of(c.frame).source->view);
    const SumsPush p{sum(Light), shown ? sum(Shown) : 0, sum(Squares), sum(PlacesOf), sum(StateOf), before(Light), shown ? before(Shown) : 0, before(Squares), before(PlacesOf), before(StateOf), own(More), own(Pieces), own(Work),
                     asked ? kAskedSamples : kSamples, c.width | c.height << 16, n.params[kLook].u | first_samples(c.width, c.height, asked ? kAskedSamples : kSamples) << 8 | (asked ? kAskedPiece << 16 | kInRounds : kPiece << 16),
                     {back[0], back[1], back[2]}};
    const U wide = (c.width + 7) / 8, high = (c.height + 7) / 8;
    gpu::Pipeline* const by = pipelines[3 + (pass < Paths ? pass - Begin : pass - Measure + 2)];
    if (pass == Begin || pass == Measure) e->dispatch(by, &p, sizeof p, wide, high);
    else e->dispatch(by, &p, sizeof p, pass == Round ? (wide * high + 63) / 64 : 1);
    return e->end();
  }
  const auto scene = [&](U port, U set = 0) { return set < n.inputs[port].size() ? address_of(c, *e, SlotRef::input(port, std::int32_t(set)), true) : A(0); };
  const TableRow table = c.table(*e);
  for (std::size_t k = 0; k < n.inputs[Rows].size() && !table.bytes.empty(); ++k) {
    const A at = address_of(c, *e, SlotRef::input(Rows, std::int32_t(k)));
    std::memcpy(table.bytes.data() + k * sizeof at, &at, sizeof at);
  }
  for (U set = 0; set < told_sets(n) && !table.bytes.empty(); ++set)
    for (std::size_t k = 0; k < kAsked3.size(); ++k) {
      const A handle = scene(kAsked3[k], set);
      std::memcpy(table.bytes.data() + (n.inputs[Rows].size() + set * kAsked3.size() + k) * sizeof handle, &handle, sizeof handle);
    }
  AskingPush p{{own(Values), own(Addresses), sum(Light), sum(Shown), sum(Squares), own(More) + places_of(c.width, c.height) * kInPieces, own(Pieces), own(Work), scene(Seen), scene(Casters), scene(Veils), table.address, sum(Learned), before(Learned) ? before(Learned) + kCells * kHeard : 0, round, wave ? kResumes : 0}, 0};
  const auto work = std::ranges::find(c.tmpl.uses, SlotRef::own(Work), &UseTemplate::slot);
  if (asked) {
    p.wave |= wave == kWaves ? kAsksNoMore : wave & kTurn, p.asks = own(kAsked + materials::Asked::Work);
    gpu::Pipeline* const by = pipelines[images ? 2 : 1];
    if (!wave) {
      e->dispatchIndirect(by, &p, sizeof p, c.uses[std::size_t(work - c.tmpl.uses.begin())].at(0), 16 * (1 + round));
    } else {
      const auto groups = std::ranges::find(c.tmpl.uses, SlotRef::own(kAsked + materials::Asked::Groups), &UseTemplate::slot);
      e->dispatchIndirect(by, &p, sizeof p, c.uses[std::size_t(groups - c.tmpl.uses.begin())].at(0), asked->over_all(c.frame, room_of(c.width, c.height), c.sizes));
    }
    return e->end();
  }
  // Each place, and each piece of one, is one group's alone, so these run into one another; and the card's others come between them.
  for (; p.dispatch < kDispatches; ++p.dispatch)
    e->dispatchIndirect(pipelines[1 + (n.params[kThrough].hash != ir::Hash{} ? 1 : 0)], &p, sizeof(Push), c.uses[std::size_t(work - c.tmpl.uses.begin())].at(0), 16 * (1 + p.dispatch));
  e->end();
}

Fragment show_plan(std::span<const NodeShape>) {
  constexpr U cs = gpu::kStageCompute;
  Fragment f;
  f.slots = {{"told", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  PassTemplate show{"light.show", gpu::PassKind::Compute}, tell{"light.tell", gpu::PassKind::Compute};
  for (const U part : {Light, Shown, Squares, PlacesOf}) show.uses.push_back({SlotRef::input(0, 0, part), Read, cs});
  for (U part = 0; part < 4; ++part) show.uses.push_back({SlotRef::output(graph::Port::Main, part), Write, cs});
  show.uses.back().access = ReadWrite;  // whose first words are cleared
  tell.uses = {{SlotRef::input(0, 0, StateOf), Read, cs}, {SlotRef::own(0), Write, cs}};
  f.passes = {{"clear light", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::output(graph::Port::Main, 3), Write, gpu::kStageCopy}}, {}, {}}, std::move(show), std::move(tell)};
  f.judged = {{graph::kToldPoint, {0}}};
  return f;
}
void record_show(RecordContext& c) {
  if (c.template_index == 0) return void(c.list.fill(c.pass, 0, light_words(c.width, c.height) * 4, 0));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const Node& n = *c.nodes[0];
  const auto in = [&](U part) { return address_of(c, *e, SlotRef::input(0, 0, part)); };
  const auto out = [&](U part, bool handle = true) { return address_of(c, *e, SlotRef::output(graph::Port::Main, part), handle); };
  ShowPush p{in(Light), n.params[1].u ? in(Shown) : 0, in(Squares), in(PlacesOf), out(3, false), in(StateOf), address_of(c, *e, SlotRef::own(0)), out(0), out(1), out(2), c.width, c.height, {}, n.params[3].u};
  std::memcpy(p.background, n.params[0].f.data(), 3 * sizeof(float));
  if (c.template_index == 1) e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  else e->dispatch(c.pipelines[1], &p, sizeof p, U((told_bytes(n.params[2].u) / 4 + 63) / 64));
  e->end();
}

}  // namespace

U rounds(U width, U height) { return U((most_groups(width, height) + kRoundOf - 1) / kRoundOf); }
U at_once(U width, U height, A limit) {
  const A sum = A(width) * height * (kLights + kQuarters + kSquare) + places_of(width, height) * kPlace + kLearned;
  return U(std::clamp<A>(limit / 4 * 3 / sum, 1, 3) - 1);  // the rest is for the scene's structures; two keep the card busy: a part is long
}
A told_bytes(U sums) { return sizeof(State) + sizeof(State::After) * A(sums); }
U most_sums(U width, U height, U samples, bool asked) {
  const U doublings = std::bit_width(samples), each = asked ? kAskedSamples : kSamples;  // no place gets more at once than it had
  return U(std::min<A>((A(width) * height * samples + each - 1) / each + doublings, 1 << 14));
}

std::vector<U> held(const scene::FrameDescription& d) {
  std::vector<U> out;
  for (const auto& p : d.scene3->runs)
    for (const scene::Draw3& w : p.run->draws)
      if (!p.run->display && std::ranges::any_of(std::span(w.material.base_color).first(3), [](float k) { return k > 1; })) out.push_back(w.entity);
  return out;
}


// What the shader that follows the paths (traced.slang, met.slang) doesn't look at. A kind of thing, or a word of a thing's look, that is
// new in the scene's description comes here or into the shader: tests/refusal_test.cpp has them all.
std::string refusal(const scene::FrameDescription& d) {
  const scene::Scene3& s = *d.scene3;
  const auto some = [&](auto&& of) { return std::ranges::any_of(s.runs, [&](const auto& p) { return std::ranges::any_of(p.run->draws, of); }); };
  std::vector<const char*> what;
  const auto has = [&](bool is, const char* name) { if (is) what.push_back(name); };
  has(!s.fill.dark(), "a fill light (it has to be described with all the light)");
  has(!s.cards.empty(), "drawings or text on cards in the world");
  has(!s.densities.empty(), "light or mist in the air");
  has(!s.lines.empty(), "lines or points in space");
  has(!d.world.empty(), "layers in the world");
  has(s.picture.has_value(), "a sky that is a picture");
  has(scene::shows_views(s), "a view that a surface shows");  // its picture is made in the frame, and the sums read the package's alone
  has(s.lamps.size() > ir::kMostLampBits && std::ranges::any_of(s.lamps, [](const scene::Lamp& l) { return !l.stands_in.empty(); }), "a lamp that stands in a thing beside more than 64 lamps");
  if (const char* why = materials::Asked::refusal(s)) what.push_back(why);
  has(some([](const scene::Draw3& w) { return w.layers != nullptr; }), "a coat, a sheen or a gloss drawn out one way on a surface");
  has(some([](const scene::Draw3& w) { return w.lines.has_value(); }), "lines on a surface");
  has(some([](const scene::Draw3& w) { return w.copied && w.copied->own[4] != eval::kNone; }), "copies that have an opacity of their own");
  has(some([](const scene::Draw3& w) { return w.vertex_colors && w.translucent; }), "a see-through surface with a colour at each corner");  // whose opacity no ray asks
  has(scene::cutters_slide(d), "a cut that moves through a thing while the shutter is open");  // rays know of one place of it
  has(d.overlay.size() > 1 && steps_of(d).size() > 1, "drawings that move over 3D that moves, while the shutter is open");  // one view stands under all of the overlay's steps
  if (what.empty()) return "";
  std::string all = "ALL_LIGHT_UNSUPPORTED: all the light isn't followed yet in a frame with ";
  for (std::size_t k = 0; k < what.size(); ++k) all += (k == 0 ? "" : k + 1 < what.size() ? ", " : " and ") + std::string(what[k]);
  return all;
}

Things Things::of(const std::shared_ptr<const scene::FrameDescription>& d, const std::function<std::size_t(const ir::Hash&)>& mesh_bytes, Fineness fine) {
  Things out;
  const U steps = U(scene::scene3_steps(*d));
  if (steps != rays::kMoments || fine.sets <= 1) fine = {};
  // How many moments of a set bring a thing no farther than a pixel from one to the next; and none is one for two of the frame's steps, at which a thing may come or go.
  std::vector<std::uint8_t> told;
  constexpr double kAll = rays::kMoments;
  for (const float pixels : fine.each) told.push_back(std::uint8_t(std::bit_ceil(U(std::ceil(std::clamp(double(pixels) * kAll / fine.sets, std::max(kAll / fine.sets, 1.), kAll))))));
  const bool casts = shadows::casts(*d) || past_things(*d->scene3);
  for (U set = 0; set < fine.sets; ++set) {
    rays::Casters::Choice choice;
    choice.bytes = mesh_bytes, choice.sets = fine.sets, choice.set = set, choice.told = told;
    rays::Scenes casters;
    if (casts) casters = rays::Scenes::of(d, steps, choice);
    choice.seen = true;
    auto seen = rays::Casters::of(d, steps, rays::kMoments, choice);
    if (!seen) return {};
    out.seen.push_back(std::move(seen)), out.casters.push_back(std::move(casters));
    if (set > 0 || fine.sets == 1) continue;
    std::uint64_t all = 0;
    for (const auto& c : out.all()) all += c->instances;
    if (all * fine.sets > kMostInstances) {  // with fewer sets a thing may have more places in each, so what fits isn't known before
      fine.sets /= 2;
      return of(d, mesh_bytes, std::move(fine));
    }
  }
  return out;
}
std::shared_ptr<const Shutters::Of> Shutters::find(const ir::Hash& description, std::array<U, 2> size) const {
  const std::lock_guard l(mutex_);
  const auto it = std::ranges::find_if(kept_, [&](const Kept& k) { return k.description == description && k.size == size; });
  return it == kept_.end() ? nullptr : it->of;
}
std::shared_ptr<const Shutters::Of> Shutters::keep(const ir::Hash& description, std::array<U, 2> size, Of of) {
  auto kept = std::make_shared<const Of>(std::move(of));
  const std::lock_guard l(mutex_);
  if (kept_.size() == 3) kept_.erase(kept_.begin());  // those of a frame that ends and of the next one, and of one that somebody looks at meanwhile
  kept_.push_back({description, size, kept});
  return kept;
}
std::vector<std::shared_ptr<const rays::Casters>> Things::all() const {
  std::vector<std::shared_ptr<const rays::Casters>> out;
  for (std::size_t set = 0; set < seen.size(); ++set) {
    out.push_back(seen[set]);
    for (auto& c : casters[set].all()) out.push_back(std::move(c));
  }
  return out;
}

NodeRef add_view(GraphBuilder& b, const scene::FrameDescription& d, const Things& things, const std::vector<Input>& formulas, const std::vector<Input>& textures, std::array<U, 2> size, std::string_view view_transform, U sums) {
  if (things.seen.empty()) throw std::invalid_argument("ALL_LIGHT_UNSUPPORTED: a frame whose 3D shows no surface");
  std::vector<Input> seen, casters, veils;
  for (U set = 0; set < things.sets(); ++set) {
    const rays::Scenes& of = things.casters[set];
    for (const auto& [c, to] : {std::pair{&things.seen[set], &seen}, {&of.opaque, &casters}, {&of.translucent, &veils}})
      if (*c) to->push_back(Input::of(rays::add_scene(b, **c)));
  }
  const U steps = U(scene::scene3_steps(d));
  const bool shown = shows_some(*d.scene3);
  const ir::Hash through = taken_by(*d.scene3).hash;
  const std::vector<Input> rows = rays::met::add_looks(b, *d.scene3);
  schema::Look look = schema::Look::Film;
  for (const ir::Look& l : ir::kLooks)
    if (l.view_transform == ir::shown_by(view_transform, d.view->look)) look = l.id;
  std::vector<Input> before;
  sums = std::max(sums, 1u);
  const bool asks = !scene::material_calls(*d.scene3).empty();
  for (U part = 0; part < sums; ++part) {
    Params params{Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(steps / 2), Value::of(through), Value::boolean(shown), Value::u32(U(look)), Value::u32(part)};
    std::vector<std::vector<Input>> inputs{formulas, seen, casters, veils, rows, before};
    if (asks) params.push_back(Value::u32(rounds(size[0], size[1]))), inputs.push_back(textures);
    before = {Input::of(b.add(asks ? kLightSumMaterials : kLightSum, std::move(params), std::move(inputs)))};
  }
  return b.add(kView, {Value::f32s(background_of(*d.view)), Value::boolean(shown), Value::u32(sums), Value::u32(U(look))}, {before});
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
  Form form{kSumForm, {bytes("light", kLights), bytes("shown", kQuarters), bytes("squares", kSquare), bytes("places", 4), bytes("state", 4), bytes("learned", 4)}, ""};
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
  NodeKind asked = sum;
  asked.id = kLightSumMaterials;
  asked.params.push_back(param("rounds", ParamType::U32)), asked.params.back().shape = true;
  PortDecl textures;
  textures.name = "textures", textures.structure = Structure::PerPixel, textures.list = true;
  asked.inputs.push_back(std::move(textures));
  require(r.add_kind(std::move(sum), &error));
  require(r.add_kind(std::move(asked), &error));
  NodeKind show;
  show.id = kView, show.stage = Stage::Scene, show.conversion = view->conversion;
  PortDecl of;
  of.name = "sum";
  of.list = true;
  show.inputs = {of};
  show.params = {param("background", ParamType::F32, 3), param("shown", ParamType::Bool), param("sums", ParamType::U32), param("look", ParamType::U32)};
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
    x.modules = {addresses.module, shaders::traced(), shaders::traced_glass(), shaders::traced_sums(), shaders::traced_learn()};
    x.pipelines = {addresses};
    for (const U glass : {1u, 2u}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[glass], "csPaths", glass == 2 ? "traced.paths.glass" : "traced.paths"});
    for (const char* entry : {"csBegin", "csGroups", "csMeasure", "csRound", "csLevel"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], entry, std::string("traced.") + entry});
    for (const char* entry : {"csRecall", "csLearn"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[4], entry, std::string("traced.") + entry});
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{shaders::traced(), shaders::traced_images()}, {shaders::traced_glass(), shaders::traced_glass_images()}};
    view3d::images_step::with_images(x, pairs);
    x.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, nullptr); };
    x.outputs = outputs, x.sizes = [](const SizeContext& c) { return sizes(c, nullptr); }, x.cpu = [](const CpuContext& c) { put(c, nullptr); }, x.record = [](RecordContext& c) { record(c, nullptr); };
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
  static constexpr auto stored = [](const SizeContext& c) { return (light_records(c.width, c.height) + A(c.width) * c.height) * 64; };
  x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, 0, 0, stored(c)}}; };
  x.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {told_bytes(c.nodes[0]->params[2].u)};
    if (c.slot_bytes_limit && stored(c) > c.slot_bytes_limit) s.error = "all the light: a stored view exceeds the contiguous byte limit";
    return s;
  };
  x.judge = [](std::uint32_t, std::span<const std::span<const std::byte>>) { return Judgement{}; };
  x.record = record_show;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kView, gpu::DeviceClass::VulkanCore, {"traced.show"}, &error));
}

void add_materials(Registry& r, const std::shared_ptr<const package::Package>& package) {
  const Implementation* plain = r.kind(kLightSumMaterials) ? r.implementation(kLightSum, "traced.paths") : nullptr;
  if (!plain || !package || std::ranges::none_of(package->shaders(), [](const auto& s) { return s.point == schema::ShaderPoint::SurfaceMaterial || s.point == schema::ShaderPoint::Matter; })) return;
  constexpr gpu::DeviceClass cls = gpu::DeviceClass::VulkanCore;
  Implementation i;
  i.kind = kLightSumMaterials, i.id = "traced.paths", i.classes = plain->classes, i.needs = plain->needs, i.forms = plain->forms;
  std::vector<std::string> texels;
  for (int f = int(schema::TexelFormat::MIN); f <= int(schema::TexelFormat::MAX); ++f) texels.push_back(std::string(graph::package_texel_kind(schema::TexelFormat(f))) + ".v1");
  i.forms.inputs.push_back(texels);
  auto& x = i.exec;
  const auto addresses = id_step::addresses_pipeline();
  x.modules = {addresses.module, shaders::traced_asks(), shaders::traced_asks_images(), shaders::traced_sums(), shaders::traced_learn()};
  x.pipelines = {addresses, gpu::ComputePipelineDesc{x.modules[1], "csPaths", "traced.paths.asks"}, gpu::ComputePipelineDesc{x.modules[2], "csPaths", "traced.paths.asks.images"}};
  for (const char* entry : {"csBegin", "csGroups", "csMeasure", "csRound", "csLevel"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], entry, std::string("traced.") + entry});
  for (const char* entry : {"csRecall", "csLearn"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[4], entry, std::string("traced.") + entry});
  const auto asked = std::make_shared<const materials::Asked>(package, x, cls, kAsked, Textures);
  x.plan = [asked](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, asked.get()); };
  x.outputs = outputs;
  x.sizes = [asked](const SizeContext& c) { return sizes(c, asked.get()); };
  x.fits = [asked](const FitContext& c) { return asked->fits(c, room_of(c.width, c.height)); };
  x.cpu = [asked](const CpuContext& c) { put(c, asked.get()); };
  x.record = [asked](RecordContext& c) { record(c, asked.get()); };
  std::string error;
  if (!r.add_implementation(std::move(i), &error) || !r.prefer(kLightSumMaterials, cls, {"traced.paths"}, &error)) throw std::logic_error("traced::add_materials: " + error);
}

}  // namespace palladion::render::traced
