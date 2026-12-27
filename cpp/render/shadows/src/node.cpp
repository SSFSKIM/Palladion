#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>

#include "frame.h"
#include "palladion/render/kept/kept.h"
#include "palladion/render/rays/parts.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shadows_shaders.h"

namespace palladion::render::shadows {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;

enum : U { kLamps, kThrough, kFirst, kStep, kWhole, kOpacity, kMoves, kSheer, kAnswers, kFrom };  // parameters
constexpr U kLight = view3d::LampSharesLight, kRest = view3d::LampSharesRest;

// shared_rays.slang's.
struct Push {
  A frame, tiles, own, rest, spare, others;
  A part, light, between, width, blocks;
  A glass, scene, k, s, more;
};
static_assert(sizeof(Push) == 128 && sizeof(Push) == shaders::push::shared_rays::g::size && sizeof(Push) <= gpu::kPushBytes);
constexpr A kTileHead = 192, kOwnHead = 96;                     // bytes
constexpr U kOwnCount = 3, kOwnRest = 4, kOwnThrough = 16, kKeeps = 20;  // words of the latter
constexpr A kAlone = 20;  // bytes of a surface that asks for itself: itself, and a turn for each of its lamps

// What a pass uses, by Push's field or the product's component.
enum class Of : U { Values, Tiles, Own, Spare, Between, Width, Blocks, Report, Sizes, K, S, More, Others, Scene, Glass, Light, Rest, KeptAsked, KeptShares, KeptRest };
struct Used {
  Of what;
  gpu::Access access;
  bool sizes = false;  // it holds the dispatch's size too
};
struct Step {
  const char *name, *entry;
  U over;  // pixels a group's side, or by a list: kList + its arguments' words
  std::vector<Used> uses;
  bool glass = false;  // there where something translucent casts, and by the modules that can meet it
  enum { Always, Whole, GoesOn } when = Always;  // whether the view goes on from light that another node has (kept/kept.h)
};
constexpr U kList = 1000, kFewRoom = 32;  // the latter: shared_rays.slang's
using rays::parts::Over;
Over over_of(const Step& s) { return s.over >= kList ? Over::List : s.over == 8 ? Over::Rows : Over::Whole; }
const std::vector<Step>& steps() {
  using enum Of;
  static const std::vector<Step> all = [] {
    const std::vector<Used> seen{{Values, Read}, {K, Read}, {S, Read}, {More, Read}, {Others, Read}, {Scene, Read}};
    const std::vector<Used> keys{{Values, Read}, {K, Read}, {More, Read}, {Others, Read}, {Blocks, Read}};
    const auto with = [](std::vector<Used> a, const std::vector<Used>& b) { return a.insert(a.end(), b.begin(), b.end()), a; };
    const std::vector<Used> asks{{Tiles, Read, true}, {Spare, ReadWrite}, {Width, ReadWrite}, {Blocks, ReadWrite}, {Light, ReadWrite}, {Rest, ReadWrite}};
    const std::vector<Used> few{{Tiles, Read, true}, {Spare, ReadWrite}, {Width, ReadWrite}, {Light, ReadWrite}, {Rest, ReadWrite}};
    const std::vector<Used> own{{Own, Read, true}, {Tiles, ReadWrite}, {Spare, ReadWrite}, {Light, Read}, {Rest, Read}};
    return std::vector<Step>{
        {"clear", "", 0, {{Tiles, Write}}},
        {"clear", "", 0, {{Own, Write}}},
        {"begin", "", 0, {{KeptRest, Read}, {Rest, Write}}, false, Step::GoesOn},
        {"begin", "csBegin", 8, {{Values, Read}, {K, Read}, {More, Read}, {KeptAsked, Read}, {KeptShares, Read}, {Tiles, ReadWrite}, {Own, ReadWrite}, {Light, Write}}, false, Step::GoesOn},
        {"gather", "csGather", 64, {{Values, Read}, {Tiles, ReadWrite}, {Spare, Write}}, false, Step::GoesOn},
        // Of what it writes each thread reads again what it wrote itself, and no more.
        {"first", "csFirst", 8, with(seen, {{Tiles, ReadWrite}, {Own, ReadWrite}, {Spare, Write}, {Width, Write}, {Blocks, Write}, {Light, Write}, {Rest, Write}}), false, Step::Whole},
        {"sizes", "", 0, {{Tiles, Read}, {Sizes, Write}}, false, Step::GoesOn},  // whoever reads its own size there writes nothing there
        {"first", "csFirst", kList + 20, with(seen, {{Sizes, Read, true}, {Tiles, ReadWrite}, {Own, ReadWrite}, {Spare, ReadWrite}, {Width, Write}, {Blocks, Write}, {Light, ReadWrite}, {Rest, ReadWrite}}), false, Step::GoesOn},
        {"few", "csFew", kList + 28, with(seen, few), false, Step::GoesOn},
        {"few_through", "csFew", kList + 28, with(seen, few), true, Step::GoesOn},
        {"few_known", "csFewKnown", kList + 24, {{Values, Read}, {Tiles, Read, true}, {Spare, Read}, {Blocks, ReadWrite}}, false, Step::GoesOn},
        {"through", "csThrough", kList + 16, with(seen, asks), true},
        {"need", "csNeed", 64, {{Values, Read}, {Blocks, Read}, {Tiles, ReadWrite}}},
        {"rest", "csRest", kList, with(seen, asks)},
        {"rest_through", "csRest", kList + 12, with(seen, asks), true},
        {"edges", "csEdges", 64, {{Values, Read}, {Blocks, Read}, {Tiles, ReadWrite}}},
        {"across", "csAcross", kList + 8, with(keys, {{Tiles, Read, true}, {Spare, ReadWrite}, {Width, Read}, {Between, Write}, {Light, Read}, {Rest, Read}})},
        {"down", "csDown", kList + 4, with(keys, {{S, Read}, {Tiles, Read, true}, {Own, ReadWrite}, {Spare, ReadWrite}, {Between, Read}, {Light, ReadWrite}, {Rest, ReadWrite}})},
        {"own", "csOwn", kList, with(seen, own)},
        {"own_through", "csOwn", kList + kOwnThrough, with(seen, own), true},
        {"keep", "csKeep", kList + kKeeps, {{Values, Read}, {K, Read}, {More, Read}, {Own, Read, true}, {Spare, Read}, {Light, Write}, {Rest, Write}}}};
  }();
  return all;
}
// Those of a node, and which place in steps() each has.
bool sheer(const NodeShape& n) { return n.param("sheer")->u != 0; }
constexpr U kScenes = 1, kCopies = 2, kKept = 3;  // ports; the first is empty where nothing is in the way of the lamps, the second where no copy moves
bool goes_on(const auto& n) { return n.inputs.size() > kKept && !n.inputs[kKept].empty(); }
std::vector<U> steps_of(bool glass, bool goes) {
  std::vector<U> out;
  for (U k = 0; k < steps().size(); ++k)
    if ((glass || !steps()[k].glass) && steps()[k].when != (goes ? Step::Whole : Step::GoesOn)) out.push_back(k);
  return out;
}
std::string name_of(bool goes, const char* pass) { return std::string(goes ? "shadows.on." : "shadows.") + pass; }

// The kernels, each once: by its module, of variants(), and its entry.
struct Made { U module; std::string_view entry; bool operator==(const Made&) const = default; };
// Of a step that can meet glass, where all of that is clear (behind() below): the rays that ask what is opaque need no module that knows glass.
Made of_clear(U moves, std::string_view entry) {
  if (entry == "csFew") return {moves + 1, "csFewClear"};
  if (entry == "csThrough") return {moves + 1, "csClear"};
  return {moves, entry == "csRest" ? "csRestBehind" : "csOwnBehind"};
}
const std::vector<Made>& made() {
  static const std::vector<Made> all = [] {
    std::vector<Made> out;
    const auto add = [&](Made m) { if (std::ranges::find(out, m) == out.end()) out.push_back(m); };
    for (const U moves : {0u, 2u})
      for (const Step& s : steps()) {
        if (!*s.entry) continue;
        add({moves + s.glass, s.entry});
        if (s.glass) add(of_clear(moves, s.entry));
      }
    return out;
  }();
  return all;
}

std::vector<SlotTemplate> slots() {
  const auto texture = [](const char* name, gpu::Format format) {
    SlotTemplate s{name, gpu::SlotKind::Texture};
    s.format = format, s.usage = gpu::kTexSampled | gpu::kTexStorage;
    return s;
  };
  return {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles"}, {"own"}, {"spare"}, texture("between", gpu::Format::RG32Uint),
          texture("width", gpu::Format::R32Uint), texture("blocks", gpu::Format::RGBA32Uint),
          {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
}
SlotRef slot(Of what) {
  switch (what) {
    case Of::K: return SlotRef::input(0, 0, view3d::SurfacesK);
    case Of::S: return SlotRef::input(0, 0, view3d::SurfacesS);
    case Of::More: return SlotRef::input(0, 0, view3d::SurfacesMore);
    case Of::Others: return SlotRef::input(0, 0, view3d::SurfacesRest);
    case Of::Scene: return SlotRef::input(1, 0);
    case Of::Glass: return SlotRef::input(1, 1);
    case Of::Light: return SlotRef::output(Port::Main, kLight);
    case Of::Rest: return SlotRef::output(Port::Main, kRest);
    case Of::KeptAsked: return SlotRef::input(kKept, 0, kept::KeptAsked);
    case Of::KeptShares: return SlotRef::input(kKept, 0, kept::KeptShares);
    case Of::KeptRest: return SlotRef::input(kKept, 0, kept::KeptSharesRest);
    default: return SlotRef::own(U(what));
  }
}

// What a step uses, by Step::uses, of a node with so many scenes.
std::vector<Used> uses_of(const Step& s, std::size_t scenes) {
  std::vector<Used> out = s.uses;
  if (!scenes) std::erase_if(out, [](const Used& u) { return u.what == Of::Scene; });
  return out;
}
const view3d::Copies* copies_of(const Node& n, const void* frame, const view3d::FrameData& view, U port) {
  return n.inputs.at(port).empty() ? nullptr : &view3d::Copies::of_frame(frame, view);
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  const std::size_t scenes = nodes[0].inputs.at(kScenes).size();
  const bool both = scenes == 2, copies = !nodes[0].inputs.at(kCopies).empty();
  Fragment f;
  f.cpu = true;
  f.slots = slots();
  const bool goes = goes_on(nodes[0]);
  if (goes) f.slots.push_back({"sizes"});
  const auto pass = [&](const char* name, gpu::PassKind kind, std::vector<UseTemplate> uses) {
    PassTemplate p;
    p.name = name_of(goes, name), p.kind = kind, p.uses = std::move(uses);
    f.passes.push_back(std::move(p));
  };
  constexpr U copy = gpu::kStageCopy;
  for (const U k : steps_of(sheer(nodes[0]), goes)) {
    const Step& s = steps()[k];
    std::vector<UseTemplate> uses;
    if (!*s.entry) {
      for (const Used& u : s.uses) uses.push_back({slot(u.what), u.access, copy});
      pass(s.name, uses.size() == 1 ? gpu::PassKind::Fill : gpu::PassKind::Copy, std::move(uses));
      continue;
    }
    const bool sized = !rays::parts::held(pc.device_class);  // by its list
    for (const Used& u : uses_of(s, scenes)) uses.push_back({slot(u.what), u.access, gpu::kStageCompute | (u.sizes && sized ? U(gpu::kStageIndirect) : 0u)});
    if (copies && std::ranges::any_of(s.uses, [](const Used& u) { return u.what == Of::Scene; })) uses.push_back({SlotRef::input(kCopies), Read, gpu::kStageCompute});
    if (both && s.glass) uses.push_back({slot(Of::Glass), Read, gpu::kStageCompute});
    pass(s.name, gpu::PassKind::Compute, std::move(uses));
    rays::parts::tell(f.passes.back(), pc.device_class, over_of(s));
  }
  pass("report", gpu::PassKind::Copy, {{slot(Of::Own), Read, copy}, {slot(Of::Report), Write, copy}});
  f.judged = {{"shadows", {U(Of::Report)}}};
  f.capacities = {"own", "rest"};
  return f;
}

// Surfaces that may ask for themselves, and records of the pixels' other surfaces. The first sizes hold what the study's
// scenes came to; a frame that needs more is drawn again.
A own_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return (std::min(4 * pixels, c.learned[0].value_or(view3d::first_room(pixels, 4, 360))) + 63) / 64 * 64;
}
A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(3 * pixels, c.learned[1].value_or(view3d::first_rest(pixels)));
}
Asked asked_of(const scene::Scene3& s, const Node& n) {
  const auto nodes = view3d::share_nodes(s);
  const auto& p = n.params;
  Asked a;
  if (p[kFirst].u / kNodeLamps >= nodes.size()) throw std::invalid_argument("shadows: the frame's lamps are not the node's");
  a.lamps = nodes[p[kFirst].u / kNodeLamps];
  a.step = p[kStep].u, a.whole = p[kWhole].u != 0;
  return a;
}

constexpr float kClear = .8f;     // glass that lets by this much or more is asked apart
constexpr U kGlassRays = 4;       // by a surface that asks for itself
bool clear(const view3d::Takes& t) { return t.at_most(view3d::takes(1 - kClear)); }
bool some_glass(const Node& n) { return n.params[kSheer].u != 0; }
bool some_moves(const Node& n) { return n.params[kMoves].hash != ir::Hash{}; }
bool some_answer(const Node& n) { return n.params[kAnswers].hash != ir::Hash{}; }
// Whether kernels that can meet no glass ask all that is opaque behind it, and one alone what it lets by (csClear). An M2 Pro
// asks that five times as fast, and an L4 half as fast again.
bool behind(const Node& n, const void* frame) {
  return some_glass(n) && clear(taken_by(*regions::FrameContext::from(frame).description->scene3));
}
// Whether some of what light goes through moves in the shutter. A surface that asks for itself then asks of that itself too:
// two rays, of a half of the shutter each, say too little of where a pane has been.
bool sheer_moves(const Movers& m, const view3d::Takes& taken) {
  const auto of = [&](U draw) { return draw < taken.words.size() && taken.words[draw] != 0; };
  return m.copies || std::ranges::any_of(m.draws, of) || std::ranges::any_of(m.shapes, of);
}
U variant(const Node& n) { return U(some_glass(n)) + 2 * U(some_moves(n)); }  // of variants()
std::vector<std::shared_ptr<const gpu::ShaderModule>> variants() { return {shaders::shared_rays(), shaders::shared_rays_glass(), shaders::shared_rays_moves(), shaders::shared_rays_glass_moves()}; }
const view3d::FrameData& view_of(const void* frame) {
  const auto* view = regions::FrameContext::from(frame).producers.view.get();
  if (!view) throw std::invalid_argument("shadows: the frame context holds no view");
  return *view;
}
// Of a node with a table of what moves: it may be there though no thing does (add_changes).
Movers movers_of(const Node& n, const scene::FrameDescription& d) {
  Movers m = movers(d, n.params[kStep].u);
  m.any = true;
  return m;
}
// What Frame and all that follows it come to.
A values_room(const Node& n, const void* frame) {
  const auto& d = *regions::FrameContext::from(frame).description;
  const std::vector<U> lamps = asked_of(*d.scene3, n).lamps;
  const bool some = lights_some(*d.scene3, lamps), answer = some_answer(n);
  const std::size_t chunks = view3d::chunk_draws(view_of(frame)).size();
  return sizeof(Frame) + (4 * chunks + 15) / 16 * 16 + (insides(*d.scene3, lamps).empty() ? 0 : insides_bytes(d.scene3->draw_count)) + (some ? (4 * chunks + 15) / 16 * 16 : 0) +
         after_bytes(some_glass(n) ? taken_by(*d.scene3) : view3d::Takes{}, some_moves(n) ? movers_of(n, d) : Movers{}, some_moves(n) ? chunks : 0) +
         (answer ? answers_bytes(chunks) : 0);
}

// Of a view that goes on: where in `tiles` stands who is left to be asked, after seven lists of tiles and one of single places.
A left_at(U width, U height) { return kTileHead + (7 + kFewRoom) * 4 * kept::tiles_of(width, height); }

Sizes sizes(const SizeContext& c, const Rays& rays) {
  Sizes s;
  const A tiles = A((c.width + 7) / 8) * ((c.height + 7) / 8), own = own_room(c), rest = rest_room(c);
  // After what it holds of the pixels' other surfaces, of every surface what glass lets by (shared_rays.slang, letsAt).
  const A lets = behind(*c.nodes[0], c.frame) ? 4 * (A(c.width) * c.height + rest) : 0;
  const bool goes = goes_on(*c.nodes[0]);
  s.slots = {values_room(*c.nodes[0], c.frame), goes ? left_at(c.width, c.height) + kept::asked_bytes(c.width, c.height, kept::kBitsOfLamps) : kTileHead + 5 * 4 * tiles, kOwnHead + kAlone * own,
             12 * rest + 4 * own + lets + (goes ? 64 * tiles : 0), 0, 0, 0, kOwnHead};
  if (goes) s.slots.push_back(kTileHead);
  s.extents.resize(s.slots.size());
  {
    using namespace rays::parts;
    const A across = (c.width + 7) / 8, down = (c.height + 7) / 8, lamps = asked_of(*regions::FrameContext::from(c.frame).description->scene3, *c.nodes[0]).lamps.size();
    const A ray = lamps * kRay * (some_glass(*c.nodes[0]) ? 2 : 1);
    const auto say = [&](const char* pass, A many, A each) { count(s, name_of(goes, pass), many, each); };
    say("first", down, across * 64 * (kPixel + rays.shared * ray));
    say("need", 1, tiles * kTile), say("edges", 1, tiles * kTile);
    if (goes) {
      say("begin", down, across * 64 * kPixel), say("gather", 1, tiles * kTile), say("few_known", tiles, kTile);
      for (const char* pass : {"few", "few_through"}) say(pass, tiles * kFewRoom / 64, 64 * (kPixel + rays.shared * ray));
    }
    for (const char* pass : {"rest", "rest_through"}) say(pass, tiles, 64 * (kPixel + (rays.shared - 1) * ray));
    for (const char* pass : {"own", "own_through"}) say(pass, 3 * own / 64, 64 * (kPixel + rays.own * ray / lamps));
    say("keep", own / 64, 64 * kPixel);
    say("through", tiles, 64 * (kPixel + ray));
    say("across", tiles, 64 * kFiltered), say("down", tiles, 64 * kFiltered);
  }
  s.extents[U(Of::Blocks)] = {(c.width + 3) / 4, (c.height + 3) / 4};
  if (c.dispatch_limit && tiles > c.dispatch_limit)
    s.error = "shadows: " + std::to_string(tiles) + " tiles of 8 x 8, past the " + std::to_string(c.dispatch_limit) + " that one dispatch covers here";
  else if (own > UINT32_MAX || rest > UINT32_MAX)
    s.error = "shadows: more surfaces than 32 bits count";
  return s;
}

// `scenes`: how many of rays::Scenes; `own`: the slot of those that ask for themselves, of so many bytes `each`; `record`: bytes of a
// surface in `rest`. What a kind has of its own there lies past values_room.
void upload(const CpuContext& c, const Rays& rays, std::size_t scenes, U own, U copies, U record = 4, A each = 8) {
  const auto& d = *regions::FrameContext::from(c.frame).description;
  const Node& n = *c.nodes[0];
  const Asked a = asked_of(*d.scene3, n);
  Frame f{};
  const auto& views = d.view->steps;
  const auto& view = view_of(c.frame);
  f.camera = view3d::surface_camera(views[std::min<std::size_t>(a.step, views.size() - 1)], view.width, view.height, (c.width - view.width) / 2);
  put_lamps(d, a, f);
  // A veil's light counts by its opacity, and so does what its shadows are off by.
  const float opacity = n.params[kOpacity].f[0];
  f.rays = opacity < .5f ? std::min(rays.shared, 2u) : rays.shared;
  f.own = std::clamp(U(std::ceil(float(rays.own) * opacity)), 4u, rays.own);
  put_points(f);
  if (const char* k = std::getenv("PLD_KNOBS")) f.knobs = U(std::atoi(k));  // TRIAL
  f.solid = scenes == 2 || (scenes && !some_glass(n)), f.sheer = some_glass(n);
  put_glass(regions::FrameContext::from(c.frame).producers.rays.get(), f);
  f.room = U(c.sizes.output_bytes[0][kRest] / record);
  f.list = U((c.sizes.slots[own] - kOwnHead) / each);
  view3d::Takes taken;
  if (some_glass(n)) {
    taken = taken_by(*d.scene3);
    // Clear glass takes little, and what it takes changes slowly over a lamp: a few rays tell it. Asked apart, a sheet that
    // takes most of the light would leave the picture half as far off again (perf/tools/shadows), and gain a tenth.
    if (clear(taken)) f.apart = kGlassRays;
  }
  const Movers m = some_moves(n) ? movers_of(n, d) : Movers{};
  if (some_glass(n) && sheer_moves(m, taken)) f.sheer |= 2;
  A more = some_moves(n) ? put_after(d, &view, a.step, taken, m, view3d::chunk_draws(view), copies_of(n, c.frame, view, copies), f, c.stream[0].data())
                               : put_after(d, &view, a.step, taken, {}, {}, nullptr, f, c.stream[0].data());
  if (const auto in = insides(*d.scene3, a.lamps); !in.empty()) {
    f.insides = U(sizeof f + more), more += insides_bytes(d.scene3->draw_count);
    std::memset(c.stream[0].data() + f.insides, 0, insides_bytes(d.scene3->draw_count));
    put_insides(in, c.stream[0].data() + f.insides);
  }
  if (lights_some(*d.scene3, a.lamps)) {
    const std::vector<U> lights = lights_of(*d.scene3, a.lamps, view3d::chunk_draws(view));
    f.reach = U(sizeof f + more), more += (4 * lights.size() + 15) / 16 * 16;
    std::memcpy(c.stream[0].data() + f.reach, lights.data(), 4 * lights.size());
  }
  if (some_answer(n)) {
    f.answers = U(sizeof f + more);
    more += put_answers(answering(*d.scene3), view3d::chunk_draws(view), c.stream[0].data() + f.answers);
  }
  if (const std::vector<U> starts = view3d::chunk_starts(view, f.camera, a.step); !starts.empty()) {
    f.starts = U(sizeof f + more), more += (4 * starts.size() + 15) / 16 * 16;
    std::memcpy(c.stream[0].data() + f.starts, starts.data(), 4 * starts.size());
  }
  std::memcpy(c.stream[0].data(), &f, sizeof f);
}

void record(RecordContext& c) {
  const Node& n = *c.nodes[0];
  const bool goes = goes_on(n);
  const std::vector<U> mine = steps_of(some_glass(n), goes);
  if (c.template_index == mine.size()) {
    c.list.copy(c.pass, 0, 0, kOwnHead);
    return;
  }
  const Step& s = steps()[mine[c.template_index]];
  const auto bytes_of = [&](U use) { return A(c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes); };
  const U node = n.params[kFirst].u / kNodeLamps;
  if (!*s.entry) {
    const Of what = s.uses[0].what;
    if (what == Of::KeptRest) {
      const A each = 4 * kept::shares_room(bytes_of(0), U(view3d::share_nodes(*regions::FrameContext::from(c.frame).description->scene3).size()));
      if (const A many = std::min(each, bytes_of(1))) c.list.copy(c.pass, node * each, 0, many);
    } else if (s.uses.size() == 2) c.list.copy(c.pass, 0, 0, kTileHead);
    else c.list.fill(c.pass, 0, what == Of::Own ? kOwnHead : kTileHead, 0);
    return;
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  // Where what is translucent isn't clear, one kernel asks all of the single places' rays, and else two.
  if (std::string_view(s.entry) == "csFew" && !s.glass && some_glass(n) && !behind(n, c.frame)) return void(e->end());
  Push p{};
  U sizes = 0;
  const std::vector<Used> used = uses_of(s, n.inputs.at(kScenes).size());
  for (std::size_t u = 0; u < used.size(); ++u) {
    const auto& at = c.uses[u];
    if (used[u].sizes) sizes = at[0];
    switch (used[u].what) {
      case Of::Values: p.frame = e->address(at[0]); break;
      case Of::Tiles: p.tiles = e->address(at[0]); break;
      case Of::Own: p.own = e->address(at[0]); break;
      case Of::Spare: p.spare = e->address(at[0]); break;
      case Of::Between: p.between = e->handle(at[0]); break;
      case Of::Width: p.width = e->handle(at[0]); break;
      case Of::Blocks: p.blocks = e->handle(at[0]); break;
      case Of::Report: case Of::Sizes: break;
      case Of::K: p.k = e->handle(at[0]); break;
      case Of::S: p.s = e->handle(at[0]); break;
      case Of::More: p.more = e->handle(at[0]); break;
      case Of::Others: p.others = e->address(at[0]); break;
      case Of::Scene: p.scene = p.glass = e->handle(at[0]); break;
      case Of::Glass: break;
      case Of::Light: p.light = e->handle(at[0]); break;
      case Of::Rest: p.rest = e->address(at[0]); break;
      case Of::KeptShares: p.spare = e->address(at[0]) + kept::shares_of_node(c.width, c.height, node); break;
      case Of::KeptAsked: p.others = e->address(at[0]) + kept::asked_of_lamps(c.width, c.height, node); break;
      case Of::KeptRest: break;
    }
  }
  std::size_t more = used.size();
  if (more < c.uses.size() && !n.inputs.at(kCopies).empty()) p.between = e->address(c.uses[more++][0]);
  if (more < c.uses.size()) p.glass = e->handle(c.uses[more][0]);
  const auto itself = [&] {
    const auto& d = *regions::FrameContext::from(c.frame).description;
    return std::string_view(s.entry) == "csOwn" && some_moves(n) && sheer_moves(movers_of(n, d), taken_by(*d.scene3));
  };
  const U moves = 2 * some_moves(n);
  const Made kernel = s.glass && behind(n, c.frame) && !itself() ? of_clear(moves, s.entry) : Made{moves + s.glass, s.entry};
  gpu::Pipeline* pipeline = c.pipelines[std::ranges::find(made(), kernel) - made().begin()];
  const A on = goes ? A(2) << 32 : 0;
  p.part = on;
  const Over over = over_of(s);
  if (over != Over::Whole) {
    A& to = p.part;
    auto part = rays::parts::part(c, over);
    if (c.tmpl.cut && std::string_view(s.entry) == "csOwn") {  // where it ends: its threads take their surfaces in turn, as many threads as trace.slang's opensGroup says
      part[0] = U(std::min<A>(64 * c.chunk.end, UINT32_MAX));
      const A few = std::clamp<A>(512, c.chunk.begin, c.chunk.end);
      std::memcpy(&to, part.data(), sizeof to), to |= on;
      e->dispatch(pipeline, &p, sizeof p, U(few - c.chunk.begin + (c.chunk.end - few + 3) / 4));
      e->end();
      return;
    }
    std::memcpy(&to, part.data(), sizeof to), to |= on;
  }
  const U side = over == Over::List ? 8 : s.over;
  rays::parts::dispatch(c, *e, pipeline, &p, sizeof p, over, (c.width + side - 1) / side, (c.height + side - 1) / side, sizes, over == Over::List ? 4 * (s.over - kList) : 0);
  e->end();
}

// The head of the list of those that ask for themselves: how many would have, of both sorts, the most of `rest` any pixel names, and,
// from csFirst, how many of each there was room for. `again`: of a second view, whose list has other counts.
template <bool again>
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  std::array<U, kOwnHead / 4> w{};
  std::memcpy(w.data(), words[0].data(), kOwnHead);
  Judgement j;
  const auto hold = [&](U capacity, U demand, U given) {
    if (demand > given) j.overflowed(capacity, demand);
    else j.needed(capacity, demand);
  };
  hold(0, again ? w[kOwnCount] : w[kKeeps + kOwnCount], w[6]);
  hold(1, w[kOwnRest], w[7]);
  return j;
}

// ---- The second view of a shutter -----------------------------------------------------------------------------------

namespace second {

// from_first.slang's.
struct Push {
  A frame, own, rest, others, was_others, was_rest;
  U after, was_room;
  A light, was_light, k, s, more, was_k, was_more, turn;
  A copies;
};
static_assert(sizeof(Push) == 128 && sizeof(Push) == shaders::push::from_first::gFrom::size && sizeof(Push) <= gpu::kPushBytes);
enum : U { Seen, First, Taken, Scenes, Copied };  // ports
enum : U { Values, Own, Report, Turn };
enum : U { Clear, FromFirst, Ask, Say };  // passes
enum : U { UValues, UOwn, UK, US, UMore, UOthers, ULight, URest, UScene, UWasK = UScene, UWasMore, UWasOthers, UWasLight, UWasRest };

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  const U scenes = U(nodes[0].inputs.at(Scenes).size());
  const bool copies = !nodes[0].inputs.at(Copied).empty();
  Fragment f;
  f.cpu = true;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"own"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}, {"turn"}};
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const auto pass = [&](const char* name, gpu::PassKind kind, std::vector<UseTemplate> uses) {
    PassTemplate p;
    p.name = std::string("shadows.") + name, p.kind = kind, p.uses = std::move(uses);
    f.passes.push_back(std::move(p));
  };
  const auto view = [&](U own, gpu::Access light) {
    return std::vector<UseTemplate>{{SlotRef::own(Values), Read, cs}, {SlotRef::own(Own), ReadWrite, own},
                                    {SlotRef::input(Seen, 0, view3d::SurfacesK), Read, cs}, {SlotRef::input(Seen, 0, view3d::SurfacesS), Read, cs},
                                    {SlotRef::input(Seen, 0, view3d::SurfacesMore), Read, cs}, {SlotRef::input(Seen, 0, view3d::SurfacesRest), Read, cs},
                                    {SlotRef::output(Port::Main, kLight), light, cs}, {SlotRef::output(Port::Main, kRest), light, cs}};
  };
  pass("clear", gpu::PassKind::Fill, {{SlotRef::own(Own), Write, copy}});
  auto uses = view(cs, Write);
  for (const U component : {view3d::SurfacesK, view3d::SurfacesMore, view3d::SurfacesRest}) uses.push_back({SlotRef::input(First, 0, component), Read, cs});
  for (const U component : {kLight, kRest}) uses.push_back({SlotRef::input(Taken, 0, component), Read, cs});
  if (copies) uses.push_back({SlotRef::input(Copied), Read, cs});
  uses.push_back({SlotRef::own(Turn), Write, cs});
  pass("from_first", gpu::PassKind::Compute, std::move(uses));
  uses = view(cs | gpu::kStageIndirect, ReadWrite);
  uses[UOwn].access = Read;
  if (copies) uses.push_back({SlotRef::input(Copied), Read, cs});
  for (U k = 0; k < scenes; ++k) uses.push_back({SlotRef::input(Scenes, std::int32_t(k)), Read, cs});
  uses.push_back({SlotRef::own(Turn), ReadWrite, cs});
  pass("own", gpu::PassKind::Compute, std::move(uses));
  pass("report", gpu::PassKind::Copy, {{SlotRef::own(Own), Read, copy}, {SlotRef::own(Report), Write, copy}});
  f.judged = {{"shadows", {Report}}};
  f.capacities = {"own", "rest"};
  return f;
}

