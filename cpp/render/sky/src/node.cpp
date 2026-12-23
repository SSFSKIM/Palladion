#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "frame.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/rays/parts.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_sky_shaders.h"

namespace palladion::render::sky {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;

// Parameters: of a key view's node the first two; of a frame's all.
enum : U { kThrough, kReach, kValues, kStep, kWhole, kDivide, kOpacity };
enum Port : U { Seen, Scenes, Keys };  // a key view has no third

// around.slang's, by what a module is built for.
using Part = std::array<U, 2>;
struct Push {
  A frame, lists, own, work, edge, others, rest;
  Part part;
  A light, k, s, more, scene, moving, still;
};
struct PushKeep {
  A frame, lists, own, work, edge, others, rest, kept_rest;
  Part part;
  A light, k, s, more, kept_k;
};
struct PushTake {
  A frame, lists, own, edge, others, rest, keys;
  Part part;
  A light, k, s, more;
};
struct KeyLights {  // its `keys`
  A rest[2], k[2], light[2];
};
static_assert(sizeof(Push) == shaders::push::around::g::size && sizeof(PushKeep) == shaders::push::around_keep::g::size &&
              sizeof(PushTake) == shaders::push::around_take::g::size && sizeof(PushTake) <= gpu::kPushBytes);
constexpr A kTilesHead = 64, kOwnHead = 32;  // bytes
constexpr U kOwnCount = 4, kOwnRest = 5;     // words of the latter

// The nodes' own slots, in this order, and what else a pass uses.
enum class Of : U { Values, Tiles, Own, Work, Edge, Report, Products, ReportMoved, K, S, More, Others, Scene, Moving, Still, Light, Rest, KeptK, KeptRest, KeyViews };
constexpr U kSlots = U(Of::K);
struct Used {
  Of what;
  gpu::Access access;
  bool sizes = false;  // it holds the dispatch's size too
};
enum class Module : U { Rays, Take, Keep };
struct Step {
  const char *name, *entry;
  Module module = Module::Rays;
  U over = 0;  // pixels a group's side, or by a list: kList + the byte its arguments begin at
  std::vector<Used> uses;
  gpu::PassKind kind = gpu::PassKind::Compute;
};
constexpr U kList = 1000;
using rays::parts::Over;
Over over_of(const Step& s) { return s.over >= kList ? Over::List : s.over == 8 ? Over::Rows : Over::Whole; }
constexpr U kAsk = kList, kEdge = kList + 16, kNear = kList + 32;

enum class Form : U { Key, Still, Moving };  // of a node: a key view, a frame in which nothing moves, one in which things do
Form form_of(const NodeShape& n) { return n.inputs.size() < 3 ? Form::Key : n.inputs[Scenes].size() > 1 ? Form::Moving : Form::Still; }
Form form_of(const Node& n) { return n.inputs.size() < 3 ? Form::Key : n.inputs[Scenes].size() > 1 ? Form::Moving : Form::Still; }

using Uses = std::vector<Used>;
Uses with(Uses a, const Uses& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}
std::vector<Step> make(Form form) {
  using enum Of;
  const Uses seen{{Values, Read}, {K, Read}, {S, Read}, {More, Read}, {Others, Read}};
  const Uses keys{{Values, Read}, {K, Read}, {More, Read}, {Others, Read}};
  const bool key = form == Form::Key;
  // The product as it is while the frame is worked on, for what reads it beside the rays.
  const Uses has = key ? Uses{} : Uses{{Light, Read}, {Rest, Read}};
  std::vector<Step> out;
  const auto clear = [&] {
    out.push_back({"clear", "", {}, 0, {{Tiles, Write}}, gpu::PassKind::Fill});
    out.push_back({"clear", "", {}, 0, {{Own, Write}}, gpu::PassKind::Fill});
  };
  const auto report = [&](Of where) { out.push_back({"report", "", {}, 0, {{Own, Read}, {where, Write}}, gpu::PassKind::Copy}); };
  const auto ask = [&](const char* name, const char* asked, const char* alone, const char* own, const char* across, const char* down, Uses scenes) {
    if (key) out.push_back({name, asked, Module::Rays, 8, with(with(seen, scenes), {{Tiles, ReadWrite}, {Own, ReadWrite}, {Work, Write}, {Edge, Write}})});
    else out.push_back({name, asked, Module::Rays, kAsk, with(with(with(seen, scenes), has), {{Tiles, Read, true}, {Work, Write}, {Edge, ReadWrite}})});
    out.push_back({"edges", "csEdges", Module::Rays, 64, {{Values, Read}, {Edge, Read}, {Tiles, ReadWrite}}});
    out.push_back({"alone", alone, Module::Rays, kEdge, with(with(keys, has), {{Tiles, Read, true}, {Work, Read}, {Edge, Read}, {Own, ReadWrite}})});
    out.push_back({"own", own, Module::Rays, kList, with(with(seen, scenes), {{Own, Read, true}, {Work, ReadWrite}})});
    out.push_back({"across", across, Module::Rays, kNear, with(with(keys, has), {{Tiles, Read, true}, {Work, ReadWrite}, {Edge, Read}})});
    out.push_back({"down", down, Module::Rays, kEdge, with(with(keys, has), {{Tiles, Read, true}, {Work, ReadWrite}, {Edge, Read}})});
  };
  const auto settle = [&] {
    out.push_back({"settle", "csSettle", Module::Rays, kAsk, with(seen, {{Tiles, Read, true}, {Work, Read}, {Light, ReadWrite}, {Rest, ReadWrite}})});
  };
  clear();
  if (key) {
    ask("ask", "csAskAll", "csAloneAll", "csOwnAll", "csAcrossAll", "csDownAll", {{Scene, Read}});
    out.push_back({"keep", "csKeep", Module::Keep, 8, with(seen, {{Work, Read}, {Light, Write}, {KeptK, Write}, {KeptRest, Write}})});
    report(Report);
    return out;
  }
  const bool moving = form == Form::Moving;
  if (moving) {
    out.push_back({"near", "csNear", Module::Rays, 8, with(seen, {{Tiles, ReadWrite}, {Own, ReadWrite}, {Edge, Write}, {Light, Write}, {Rest, Write}})});
    ask("ask moved", "csAskMoved", "csAlone", "csOwnMoved", "csAcross", "csDown", {{Scene, Read}, {Moving, Read}, {Still, Read}});
    settle();
    report(ReportMoved);
    clear();
  }
  out.push_back({"take", "csTake", Module::Take, 8, with(seen, {{Tiles, ReadWrite}, {Own, ReadWrite}, {Edge, Write}, {Light, moving ? ReadWrite : Write},
                                                               {Rest, moving ? ReadWrite : Write}, {Products, Read}, {KeyViews, Read}})});
  ask("ask", "csAskFresh", "csAlone", "csOwnFresh", "csAcross", "csDown", {{Scene, Read}});
  settle();
  report(Report);
  return out;
}
const std::vector<Step>& steps(Form f) {
  static const std::array<std::vector<Step>, 3> all{make(Form::Key), make(Form::Still), make(Form::Moving)};
  return all[U(f)];
}

// A kind's pipelines, each once: the modules with rays twice, the second for a scene with something translucent.
struct Made {
  Module module;
  std::string entry;
};
const std::vector<Made>& made(bool key) {
  static const auto list = [](std::initializer_list<Form> forms) {
    std::vector<Made> out;
    for (const Form f : forms)
      for (const Step& s : steps(f))
        if (s.kind == gpu::PassKind::Compute && std::ranges::none_of(out, [&](const Made& m) { return m.entry == s.entry; })) out.push_back({s.module, s.entry});
    return out;
  };
  static const std::vector<Made> keys = list({Form::Key}), frames = list({Form::Still, Form::Moving});
  return key ? keys : frames;
}

SlotRef slot(Of what, bool key) {
  switch (what) {
    case Of::K: return SlotRef::input(Seen, 0, view3d::SurfacesK);
    case Of::S: return SlotRef::input(Seen, 0, view3d::SurfacesS);
    case Of::More: return SlotRef::input(Seen, 0, view3d::SurfacesMore);
    case Of::Others: return SlotRef::input(Seen, 0, view3d::SurfacesRest);
    case Of::Scene: return SlotRef::input(Scenes, 0);
    case Of::Moving: return SlotRef::input(Scenes, 1);
    case Of::Still: return SlotRef::input(Scenes, 2);
    case Of::Light: return SlotRef::output(graph::Port::Main, key ? U(KeyLightPart) : U(view3d::AroundLightPart));
    case Of::Rest: return SlotRef::output(graph::Port::Main, view3d::AroundRest);
    case Of::KeptK: return SlotRef::output(graph::Port::Main, KeyK);
    case Of::KeptRest: return SlotRef::output(graph::Port::Main, KeyRest);
    default: return SlotRef::own(U(what));
  }
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  const NodeShape& n = nodes.front();
  const Form form = form_of(n);
  const bool key = form == Form::Key;
  Fragment f;
  f.cpu = true;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles"}, {"own"}, {"work"}, {"edge"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  if (!key) f.slots.push_back({"key views", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  if (form == Form::Moving) f.slots.push_back({"report moved", gpu::SlotKind::Bytes, gpu::Memory::Readback});
  for (const Step& s : steps(form)) {
    PassTemplate p;
    p.name = std::string(key ? "key_light." : "sky_light.") + s.name, p.kind = s.kind;
    const U stage = s.kind == gpu::PassKind::Compute ? gpu::kStageCompute : gpu::kStageCopy;
    for (const Used& u : s.uses) {
      const U stages = stage | (u.sizes && !rays::parts::held(pc.device_class) ? U(gpu::kStageIndirect) : 0u);
      if (u.what == Of::Products) p.table = U(u.what);
      if (u.what == Of::KeyViews) {
        for (U e = 0; e < n.inputs[Keys].size(); ++e)
          if (n.inputs[Keys][e].first_same == e)
            for (const U part : {KeyK, KeyLightPart, KeyRest}) p.uses.push_back({SlotRef::input(Keys, std::int32_t(e), part), u.access, stages});
        continue;
      }
      if (u.what >= Of::Scene && u.what <= Of::Still)
        if (const U e = U(u.what) - U(Of::Scene); n.inputs[Scenes][e].first_same != e) continue;  // another's name for the same
      p.uses.push_back({slot(u.what, key), u.access, stages});
    }
    if (s.kind == gpu::PassKind::Compute) rays::parts::tell(p, pc.device_class, over_of(s));
    f.passes.push_back(std::move(p));
  }
  f.judged = {{key ? "key light" : "sky light", {U(Of::Report)}}};
  if (form == Form::Moving) f.judged[0].readbacks.push_back(U(Of::ReportMoved));
  f.capacities = {"own", "rest"};
  return f;
}

// Surfaces that may ask for themselves, and records of the pixels' other surfaces. A frame that needs more is drawn again.
A own_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return (std::min(4 * pixels, c.learned[0].value_or(pixels / 4)) + 63) / 64 * 64;
}
A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(3 * pixels, c.learned[1].value_or(std::max<A>(1, pixels / 8)));
}
// The words before a key view's other surfaces: a place for each pixel.
A places(const SizeContext& c) { return (A(c.width) * c.height + 3) / 4 * 4; }
std::vector<std::vector<A>> outputs(const SizeContext& c) {
  if (form_of(*c.nodes[0]) == Form::Key) return {{0, 0, (places(c) + 4 * rest_room(c)) * 4}};
  return {{0, rest_room(c) * 8}};
}

