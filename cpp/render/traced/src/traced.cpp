#include "palladion/render/traced/traced.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <ranges>
#include <stdexcept>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/images_step.h"
#include "frame.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/today.h"
#include "palladion/ir/look.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/light/lamps.h"
#include "palladion/render/materials/asked.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/render/view3d/takes.h"
#include "palladion/scene/cutting.h"
#include "palladion/shaders/pld_traced_shaders.h"

namespace palladion::render::traced {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
namespace id_step = view3d::id_step;

using namespace frame;
enum : U { kShown = kParams, kLook, kPart, kRounds };  // after frame.h's; the last one's kLightSumMaterials' alone
enum : U { Before = kPorts, Textures };
enum : U { More = kSlots, Pieces, Work, kAsked };  // from there on materials::Asked's
enum Part : U { Light, Shown, Squares, PlacesOf, StateOf, Learned };
constexpr U kCells = 1 << 16, kCellRows = 512, kWaysAcross = 8;  // traced_learned.slang's
constexpr A kHeard = 16 * kWaysAcross * kWaysAcross + 12, kCell = 2 * kWaysAcross * (kWaysAcross + 1) + 8, kLearned = kCells * (kHeard + kCell);
constexpr U kDispatches = 4, kBins = 256, kPiece = 32, kPieces = 32768;  // traced_state.slang's
enum Pass : U { WriteAddresses, Clear, Begin, Groups, Recall, Paths, Measure, Round, Level, Learn };
// Where surfaces wear shaders, Paths is so many passes: for each round of the list's places a first wave of paths, and then kWaves times how many asked
// (materials::Asked), what the shaders say, and a further wave.
enum Wave : U { AskedGroups, Answers, Further, kInWave };
constexpr U kWaves = 64;             // even: a round begins with the lists of turn 0, which the last groups of the one before have made empty
constexpr U kRoundOf = 1 << 14, kMostRounds = 64, kWaits = 80, kAskersAcross = 128;  // traced_state.slang's and traced.slang's
constexpr U kAskedPiece = 8;         // samples that one thread follows there: in a room each asks five or ten times
constexpr U kAskedSamples = 8 << 20; // and a node's of all pixels
constexpr U in_round() { return 1 + kInWave * kWaves; }

constexpr A kQuarters = 64, kSquare = 4;  // bytes of a pixel's records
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
  float background[4];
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

bool shows_some(const scene::Scene3& s) {
  return std::ranges::any_of(s.runs, [](const auto& p) { return p.run->display; });
}
Fragment plan(std::span<const NodeShape> nodes, const materials::Asked* asked) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const NodeShape& n = nodes.front();
  Fragment f;
  f.cpu = true;
  f.slots = frame::slots();
  for (const char* own : {"more", "pieces", "work"}) f.slots.push_back({own});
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
  f.passes.push_back(addresses_pass(n));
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
  auto paths = follows("light.paths", n);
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
std::vector<std::vector<A>> outputs(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  const Node& n = *c.nodes[0];
  return {{pixels * kQuarters, n.params[kShown].u ? pixels * kQuarters : kQuarters, pixels * kSquare, places_of(c.width, c.height) * kPlace, told_bytes(n.params[kPart].u + 1), kLearned}};
}
Sizes sizes(const SizeContext& c, const materials::Asked* asked) {
  Sizes s = frame::sizes(c);
  if (!s.error.empty()) return s;
  s.slots.insert(s.slots.end(), {places_of(c.width, c.height) * (kInPieces + kMore) + kPieces * kMore, kPieces * 64 * (kSquare + (c.nodes[0]->params[kShown].u ? 2 : 1) * kQuarters), kWork});
  if (c.dispatch_limit && std::max<A>((std::max(c.width, c.height) + 7) / 8, (places_of(c.width, c.height) + 63) / 64) > c.dispatch_limit) s.error = "all the light: a larger picture than one dispatch covers";
  else if (c.slot_bytes_limit && A(c.width) * c.height * kQuarters > c.slot_bytes_limit) s.error = "all the light: a slot exceeds the contiguous byte limit";
  else if (asked && c.nodes[0]->params[kRounds].u != rounds(c.width, c.height)) s.error = "all the light: the graph was made for a picture of another size";
  else if (asked && rounds(c.width, c.height) > kMostRounds) s.error = "all the light: a larger picture than the rounds cover in which shaders are asked";
  else if (asked) asked->sizes(c, room_of(c.width, c.height), s);
  return s;
}

void put(const CpuContext& c, const materials::Asked* asked) {
  if (asked) asked->put(c, room_of(c.width, c.height), c.nodes[0]->params[kStep].u);
  frame::put(c, c.nodes[0]->params[kShown].u != 0);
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
  if (pass == WriteAddresses) return id_step::record_addresses(c, pipelines[0]);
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
  const Reads frame = reads(c, *e);
  AskingPush p{{frame.frame, frame.shaded, sum(Light), sum(Shown), sum(Squares), own(More) + places_of(c.width, c.height) * kInPieces, own(Pieces), own(Work), frame.seen, frame.casters, frame.veils, frame.rows, sum(Learned), before(Learned) ? before(Learned) + kCells * kHeard : 0, round, wave ? kResumes : 0}, 0};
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
  ShowPush p{in(Light), n.params[1].u ? in(Shown) : 0, in(Squares), in(PlacesOf), out(3, false), in(StateOf), address_of(c, *e, SlotRef::own(0)), out(0), out(1), out(2), c.width, c.height, {}};
  std::memcpy(p.background, n.params[0].f.data(), 3 * sizeof(float));
  if (c.template_index == 1) e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  else e->dispatch(c.pipelines[1], &p, sizeof p, U((told_bytes(n.params[2].u) / 4 + 63) / 64));
  e->end();
}

}  // namespace