Sizes sizes(const SizeContext& c) {
  const auto& scene = *regions::FrameContext::from(c.frame).description->scene3;
  const Node& n = *c.nodes[0];
  const A more = moved(scene, n.params[kStep].u, n.params[kFrom].u) ? A(48) * scene.draw_count + 4 * view3d::chunk_draws(view_of(c.frame)).size() : 0;
  Sizes s;
  s.slots = {values_room(n, c.frame) + sizeof(Was) + more, kOwnHead + 8 * own_room(c), kOwnHead, kTileHead};
  return s;
}

void record(RecordContext& c) {
  if (c.template_index == Clear) return void(c.list.fill(c.pass, 0, kOwnHead, 0));
  if (c.template_index == Say) return void(c.list.copy(c.pass, 0, 0, kOwnHead));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto address = [&](U use) { return e->address(c.uses[use][0]); };
  const auto handle = [&](U use) { return e->handle(c.uses[use][0]); };
  const Node& n = *c.nodes[0];
  const bool copies = !n.inputs.at(Copied).empty();
  if (c.template_index == FromFirst) {
    Push p{};
    p.frame = address(UValues), p.own = address(UOwn), p.rest = address(URest), p.others = address(UOthers);
    p.was_others = address(UWasOthers), p.was_rest = address(UWasRest);
    p.after = U(values_room(n, c.frame));
    p.was_room = U(c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + UWasRest].slot].bytes / 4);
    p.light = handle(ULight), p.was_light = handle(UWasLight), p.k = handle(UK), p.s = handle(US), p.more = handle(UMore);
    p.was_k = handle(UWasK), p.was_more = handle(UWasMore), p.turn = address(U(c.uses.size() - 1));
    if (copies) p.copies = address(U(c.uses.size()) - 2);
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  } else {
    shadows::Push p{};  // no `spare`: nothing is shared after these rays
    p.frame = address(UValues), p.own = address(UOwn), p.rest = address(URest), p.others = address(UOthers);
    p.light = handle(ULight), p.k = handle(UK), p.s = handle(US), p.more = handle(UMore);
    if (copies) p.between = address(UScene);
    const U scenes = U(n.inputs.at(Scenes).size());
    if (scenes) p.scene = handle(UScene + copies), p.glass = handle(UScene + copies + scenes - 1);
    p.tiles = address(U(c.uses.size() - 1));
    e->dispatchIndirect(c.pipelines[1 + variant(n)], &p, sizeof p, c.uses[UOwn][0], 0);
  }
  e->end();
}

}  // namespace second