const view3d::FrameData& view_of(const void* frame) {
  const auto& view = regions::FrameContext::from(frame).producers.view;
  if (!view) throw std::invalid_argument("sky: the frame context holds no view");
  return *view;
}

Sizes sizes(const SizeContext& c, const Quality& quality) {
  Sizes s;
  const A tiles = A((c.width + 7) / 8) * ((c.height + 7) / 8), own = own_room(c), rest = rest_room(c), pixels = A(c.width) * c.height;
  try {
    const auto& view = view_of(c.frame);
    const Node& n = *c.nodes[0];
    const bool key = form_of(n) == Form::Key;
    const U margin = key || c.width < view.width ? 0 : (c.width - view.width) / 2;  // engine.surfaces.wide's
    if (c.width != view.width + 2 * margin || c.height != view.height + 2 * margin) throw std::invalid_argument("sky: the node's data is of another size");
    if (!key && (!view.source->around || view.source->around->keys.size() < n.inputs[Keys].size())) throw std::invalid_argument("sky: the frame's light from all round is not the node's");
    const A chunks = key ? 0 : view3d::chunk_draws(view).size();
    const A through = n.params[kThrough].hash != ir::Hash{} ? view.source->scene3->draws.size() : 0;
    s.slots = {sizeof(Frame) + 4 * (chunks + through), kTilesHead + 3 * 4 * tiles, kOwnHead + 8 * own, 2 * 16 * (pixels + rest),
               4 * A((c.width + 3) / 4) * ((c.height + 3) / 4), kOwnHead, sizeof(KeyLights), kOwnHead};
    s.slots.resize(c.fragment.slots.size());
    using namespace rays::parts;
    const A across = (c.width + 7) / 8, down = (c.height + 7) / 8, ray = kRay * (through ? 2 : 1);
    const auto say = [&](const char* pass, A many, A each) { count(s, std::string(key ? "key_light." : "sky_light.") + pass, many, each); };
    if (key) say("ask", down, across * 64 * (kPixel + quality.shared * ray)), say("keep", down, across * 64 * kPixel);
    else say("ask", tiles, 64 * (kPixel + quality.shared * ray)), say("settle", tiles, 64 * kPixel), say("take", down, across * 64 * 2 * kPixel);
    // A surface that moves asks the whole scene and any other the two of its parts; what is near is a box a moving thing.
    say("near", down, across * 64 * (kPixel + kPixel / 4 * view.source->scene3->draws.size()));
    say("ask moved", tiles, 64 * (kPixel + 2 * quality.shared * ray));
    say("edges", 1, tiles * kTile);
    say("own", own / 64, 64 * (kPixel + (form_of(n) == Form::Moving ? 2 : 1) * quality.own * ray));
    say("alone", tiles, 64 * kFiltered), say("across", tiles, 64 * kFiltered), say("down", tiles, 64 * kFiltered);
  } catch (const std::exception& e) {
    s.error = e.what();
    return s;
  }
  if (c.dispatch_limit && tiles > c.dispatch_limit)
    s.error = "sky: " + std::to_string(tiles) + " tiles of 8 x 8, past the " + std::to_string(c.dispatch_limit) + " that one dispatch covers here";
  else if (own > UINT32_MAX / 2 - 8 || 2 * (pixels + rest) > UINT32_MAX)
    s.error = "sky: more surfaces than 32 bits count";
  else if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit)
    s.error = "sky: a slot exceeds the contiguous byte limit";
  return s;
}