U rounds(U width, U height) { return U((most_groups(width, height) + kRoundOf - 1) / kRoundOf); }
U at_once(U width, U height, A limit) {
  const A sum = A(width) * height * (2 * kQuarters + kSquare) + places_of(width, height) * kPlace + kLearned;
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
  has(s.picture && s.picture->seen, "a sky that is a picture and is seen");
  has(scene::shows_views(s), "a view that a surface shows");  // its picture is made in the frame, and the sums read the package's alone
  has(s.lamps.size() > ir::kMostLampBits && std::ranges::any_of(s.lamps, [](const scene::Lamp& l) { return !l.stands_in.empty(); }), "a lamp that stands in a thing beside more than 64 lamps");
  if (const char* why = materials::Asked::refusal(s)) what.push_back(why);
  has(some([](const scene::Draw3& w) { return w.layers != nullptr; }), "a coat, a sheen or a gloss drawn out one way on a surface");
  has(some([](const scene::Draw3& w) { return w.lines.has_value(); }), "lines on a surface");
  has(some([](const scene::Draw3& w) { return w.clear.has_value(); }), "a clear solid");
  has(some([](const scene::Draw3& w) { return (w.kind == scene::Draw3::Kind::Kernel && exprnodes::leaf_steps(w.kernel) > 1) || (w.kind == scene::Draw3::Kind::Shape && shapes::steps_of(*w.shape) > 1); }), "a surface that changes its shape while the shutter is open");
  has(some([](const scene::Draw3& w) { return w.vertex_colors && w.translucent; }), "a see-through surface with a colour at each corner");  // whose opacity no ray asks
  has(some([](const scene::Draw3& w) { return w.material.throws != 1; }), "a glow that lights other things more or less than it shines");
  has(scene::cutters_slide(d), "a cut that moves through a thing while the shutter is open");  // rays know of one place of it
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

NodeRef add_view(GraphBuilder& b, const scene::FrameDescription& d, const Things& things, const std::vector<Input>& formulas, const std::vector<Input>& textures, std::array<U, 2> size, std::string_view view_transform, U sums) {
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
  const bool asks = !scene::material_calls(*d.scene3).empty();
  for (U part = 0; part < sums; ++part) {
    Params params{Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(steps / 2), Value::of(through), Value::boolean(shown), Value::u32(U(look)), Value::u32(part)};
    std::vector<std::vector<Input>> inputs{formulas, seen, casters, veils, rows, before};
    if (asks) params.push_back(Value::u32(rounds(size[0], size[1]))), inputs.push_back(textures);
    before = {Input::of(b.add(asks ? kLightSumMaterials : kLightSum, std::move(params), std::move(inputs)))};
  }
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
  PortDecl before;
  before.name = "before", before.list = true;
  sum.inputs = frame::ports(*view), sum.inputs.push_back(before);
  sum.params = frame::params(*view);
  sum.params.push_back(param("shown", ParamType::Bool)), sum.params.push_back(param("look", ParamType::U32)), sum.params.push_back(param("part", ParamType::U32));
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
    i.forms = {kSumForm, "", frame::forms()}, i.forms.inputs.push_back({kSumForm});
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