// ---- What a share goes through within the shutter ---------------------------------------------------------------------

namespace changes {

// changes.slang's.
struct Push {
  A frame, list, rest, shares, others, copies, first, first_shares, k, s, more, scene, glass;
  U shares_room, moving;
};
constexpr U kRecord = 8;  // bytes of a surface
static_assert(sizeof(Push) == shaders::push::changes::gChanges::size && sizeof(Push) <= gpu::kPushBytes);
struct Moving {
  float low[3], pad0 = 0, high[3], pad1 = 0;
};
enum : U { Seen, Arrives, Scenes, Copied };  // ports
enum : U { Values, List, Report };
enum : U { Clear, Changing, Changes, Say };
enum : U { UValues, UList, UK, US, UMore, UOthers, UFirst, URest, UShares, USharesRest, UScene };

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const auto& in = nodes[0].inputs;
  Fragment f;
  f.cpu = true;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"list"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  const auto pass = [&](const char* name, gpu::PassKind kind, std::vector<UseTemplate> uses) {
    PassTemplate p;
    p.name = std::string("shadows.") + name, p.kind = kind, p.uses = std::move(uses);
    f.passes.push_back(std::move(p));
  };
  pass("clear", gpu::PassKind::Fill, {{SlotRef::own(List), Write, copy}});
  for (const bool first : {true, false}) {
    std::vector<UseTemplate> uses{{SlotRef::own(Values), Read, cs},
                                  {SlotRef::own(List), first ? ReadWrite : Read, first ? cs : cs | gpu::kStageIndirect},
                                  {SlotRef::input(Seen, 0, view3d::SurfacesK), Read, cs}, {SlotRef::input(Seen, 0, view3d::SurfacesS), Read, cs},
                                  {SlotRef::input(Seen, 0, view3d::SurfacesMore), Read, cs}, {SlotRef::input(Seen, 0, view3d::SurfacesRest), Read, cs},
                                  {SlotRef::output(Port::Main, kLight), first ? Write : ReadWrite, cs}, {SlotRef::output(Port::Main, kRest), first ? Write : ReadWrite, cs},
                                  {SlotRef::input(Arrives, 0, kLight), Read, cs}, {SlotRef::input(Arrives, 0, kRest), Read, cs}};
    for (U k = 0; k < in.at(Scenes).size(); ++k) uses.push_back({SlotRef::input(Scenes, std::int32_t(k)), Read, cs});
    if (!in.at(Copied).empty()) uses.push_back({SlotRef::input(Copied), Read, cs});
    pass(first ? "changing" : "changes", gpu::PassKind::Compute, std::move(uses));
  }
  pass("report", gpu::PassKind::Copy, {{SlotRef::own(List), Read, copy}, {SlotRef::own(Report), Write, copy}});
  f.judged = {{"shadows", {Report}}};
  f.capacities = {"own", "rest"};
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  s.slots = {values_room(*c.nodes[0], c.frame) + sizeof(Moving), kOwnHead + 8 * own_room(c), kOwnHead};
  return s;
}