ir::Hash hash_of(const void* data, std::size_t bytes) { return ir::blake3({static_cast<const std::uint8_t*>(data), bytes}); }

// What a frame's view of `step` reads beside its camera, the rooms and the points: all that its key covers by kValues.
void put_values(const scene::FrameDescription& d, U step, bool whole, U divide_w, U divide_h, bool open, bool moved, Frame& f) {
  const scene::Around& a = *d.around;
  f.mask = moments_of(step, U(scene::scene3_steps(d)), whole);
  f.reach = a.reach;
  f.flags = (moved ? kMoved : 0) | (open ? kOpen : 0);
  if (!open) {
    f.keys = U(a.keys.size()), f.weight = a.weight;
    for (U k = 0; k < f.keys; ++k) f.key[k] = key_place(a.keys[k], divide_w, divide_h);
  }
  if (moved) {
    const auto boxes = boxes_at(d, step);
    f.boxes = U(boxes.size());
    std::ranges::copy(boxes, f.box);
  }
}

void record(RecordContext& c) {
  const Node& n = *c.nodes[0];
  const Form form = form_of(n);
  const bool key = form == Form::Key;
  const Step& s = steps(form)[c.template_index];
  if (s.kind == gpu::PassKind::Fill) {
    c.list.fill(c.pass, 0, s.uses[0].what == Of::Own ? kOwnHead : kTilesHead, 0);
    return;
  }
  if (s.kind == gpu::PassKind::Copy) {
    c.list.copy(c.pass, 0, 0, kOwnHead);
    return;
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
  const auto a = [&](Of what) { return address(slot(what, key)); };
  const auto h = [&](Of what) { return handle(slot(what, key)); };
  // The element of a port that names the same node first.
  const auto first = [&](U port, U element) {
    U at = 0;
    while (n.inputs[port][at].node != n.inputs[port][element].node) ++at;
    return std::int32_t(at);
  };
  union {
    Push rays;
    PushKeep keep;
    PushTake take;
  } p;
  std::memset(&p, 0, sizeof p);
  std::size_t bytes = 0;
  const Over over = over_of(s);
  const Part part = rays::parts::part(c, over);
  if (s.module == Module::Take) {
    p.take = {a(Of::Values), a(Of::Tiles), a(Of::Own), a(Of::Edge), a(Of::Others), a(Of::Rest), 0, part, h(Of::Light), h(Of::K), h(Of::S), h(Of::More)};
    KeyLights keys{};
    for (U k = 0; k < n.inputs[Keys].size(); ++k) {
      const std::int32_t at = first(Keys, k);
      keys.k[k] = handle(SlotRef::input(Keys, at, KeyK)), keys.light[k] = handle(SlotRef::input(Keys, at, KeyLightPart));
      keys.rest[k] = address(SlotRef::input(Keys, at, KeyRest));
    }
    const TableRow row = c.table(*e);
    if (!row.bytes.empty()) std::memcpy(row.bytes.data(), &keys, sizeof keys);
    p.take.keys = row.address;
    bytes = sizeof(PushTake);
  } else if (s.module == Module::Keep) {
    p.keep = {a(Of::Values), 0, 0, a(Of::Work), 0, a(Of::Others), 0, a(Of::KeptRest), part, h(Of::Light), h(Of::K), h(Of::S), h(Of::More), h(Of::KeptK)};
    bytes = sizeof(PushKeep);
  } else {
    p.rays = {a(Of::Values), a(Of::Tiles), a(Of::Own), a(Of::Work), a(Of::Edge), a(Of::Others), a(Of::Rest), part, h(Of::Light), h(Of::K), h(Of::S), h(Of::More), h(Of::Scene), 0, 0};
    if (n.inputs[Scenes].size() > 1)
      p.rays.moving = handle(SlotRef::input(Scenes, first(Scenes, 1))), p.rays.still = handle(SlotRef::input(Scenes, first(Scenes, 2)));
    if (key) p.rays.light = p.rays.rest = 0;
    bytes = sizeof(Push);
  }
  const bool glass = n.params[kThrough].hash != ir::Hash{};
  const auto& all = made(key);
  const std::size_t which = std::size_t(std::ranges::find(all, std::string(s.entry), &Made::entry) - all.begin());
  gpu::Pipeline* pipeline = c.pipelines[(glass ? all.size() : 0) + which];
  U sizes = 0;
  for (std::size_t u = 0; u < c.tmpl.uses.size(); ++u)
    if (c.tmpl.uses[u].stages & gpu::kStageIndirect) sizes = c.uses[u].at(0);
  const U side = over == Over::List ? 8 : s.over;
  rays::parts::dispatch(c, *e, pipeline, &p, bytes, over, (c.width + side - 1) / side, (c.height + side - 1) / side, sizes, over == Over::List ? s.over - kList : 0);
  e->end();
}

// The heads of the lists of those that ask for themselves: how many would have, the most of `rest` any pixel names, and
// how many of each there was room for.
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, 2> demand{}, given{};
  for (const auto& some : words) {
    std::array<U, kOwnHead / 4> w{};
    std::memcpy(w.data(), some.data(), kOwnHead);
    demand[0] = std::max(demand[0], w[kOwnCount]), demand[1] = std::max(demand[1], w[kOwnRest]);
    given = {w[6], w[7]};
  }
  for (const U k : {0u, 1u}) {
    if (demand[k] > given[k]) j.overflowed(k, demand[k]);
    else j.needed(k, demand[k]);
  }
  return j;
}

}  // namespace