void cpu(const CpuContext& c) {
  upload(c, kRays[0], c.nodes[0]->inputs.at(Scenes).size(), List, Copied, kRecord);
  const A after = values_room(*c.nodes[0], c.frame);
  const regions::Box& box = regions::FrameContext::from(c.frame).producers.rays->moving_box();
  Moving m{};
  std::ranges::copy(box.lo, m.low), std::ranges::copy(box.hi, m.high);
  std::memcpy(c.stream[0].data() + after, &m, sizeof m);
}

void record(RecordContext& c) {
  if (c.template_index == Clear) return void(c.list.fill(c.pass, 0, kOwnHead, 0));
  if (c.template_index == Say) return void(c.list.copy(c.pass, 0, 0, kOwnHead));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto address = [&](U use) { return e->address(c.uses[use][0]); };
  const auto handle = [&](U use) { return e->handle(c.uses[use][0]); };
  const Node& n = *c.nodes[0];
  const U scenes = U(n.inputs.at(Scenes).size());
  Push p{};
  p.frame = address(UValues), p.list = address(UList), p.k = handle(UK), p.s = handle(US), p.more = handle(UMore), p.others = address(UOthers);
  p.first = handle(UFirst), p.rest = address(URest), p.first_shares = handle(UShares), p.shares = address(USharesRest);
  p.shares_room = U(c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + USharesRest].slot].bytes / 4);
  p.moving = U(values_room(n, c.frame));
  if (scenes) p.scene = handle(UScene), p.glass = handle(UScene + scenes - 1);
  if (!n.inputs.at(Copied).empty()) p.copies = address(UScene + scenes);
  const bool first = c.template_index == Changing;
  gpu::Pipeline* pipeline = c.pipelines[2 * U(some_glass(n)) + !first];
  if (first) e->dispatch(pipeline, &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  else e->dispatchIndirect(pipeline, &p, sizeof p, c.uses[UList][0], 0);
  e->end();
}

}  // namespace changes