void put_frame(const CpuContext& c, const Quality& quality) {
  const Node& n = *c.nodes[0];
  const auto& view = view_of(c.frame);
  const auto& d = *view.source;
  const Form form = form_of(n);
  Frame f{};
  const U step = form == Form::Key ? 0 : n.params[kStep].u;
  const auto& views = d.view->steps;
  if (form == Form::Key) {
    f.mask = (1u << kMoments) - 1, f.reach = n.params[kReach].f[0];
  } else {
    // The key views' sizes are their products'.
    U w = 0, h = 0;
    const auto& regions = regions::FrameContext::from(c.frame);
    const bool open = n.inputs[Keys].empty() && !d.around->keys.empty();
    if (!open && !d.around->keys.empty()) {
      const U divide = n.params[kDivide].u;
      w = (regions.width() + divide - 1) / divide, h = (regions.height() + divide - 1) / divide;
    }
    put_values(d, step, n.params[kWhole].u != 0, w, h, open, form == Form::Moving, f);
  }
  f.camera = view3d::surface_camera(views[std::min<std::size_t>(step, views.size() - 1)], view.width, view.height, (c.width - view.width) / 2);
  // A veil's light counts by its opacity, and so does what is wrong with it.
  const float opacity = form == Form::Key ? 1 : n.params[kOpacity].f[0];
  f.rays = opacity < .5f ? std::min(quality.shared, 2u) : quality.shared;
  f.own = std::clamp(U(std::ceil(float(quality.own) * opacity)), std::min(4u, quality.own), quality.own);
  f.room = form == Form::Key ? U((c.sizes.output_bytes[0][KeyRest] / 4 - (A(view.width) * view.height + 3) / 4 * 4) / 4) : U(c.sizes.output_bytes[0][view3d::AroundRest] / 8);
  f.list = U((c.sizes.slots[U(Of::Own)] - kOwnHead) / 8);
  put_points(f);
  std::byte* to = c.stream[0].data();
  std::vector<U> after;
  if (form != Form::Key) {
    after = view3d::chunk_draws(view);
    for (std::size_t k = 1; k < after.size(); ++k)
      if (d.scene3->draws[after[k]].domain == schema::RadiometricDomain::SceneReferred && !d.around->still[after[k]]) after[k] |= 1u << 31;
  }
  if (n.params[kThrough].hash != ir::Hash{}) {
    f.through = U(after.size());
    for (const float x : lets_through(*d.scene3)) after.push_back(std::bit_cast<U>(x));
  }
  std::memcpy(to, &f, sizeof f);
  std::memcpy(to + sizeof f, after.data(), after.size() * 4);
}

namespace {

ir::Hash through_hash(const scene::Scene3& s) {
  const auto through = lets_through(s);
  return through.empty() ? ir::Hash{} : hash_of(through.data(), through.size() * 4);
}

}  // namespace

std::string group_of(const Quality& q) {
  return (q.lines ? std::to_string(q.lines) : "full") + "." + std::to_string(q.shared) + "." + std::to_string(q.own);
}
U divide_of(const ResolvedPreset& p) {
  const auto group = p.group(kKeyLight);
  const auto it = std::ranges::find_if(kQualities, [&](const Quality& q) { return group_of(q) == group; });
  const U lines = (it == std::end(kQualities) ? kQualities[0] : *it).lines, height = p.table.settings->output_height;
  if (!lines || height <= lines) return 1;
  const U under = height / lines;  // which of the two next to it, by the lines that it gives
  const U divide = double(height) / under - lines <= lines - double(height) / (under + 1) ? under : under + 1;
  return std::min(divide, view3d::kMostDivide);
}

Lit Lit::of(std::shared_ptr<const scene::FrameDescription> d, const ResolvedPreset& preset) {
  if (!d || !d->around) throw std::invalid_argument("sky: a frame that no light from all round falls on");
  const scene::Around& a = *d->around;
  if (a.still.size() != d->scene3->draws.size() || a.keys.size() > kMostKeys) throw std::invalid_argument("sky: the frame's draws or key views are not what it says of them");
  Lit l;
  const auto& settings = *preset.table.settings;
  l.settings_ = settings, l.divide_ = divide_of(preset);
  const auto of = [&](std::span<const std::uint8_t> only) { return rays::Casters::of(d, settings.shutter_steps, kMoments, {.blockers = true, .only = only}); };
  l.all_ = of({});
  l.d_ = d;
  if (!l.all_) return l;
  if (scene::scene3_steps(*d) > kMoments)
    throw std::invalid_argument("sky: a shutter of " + std::to_string(scene::scene3_steps(*d)) + " plain steps, past the " + std::to_string(kMoments) + " moments that rays tell apart");
  std::vector<std::uint8_t> moving(a.still.size());
  bool some = false;
  for (std::size_t i = 0; i < moving.size(); ++i) {
    moving[i] = !a.still[i];
    some = some || (moving[i] && d->scene3->draws[i].domain == schema::RadiometricDomain::SceneReferred);
  }
  l.still_ = some ? of(a.still) : l.all_;
  if (some) l.moving_ = of(moving);
  l.moved_ = some;
  if (l.still_)
    for (const scene::KeyView& k : a.keys) l.keys_.push_back({k.seen, rays::Casters::of(k.seen, 1, kMoments, {.blockers = true}), {}, {}, {}, {}});
  return l;
}