struct Taken {
  NodeRef surfaces;
  std::span<const NodeRef> shares;
  U step;
};
std::vector<NodeRef> add(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, std::span<const CastScenes> scenes, U step, bool whole,
                         float opacity, const Taken* taken, std::span<const NodeRef> changes_of = {}, std::optional<NodeRef> kept = {}) {
  if (view3d::many_lamps(*d.scene3)) {
    if (kept) throw std::invalid_argument("shadows: many lamps go on from no other's light");
    if (!changes_of.empty()) throw std::invalid_argument("shadows: what many lamps' shares go through within a shutter is not told");
    if (!whole && scene::scene3_steps(d) > kMoments) throw std::invalid_argument("shadows: a shutter of more plain steps than moments that rays tell apart");
    return {add_many(b, d, surfaces, scenes, step, whole, opacity)};
  }
  const auto nodes = view3d::share_nodes(*d.scene3);
  if (!nodes.empty() && !view3d::kManyDrawn && d.scene3->lamps.size() > view3d::kMaxLights)
    throw std::invalid_argument("the scene has " + std::to_string(d.scene3->lamps.size()) + " lamps, and some cast shadows: a Mac draws eight such yet, a Linux GPU 64");
  if (nodes.size() > kMostNodes)
    throw std::invalid_argument("shadows: lamps that cast in " + std::to_string(nodes.size()) + " nodes of " + std::to_string(kNodeLamps) + ", past " + std::to_string(kMostNodes));
  if (scenes.size() != nodes.size()) throw std::invalid_argument("shadows: scenes of " + std::to_string(scenes.size()) + " nodes for " + std::to_string(nodes.size()));
  if (!whole && scene::scene3_steps(d) > kMoments)
    throw std::invalid_argument("shadows: a shutter of " + std::to_string(scene::scene3_steps(d)) + " plain steps, past the " + std::to_string(kMoments) + " moments that rays tell apart");
  Reads reads = reads_of(d, scenes, step, whole);
  const std::vector<Input> copies = copies_of(reads, scenes);
  // The kernels of what goes past read the table of what moves; where lamps alone do it is one of nothing.
  if (!changes_of.empty() && reads.moving == ir::Hash{}) reads.moving = hash_of("lamps", 5);
  ir::Hash answers{};
  if (const std::vector<U> draws = answering(*d.scene3); !draws.empty()) answers = hash_of(draws.data(), draws.size() * sizeof(U));
  if (taken && taken->shares.size() != nodes.size()) throw std::invalid_argument("shadows: a second view of other lamps than the first");
  std::vector<NodeRef> out;
  for (U node = 0; node < nodes.size(); ++node) {
    const std::vector<Input> asked = inputs_of(scenes[node]);
    const ir::Hash through = scenes[node].translucent ? reads.through : ir::Hash{};
    std::vector<Value> params{Value::of(lamps_hash(d, {nodes[node], step, whole})), Value::of(through),
                              Value::u32(node * kNodeLamps), Value::u32(step), Value::boolean(whole), Value::f32(opacity), Value::of(reads.moving), Value::boolean(through != ir::Hash{}),
                              Value::of(answers)};
    if (!changes_of.empty()) {
      out.push_back(b.add(kLampChanges, std::move(params), {{Input::of(surfaces)}, {Input::of(changes_of[node])}, asked, copies}));
      continue;
    }
    if (!taken) {
      out.push_back(b.add(kLampSharesKind, std::move(params), {{Input::of(surfaces)}, asked, copies, kept ? std::vector{Input::of(*kept)} : std::vector<Input>{}}));
      continue;
    }
    // Where each draw was, which the two views' own keys leave out.
    ir::Hash places{};
    if (moved(*d.scene3, step, taken->step)) {
      std::vector<scene::Mat4> at;
      d.scene3->each_draw([&](std::uint32_t, const scene::Draw3& w) {
        for (const U k : {step, taken->step})
          at.push_back(w.model.empty() ? scene::Mat4{} : seen_from(w.model[std::min<std::size_t>(k, w.model.size() - 1)], d.scene3->origin));
      });
      places = hash_of(at.data(), at.size() * sizeof(scene::Mat4));
    }
    params.push_back(Value::u32(taken->step)), params.push_back(Value::of(places));
    out.push_back(b.add(kLampSharesFromFirst, std::move(params), {{Input::of(surfaces)}, {Input::of(taken->surfaces)}, {Input::of(taken->shares[node])}, asked, copies}));
  }
  return out;
}
}  // namespace

std::vector<rays::Scenes> scenes_of(const std::shared_ptr<const scene::FrameDescription>& d, U steps, const rays::Casters::Choice& choice) {
  std::vector<rays::Scenes> out;
  std::vector<std::vector<std::uint8_t>> of;
  for (const auto& lamps : view3d::share_nodes(*d->scene3, view3d::many_lamps(*d->scene3) ? 64 : kNodeLamps)) {
    of.push_back(view3d::share_casters(*d->scene3, lamps));
    if (const auto same = std::ranges::find(of, of.back()); same != of.end() - 1) {
      out.push_back(out[std::size_t(same - of.begin())]);
      continue;
    }
    rays::Casters::Choice mine = choice;
    mine.only = of.back();
    out.push_back(rays::Scenes::of(d, steps, mine));
  }
  return out;
}
CastScenes add_scenes(GraphBuilder& b, const rays::Scenes& casters) {
  CastScenes out;
  if (casters.opaque) out.opaque = rays::add_scene(b, *casters.opaque);
  if (casters.translucent) out.translucent = rays::add_scene(b, *casters.translucent);
  return out;
}
std::vector<NodeRef> add_shares(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, std::span<const CastScenes> scenes, U step, bool whole, float opacity,
                                std::optional<NodeRef> kept) {
  return add(b, d, surfaces, scenes, step, whole, opacity, nullptr, {}, kept);
}
std::vector<NodeRef> add_changes(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, std::span<const NodeRef> shares, std::span<const CastScenes> scenes, U step) {
  if (shares.empty() || !(movers(d, step).any || lamps_move(d)) || answering(*d.scene3).empty()) return {};
  return add(b, d, surfaces, scenes, step, true, 1, nullptr, shares);
}
std::vector<NodeRef> add_shares_from_first(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, U step, NodeRef first,
                                           std::span<const NodeRef> shares, U from, std::span<const CastScenes> scenes, float opacity) {
  const Taken taken{first, shares, from};
  return add(b, d, surfaces, scenes, step, true, opacity, &taken);
}