std::optional<NodeRef> Lit::add(GraphBuilder& b, NodeRef surfaces, U step, bool whole, float opacity) {
  if (!all_) return std::nullopt;
  if (!all_at_) all_at_ = rays::add_scene(b, *all_);
  const NodeRef all = *all_at_;
  const ir::Hash through = through_hash(*d_->scene3);
  std::vector<Input> scenes{Input::of(all)}, keys;
  if (moved_) {
    if (moving_ && !moving_at_) moving_at_ = still_ ? rays::add_scene(b, *moving_) : all;
    if (still_ && !still_at_) still_at_ = moving_ ? rays::add_scene(b, *still_) : all;
    // Without one of the two nobody asks it.
    scenes.push_back(Input::of(moving_at_.value_or(all))), scenes.push_back(Input::of(still_at_.value_or(all)));
  }
  for (Key& k : keys_) {
    if (!k.light) {
      const auto twin = std::ranges::find_if(keys_, [&](const Key& o) { return o.light && o.seen->digest == k.seen->digest; });
      if (twin != keys_.end()) {
        k.formulas = twin->formulas, k.surfaces = twin->surfaces, k.scene = twin->scene, k.light = twin->light;
      } else {
        k.formulas = formula_surfaces(b, *k.seen->scene3);
        k.surfaces = b.add(view3d::key_surfaces(divide_), {Value::of(k.seen->view->hash), Value::of(k.seen->scene3->hash), Value::u32(0)}, {k.formulas});
        k.scene = rays::add_scene(b, *k.casters);
        k.light = b.add(kKeyLight, {Value::of(through_hash(*k.seen->scene3)), Value::f32(d_->around->reach)},
                        {{Input::of(*k.surfaces)}, {Input::of(*k.scene)}});
      }
    }
    keys.push_back(Input::of(*k.light));
  }
  // All that upload writes but the camera, which the surfaces' node has, and the rooms.
  Frame f{};
  const U w = (settings_.output_width + divide_ - 1) / divide_, h = (settings_.output_height + divide_ - 1) / divide_;
  put_values(*d_, step, whole, w, h, !still_ && !d_->around->keys.empty(), moved_, f);
  std::vector<std::uint8_t> values(sizeof f + d_->around->still.size());
  std::memcpy(values.data(), &f, sizeof f);
  std::ranges::copy(d_->around->still, values.begin() + sizeof f);
  return b.add(kSkyLight,
               {Value::of(through), Value::f32(d_->around->reach), Value::of(hash_of(values.data(), values.size())),
                Value::u32(step), Value::boolean(whole), Value::u32(divide_), Value::f32(opacity)},
               {{Input::of(surfaces)}, scenes, keys});
}

Lit::Contexts Lit::contexts(const Graph& g, const std::shared_ptr<const view3d::FrameData>& view, const regions::ResourceFn& resources,
                            const std::shared_ptr<const exprnodes::Package>& formulas, KeptViews& kept) const {
  Contexts out;
  const auto hash_of_node = [&](NodeRef n) { return g.nodes()[g.resolved(n)].hash; };
  // The meshes' and the formulas' own structures too: no lamp of the frame need cast anything, or the same things.
  const auto give = [&](NodeRef scene, const std::shared_ptr<const regions::FrameContext>& data) {
    const Node& n = g.nodes()[g.resolved(scene)];
    out.emplace(n.hash, data);
    for (const auto& port : n.inputs)
      for (const Input& part : port) out.emplace(g.nodes()[part.node.index].hash, data);
  };
  const auto rays_of = [](const std::shared_ptr<const rays::Casters>& casters, const std::shared_ptr<const view3d::FrameData>& data) {
    return std::make_shared<const rays::FrameData>(std::vector{casters}, data->residents(), [&](U draw) {
      const auto& m = data->mesh(draw);
      return rays::FrameData::Mesh{m, m.place};
    });
  };
  if (all_at_) {
    std::vector<std::pair<std::shared_ptr<const rays::Casters>, NodeRef>> own{{all_, *all_at_}};
    if (moving_ && still_) own.emplace_back(moving_, *moving_at_), own.emplace_back(still_, *still_at_);
    for (const auto& [casters, node] : own) {
      regions::Producers data;
      data.view = view, data.rays = rays_of(casters, view);
      give(node, std::make_shared<const regions::FrameContext>(d_, settings_, resources, std::move(data)));
    }
  }
  for (const Key& k : keys_) {
    if (!k.light) continue;
    // Of the frame's set of meshes too, whose places it holds.
    struct {
      ir::Hash seen;
      const void *residents, *formulas;
      U width, height, divide, pad;
    } what{k.seen->digest, view->residents().get(), formulas.get(), settings_.output_width, settings_.output_height, divide_, 0};
    const auto data = kept.get(hash_of(&what, sizeof what), [&] {
      schema::PresetSettingsT small = settings_;
      small.output_width = (small.output_width + divide_ - 1) / divide_, small.output_height = (small.output_height + divide_ - 1) / divide_;
      small.shutter_steps = 1;
      regions::Producers data;
      data.view = std::make_shared<const view3d::FrameData>(k.seen, small, resources, *view);
      data.rays = rays_of(k.casters, data.view);
      if (!k.formulas.empty()) data.expressions = exprnodes::FrameData::make(*k.seen, formulas);
      return std::make_shared<const regions::FrameContext>(k.seen, small, resources, std::move(data));
    });
    for (const NodeRef n : {*k.surfaces, *k.light}) out.emplace(hash_of_node(n), data);
    for (const Input& n : k.formulas) out.emplace(hash_of_node(n.node), data);
    give(*k.scene, data);
  }
  return out;
}