void register_shadows(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shadows: " + error); };
  NodeKind k;
  k.id = kLampSharesKind;
  if (!r.form(kept::kLightKeptForm)) require(r.add_form(kept::kept_form(), &error));  // register_sky too: whoever comes first
  k.stage = Stage::Data;
  PortDecl surfaces;
  surfaces.name = "surfaces";
  PortDecl scene;
  scene.name = "scenes", scene.structure = Structure::Records, scene.list = true;
  PortDecl copies;
  copies.name = "copies", copies.structure = Structure::Records, copies.list = true;
  PortDecl goes;
  goes.name = "kept", goes.list = true;
  k.inputs = {surfaces, scene, copies, goes};
  const auto param_of = [](NodeKind& of, const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    of.params.push_back(p);
  };
  const auto param = [&](const char* name, ParamType type) { param_of(k, name, type); };
  param("lamps", ParamType::Hash), param("through", ParamType::Hash), param("first", ParamType::U32), param("step", ParamType::U32);
  param("whole", ParamType::Bool), param("opacity", ParamType::F32), param("moves", ParamType::Hash);
  param("sheer", ParamType::Bool), k.params.back().shape = true;
  param("answers", ParamType::Hash);
  k.output = as_port(0);  // as large as the surfaces
  // Its records lie where the surfaces' product has its own, which another making of the same surfaces may order in
  // another way: the two are read together, so this one is not kept for a frame that would make the surfaces again.
  k.reuse = Reuse::Frame;
  NodeKind again = k;
  require(r.add_kind(std::move(k), &error));
  again.id = kLampSharesFromFirst;
  PortDecl was = surfaces, taken;
  was.name = "first", taken.name = "taken";
  again.inputs = {surfaces, was, taken, scene, copies};
  param_of(again, "from", ParamType::U32), param_of(again, "moved", ParamType::Hash);
  require(r.add_kind(std::move(again), &error));

  for (const Rays& asked : kRays) {
    Implementation i;
    i.kind = kLampSharesKind;
    i.id = group_of(asked);
    i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.forms = {kLampSharesForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {rays::kSceneForm}, {view3d::kCopiesForm}, {kept::kLightKeptForm}}};
    auto& x = i.exec;
    x.modules = variants();
    for (const Made& m : made()) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[m.module], std::string(m.entry), "shadows." + std::string(m.entry)});
    x.plan = plan;
    x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rest_room(c) * 4}}; };
    x.cpu = [asked](const CpuContext& c) { upload(c, asked, c.nodes[0]->inputs.at(kScenes).size(), U(Of::Own), kCopies, 4, kAlone); };
    x.sizes = [asked](const SizeContext& c) { return sizes(c, asked); }, x.record = record, x.judge = judge<false>;
    require(r.add_implementation(std::move(i), &error));

    Implementation again;
    again.kind = kLampSharesFromFirst;
    again.id = group_of(asked);
    again.classes = {gpu::DeviceClass::VulkanCore};
    again.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    again.forms = {kLampSharesForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {view3d::kSurfacesForm, view3d::kDrawnForm}, {kLampSharesForm}, {rays::kSceneForm}, {view3d::kCopiesForm}}};
    auto& y = again.exec;
    y.modules = variants();
    y.modules.insert(y.modules.begin(), shaders::from_first());
    y.pipelines = {gpu::ComputePipelineDesc{y.modules[0], "csFromFirst", "shadows.from_first"}};
    for (std::size_t v = 1; v < y.modules.size(); ++v) y.pipelines.push_back(gpu::ComputePipelineDesc{y.modules[v], "csOwnAgain", "shadows.own"});
    y.plan = second::plan;
    y.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rest_room(c) * 4}}; };
    y.cpu = [asked](const CpuContext& c) {
      const Node& n = *c.nodes[0];
      upload(c, asked, n.inputs.at(second::Scenes).size(), second::Own, second::Copied);
      const A after = values_room(n, c.frame);
      const auto& d = *regions::FrameContext::from(c.frame).description;
      const auto& view = view_of(c.frame);
      const U step = n.params[kStep].u, from = n.params[kFrom].u;
      const auto camera = view3d::surface_camera(d.view->steps[std::min<std::size_t>(from, d.view->steps.size() - 1)], view.width, view.height, (c.width - view.width) / 2);
      put_was(camera, *d.scene3, step, from, moved(*d.scene3, step, from) ? view3d::chunk_draws(view) : std::vector<U>{}, copies_of(n, c.frame, view, second::Copied), c.stream[0].data() + after);
    };
    y.sizes = second::sizes, y.record = second::record, y.judge = judge<true>;
    require(r.add_implementation(std::move(again), &error));
  }
  register_placed(r);

  const NodeKind& shares = *r.kind(kLampSharesKind);
  NodeKind changed;
  changed.id = kLampChanges, changed.stage = Stage::Data;
  PortDecl arrives;
  arrives.name = "shares";
  changed.inputs = {shares.inputs[0], arrives, shares.inputs[1], shares.inputs[2]};
  changed.params = shares.params;
  changed.output = as_port(0);
  changed.reuse = Reuse::Frame;
  require(r.add_kind(std::move(changed), &error));
  Implementation of;
  of.kind = kLampChanges, of.id = "rays", of.classes = {gpu::DeviceClass::VulkanCore};
  of.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
  of.forms = {kLampChangesForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {kLampSharesForm}, {rays::kSceneForm}, {view3d::kCopiesForm}}};
  of.exec.modules = {shaders::changes(), shaders::changes_glass()};
  for (const auto& m : of.exec.modules)
    for (const char* entry : {"csChanging", "csChanges"}) of.exec.pipelines.push_back(gpu::ComputePipelineDesc{m, entry, std::string("shadows.") + entry});
  of.exec.plan = changes::plan, of.exec.sizes = changes::sizes, of.exec.cpu = changes::cpu, of.exec.record = changes::record, of.exec.judge = judge<true>;
  of.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rest_room(c) * changes::kRecord}}; };
  require(r.add_implementation(std::move(of), &error));
  require(r.prefer(kLampChanges, gpu::DeviceClass::VulkanCore, {"rays"}, &error));
  register_many(r);
  register_clouds(r);
  const std::string first = group_of(kRays[0]);
  // A second view's is Vulkan's alone, as the shutter of two views is.
  for (const char* kind : {kLampSharesKind, kLampSharesFromFirst}) require(r.prefer(kind, gpu::DeviceClass::VulkanCore, {first}, &error));
  require(r.prefer(kLampSharesKind, gpu::DeviceClass::AppleTile, {first}, &error));
}

}  // namespace palladion::render::shadows