std::shared_ptr<const regions::FrameContext> KeptViews::get(const ir::Hash& what, const std::function<std::shared_ptr<const regions::FrameContext>()>& make) {
  constexpr std::size_t kKept = 6;
  const auto find = [&]() -> std::shared_ptr<const regions::FrameContext> {
    const auto it = std::ranges::find(last_, what, &Entry::what);
    if (it == last_.end()) return nullptr;
    std::rotate(it, it + 1, last_.end());
    return last_.back().data;
  };
  {
    const std::lock_guard lock(m_);
    if (auto held = find()) return held;
  }
  auto made = make();
  const std::lock_guard lock(m_);
  if (auto held = find()) return held;
  if (last_.size() == kKept) last_.erase(last_.begin());
  last_.push_back({what, made});
  return made;
}

void register_sky(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_sky: " + error); };
  const auto texture = [](const char* name, gpu::Format format, const char* defined_by) {
    return Component{name, gpu::SlotKind::Texture, format, gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc, 0, gpu::Memory::Scratch, defined_by};
  };
  Component rest;
  rest.name = "rest", rest.kind = gpu::SlotKind::Bytes, rest.record_bytes = 4, rest.defined_by = "k";
  require(r.add_form({kKeyForm, {texture("k", gpu::Format::RG32Uint, ""), texture("light", gpu::Format::RGBA16Float, "k"), rest}, "", false}, &error));
  for (const bool key : {true, false}) {
    NodeKind k;
    k.id = key ? kKeyLight : kSkyLight;
    k.stage = Stage::Data;
    PortDecl surfaces, scenes, keys;
    surfaces.name = "surfaces";
    scenes.name = "scenes", scenes.structure = Structure::Records, scenes.list = true;
    keys.name = "keys", keys.list = true;
    k.inputs = {surfaces, scenes};
    if (!key) k.inputs.push_back(keys);
    const auto param = [&](const char* name, ParamType type) {
      ParamDecl p;
      p.name = name, p.type = type;
      k.params.push_back(p);
    };
    param("through", ParamType::Hash), param("reach", ParamType::F32);
    if (!key) param("values", ParamType::Hash), param("step", ParamType::U32), param("whole", ParamType::Bool), param("divide", ParamType::U32), param("opacity", ParamType::F32);
    k.output = as_port(0);  // as large as the surfaces
    // A frame's has records beside its surfaces' own, which another making of them may order in another way: the two are
    // read together. A key view's has its surfaces in it.
    k.reuse = key ? Reuse::Shared : Reuse::Frame;
    const std::string id = k.id;
    require(r.add_kind(std::move(k), &error));

    const auto other = key ? shaders::around_keep() : shaders::around_take();
    const std::vector<std::shared_ptr<const gpu::ShaderModule>> modules{shaders::around(), shaders::around_glass(), other};
    for (const Quality& quality : kQualities) {
      Implementation i;
      i.kind = id;
      i.id = group_of(quality);
      i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
      i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
      i.forms = {key ? kKeyForm : view3d::kAroundForm, "", {{view3d::kSurfacesForm}, {rays::kSceneForm}}};
      if (!key) i.forms.inputs.push_back({kKeyForm});
      auto& x = i.exec;
      x.modules = modules;
      for (const bool glass : {false, true})
        for (const Made& m : made(key))
          x.pipelines.push_back(gpu::ComputePipelineDesc{m.module != Module::Rays ? other : modules[glass], m.entry, std::string(key ? "key_light." : "sky_light.") + m.entry});
      x.plan = plan, x.outputs = outputs, x.sizes = [quality](const SizeContext& c) { return sizes(c, quality); }, x.record = record, x.judge = judge;
      x.cpu = [quality](const CpuContext& c) { put_frame(c, quality); };
      require(r.add_implementation(std::move(i), &error));
    }
    for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(id, cls, {group_of(kQualities[0])}, &error));
  }
}

}  // namespace palladion::render::sky
