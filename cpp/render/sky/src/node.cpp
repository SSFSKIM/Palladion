#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "../../shadows/src/frame.h"
#include "frame.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_sky_shaders.h"

namespace palladion::render::sky {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;

// Parameters: of a key view's node the first two; of see-through surfaces' without the last two; of a frame's all.
enum : U { kThrough, kReach, kValues, kStep, kWhole, kOpacity, kAlone, kDivide, kFrom, kPlaces };
enum Port : U { Seen, Scenes, Keys, Now, NowSeen, Copied, CopiedRows };  // a frame's has all, the others two

// around.slang's, by what a module is built for.
struct Push {
  A frame, lists, own, work, edge, others, rest, k, s, more, light, a, b, scene;
};
struct PushKeep {
  A frame, lists, own, work, edge, others, rest, k, s, more, light, a, b, kept_k, kept_rest;
};
struct PushTake {
  A frame, lists, own, work, edge, others, rest, k, s, more, light, a, b, from, doubts;
};
struct From {  // a row of its pass's table
  A key_k[2], key_light[2], key_a[2], key_b[2], key_rest[2], now_k, now_more, now_light, now_a, now_b, now_others, now_rest;
  U now_room, now_by, key_room[2];
  A linear, copies;
  view3d::abi::CopiedPlaces places;
  U draws, pad;
};
static_assert(sizeof(From) == 256);
static_assert(sizeof(Push) == shaders::push::around::g::size && sizeof(PushKeep) == shaders::push::around_keep::g::size &&
              sizeof(PushTake) == shaders::push::around_take::g::size);
// around.slang's: a band of the surfaces that ask for themselves is a dispatch, and has its arguments in the head of `own`.
constexpr U kBands = 16, kFrameBands = 4;
constexpr A kTilesHead = 64, kReportBytes = 64, kOwnHead = kReportBytes + 16 * kBands;  // bytes
constexpr U kOwnCount = 4, kOwnRest = 5;     // words of the latter
constexpr U kKeptWords = 6;                  // of one of a key view's other surfaces

// The nodes' own slots, in this order, and what else a pass uses.
enum class Of : U { Values, Tiles, Own, Work, Edge, Report, Table, Doubts, K, S, More, Others, Scene, Light, OpenA, OpenB, Rest, KeptK, KeptRest, KeyViews, Now, Copies };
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
constexpr U kAsk = kList, kEdge = kList + 16, kNear = kList + 32, kMissing = kList + 32, kOwnBand = kList + kReportBytes;  // the last two of `own`
constexpr U kKnots = 999;  // `over`: a group's side times how far the knots are apart

enum class Form : U { Key, Front, Frame };  // of a node: a key view, a view's see-through surfaces, a frame's view
Form form_of(const NodeShape& n) { return n.inputs.size() > 2 ? Form::Frame : n.inputs[Scenes].size() > 1 ? Form::Front : Form::Key; }
Form form_of(const Node& n) { return n.inputs.size() > 2 ? Form::Frame : n.inputs[Scenes].size() > 1 ? Form::Front : Form::Key; }
U apart_of(const Node& n) { return std::min(2 * n.params[kDivide].u, 4u); }  // a frame's knots, in pixels
U now_by(const Node& n) { return kNowBy * n.params[kDivide].u; }  // of what a frame's and a see-through one's hold
const char* name_of(Form f) { return f == Form::Key ? "key_light." : f == Form::Front ? "sky_now." : "sky_light."; }

using Uses = std::vector<Used>;
Uses with(Uses a, const Uses& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}
std::vector<Step> make(Form form) {
  using enum Of;
  const Uses seen{{Values, Read}, {K, Read}, {S, Read}, {More, Read}, {Others, Read}};
  const bool key = form == Form::Key;
  // The product as it is while the frame is worked on, for what reads it beside the rays.
  const Uses has = key ? Uses{} : Uses{{Light, Read}, {OpenA, Read}, {OpenB, Read}, {Rest, Read}};
  const Uses lent = key ? Uses{} : Uses{{Light, Read}, {Rest, Read}};  // of it what tells an edge
  const Uses opens{{OpenA, Write}, {OpenB, Write}};
  std::vector<Step> out;
  const auto clear = [&] {
    out.push_back({"clear", "", {}, 0, {{Tiles, Write}}, gpu::PassKind::Fill});
    out.push_back({"clear", "", {}, 0, {{Own, Write}}, gpu::PassKind::Fill});
  };
  const auto report = [&] { out.push_back({"report", "", {}, 0, {{Own, Read}, {Report, Write}}, gpu::PassKind::Copy}); };
  const auto ask = [&](const char* name, const char* asked, const char* alone, const char* own, const char* across, const char* down, Uses scenes) {
    if (key) out.push_back({name, asked, Module::Rays, 8, with(with(seen, scenes), {{Tiles, ReadWrite}, {Own, ReadWrite}, {Work, Write}, {Edge, Write}})});
    else out.push_back({name, asked, Module::Rays, kAsk, with(with(with(seen, scenes), lent), {{Tiles, Read, true}, {Work, Write}, {Edge, ReadWrite}})});
    out.push_back({"edges", "csEdges", Module::Rays, 64, {{Values, Read}, {Edge, Read}, {Tiles, ReadWrite}}});
    out.push_back({"alone", alone, Module::Rays, kEdge, with(with(seen, lent), {{Tiles, Read, true}, {Work, Read}, {Edge, Read}, {Own, ReadWrite}})});
    for (U band = 0; band < (key ? kBands : kFrameBands); ++band)
      out.push_back({"own", own, Module::Rays, kOwnBand + 16 * band, with(with(seen, scenes), {{Own, Read, true}, {Work, ReadWrite}})});
    out.push_back({"across", across, Module::Rays, kNear, with(with(seen, has), {{Tiles, Read, true}, {Work, ReadWrite}, {Edge, Read}})});
    out.push_back({"down", down, Module::Rays, kEdge, with(with(seen, has), {{Tiles, Read, true}, {Work, ReadWrite}, {Edge, Read}})});
  };
  const auto settle = [&] {
    out.push_back({"settle", "csSettle", Module::Rays, kAsk, with(with(seen, opens), {{Tiles, Read, true}, {Work, Read}, {Light, ReadWrite}, {Rest, ReadWrite}})});
  };
  clear();
  if (key) {
    ask("ask", "csAskAll", "csAloneAll", "csOwnAll", "csAcrossAll", "csDownAll", {{Scene, Read}});
    for (const auto& [name, entry] : {std::pair{"across far", "csAcrossFar"}, std::pair{"down far", "csDownFar"}})
      out.push_back({name, entry, Module::Rays, 8, with(seen, {{Work, ReadWrite}, {Edge, Read}})});
    out.push_back({"keep", "csKeep", Module::Keep, 8, with(with(seen, opens), {{Work, Read}, {Light, Write}, {KeptK, Write}, {KeptRest, Write}})});
    report();
    return out;
  }
  if (form == Form::Front) {
    out.push_back({"near", "csNear", Module::Rays, 8, with(with(seen, opens), {{Tiles, ReadWrite}, {Own, ReadWrite}, {Edge, Write}, {Light, Write}, {Rest, Write}})});
    ask("ask", "csAskFront", "csAlone", "csOwnFront", "csAcross", "csDown", {{Scene, Read}});
  } else {
    const Uses from{{Table, Read}, {KeyViews, Read}, {Of::Now, Read}, {Of::Copies, Read}}, written{{Light, ReadWrite}, {OpenA, ReadWrite}, {OpenB, ReadWrite}};
    // Of the knots, before there is a product; and of what looks for itself.
    const auto uneven = [&](const char* name, const Uses& more) {
      out.push_back({name, "csUneven", Module::Take, kList, with(with(with(seen, from), {{Doubts, Read, true}, {Work, ReadWrite}}), more)});
    };
    out.push_back({"clear", "", {}, 0, {{Doubts, Write}}, gpu::PassKind::Fill});
    out.push_back({"knots", "csKnots", Module::Take, kKnots, with(with(seen, from), {{Work, Write}, {Doubts, ReadWrite}})});
    uneven("uneven knots", {});
    out.push_back({"fill", "csFill", Module::Take, 8, with(with(seen, opens), {{Tiles, ReadWrite}, {Own, ReadWrite}, {Edge, Write}, {Light, Write}, {Work, ReadWrite}, {Table, Read}, {Doubts, Write}})});
    out.push_back({"missing", "csMissing", Module::Take, kMissing, with(with(with(seen, from), written), {{Own, Read, true}, {Tiles, ReadWrite}, {Edge, ReadWrite}, {Rest, Write}, {Work, ReadWrite}, {Doubts, ReadWrite}})});
    uneven("uneven", with(written, {{Tiles, ReadWrite}, {Edge, ReadWrite}, {Rest, Write}}));
    ask("ask", "csAskFresh", "csAlone", "csOwnFresh", "csAcross", "csDown", {{Scene, Read}});
  }
  settle();
  report();
  return out;
}
const std::vector<Step>& steps(Form f) {
  static const std::array<std::vector<Step>, 3> all{make(Form::Key), make(Form::Front), make(Form::Frame)};
  return all[U(f)];
}

// A kind's pipelines, each once: the modules with rays twice, the second for a scene with something translucent.
struct Made {
  Module module;
  std::string entry;
};
const std::vector<Made>& made(Form form) {
  static const auto list = [](Form f) {
    std::vector<Made> out;
    for (const Step& s : steps(f))
      if (s.kind == gpu::PassKind::Compute && std::ranges::none_of(out, [&](const Made& m) { return m.entry == s.entry; })) out.push_back({s.module, s.entry});
    return out;
  };
  static const std::array<std::vector<Made>, 3> all{list(Form::Key), list(Form::Front), list(Form::Frame)};
  return all[U(form)];
}

SlotRef slot(Of what, bool key) {
  switch (what) {
    case Of::K: return SlotRef::input(Seen, 0, view3d::SurfacesK);
    case Of::S: return SlotRef::input(Seen, 0, view3d::SurfacesS);
    case Of::More: return SlotRef::input(Seen, 0, view3d::SurfacesMore);
    case Of::Others: return SlotRef::input(Seen, 0, view3d::SurfacesRest);
    case Of::Scene: return SlotRef::input(Scenes, 0);
    case Of::Light: return SlotRef::output(graph::Port::Main, key ? U(KeyLightPart) : U(view3d::AroundLightPart));
    case Of::OpenA: return SlotRef::output(graph::Port::Main, key ? U(KeyA) : U(view3d::AroundA));
    case Of::OpenB: return SlotRef::output(graph::Port::Main, key ? U(KeyB) : U(view3d::AroundB));
    case Of::Rest: return SlotRef::output(graph::Port::Main, view3d::AroundRest);
    case Of::KeptK: return SlotRef::output(graph::Port::Main, KeyK);
    case Of::KeptRest: return SlotRef::output(graph::Port::Main, KeyRest);
    default: return SlotRef::own(U(what));
  }
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  const NodeShape& n = nodes.front();
  const Form form = form_of(n);
  const bool key = form == Form::Key;
  Fragment f;
  f.cpu = true;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles"}, {"own"}, {"work"}, {"edge"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  if (form == Form::Frame) f.slots.insert(f.slots.end(), {{"from", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"doubts"}});
  for (const Step& s : steps(form)) {
    PassTemplate p;
    p.name = std::string(name_of(form)) + s.name, p.kind = s.kind;
    if (s.module == Module::Take) p.table = U(Of::Table);
    const U stage = s.kind == gpu::PassKind::Compute ? gpu::kStageCompute : gpu::kStageCopy;
    for (const Used& u : s.uses) {
      const U stages = stage | (u.sizes ? U(gpu::kStageIndirect) : 0u);
      if (u.what == Of::KeyViews) {
        for (U e = 0; e < n.inputs[Keys].size(); ++e)
          if (n.inputs[Keys][e].first_same == e)
            for (const U part : {KeyK, KeyLightPart, KeyA, KeyB, KeyRest}) p.uses.push_back({SlotRef::input(Keys, std::int32_t(e), part), u.access, stages});
        continue;
      }
      if (u.what == Of::Copies) {
        if (!n.inputs[Copied].empty()) p.uses.push_back({SlotRef::input(Copied), u.access, stages});
        for (U e = 0; e < n.inputs[CopiedRows].size(); ++e) p.uses.push_back({SlotRef::input(CopiedRows, std::int32_t(e)), u.access, stages});
        continue;
      }
      if (u.what == Of::Now) {
        if (n.inputs[Now].empty()) continue;
        for (const U part : {view3d::AroundLightPart, view3d::AroundA, view3d::AroundB, view3d::AroundRest}) p.uses.push_back({SlotRef::input(Now, 0, part), u.access, stages});
        if (n.inputs[NowSeen].empty()) continue;  // the view's own
        for (const U part : {view3d::SurfacesK, view3d::SurfacesMore, view3d::SurfacesRest}) p.uses.push_back({SlotRef::input(NowSeen, 0, part), u.access, stages});
        continue;
      }
      p.uses.push_back({slot(u.what, key), u.access, stages});
    }
    f.passes.push_back(std::move(p));
  }
  f.judged = {{key ? "key light" : form == Form::Front ? "sky now" : "sky light", {U(Of::Report)}}};
  f.capacities = {"own", "rest"};
  return f;
}

// Surfaces that may ask for themselves, and records of the pixels' other surfaces. A frame that needs more is drawn again,
// so what was needed last gets a quarter more: the next key view needs about as much.
A roomier(A learned) { return learned + learned / 4; }
A own_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return (std::min(4 * pixels, c.learned[0] ? roomier(*c.learned[0]) : view3d::first_room(pixels, 4, 360)) + 63) / 64 * 64;
}
A rest_room(const SizeContext& c) {
  // Of see-through ones too the surfaces' records are those of the whole view.
  const A by = form_of(*c.nodes[0]) == Form::Front ? now_by(*c.nodes[0]) : 1, pixels = A(c.width) * c.height * by * by;
  return std::min(3 * pixels, c.learned[1] ? roomier(*c.learned[1]) : view3d::first_rest(pixels));
}
// Of a frame's key views.
std::array<U, 2> key_size(const void* frame, const Node& n) {
  const auto& regions = regions::FrameContext::from(frame);
  const U divide = n.params[kDivide].u;
  return {(regions.width() + divide - 1) / divide, (regions.height() + divide - 1) / divide};
}
A key_pixels(const void* frame, const Node& n) { return A(key_size(frame, n)[0]) * key_size(frame, n)[1]; }
// The words before a key view's other surfaces: a place for each pixel.
A places(const SizeContext& c) { return (A(c.width) * c.height + 3) / 4 * 4; }
std::vector<std::vector<A>> outputs(const SizeContext& c) {
  if (form_of(*c.nodes[0]) == Form::Key) return {{0, 0, 0, 0, (places(c) + kKeptWords * rest_room(c)) * 4}};
  return {{0, 0, 0, rest_room(c) * view3d::kAroundBytes}};
}

const view3d::FrameData& view_of(const void* frame) {
  const auto& view = regions::FrameContext::from(frame).producers.view;
  if (!view) throw std::invalid_argument("sky: the frame context holds no view");
  return *view;
}

// What a node's view has beside the frame's picture, on each side: engine.surfaces.wide's.
U margin_of(const Node& n, U width, const view3d::FrameData& view) {
  const Form form = form_of(n);
  if (form == Form::Key) return 0;
  const U by = form == Form::Front ? now_by(n) : 1, own = (view.width + by - 1) / by;
  return width < own ? 0 : (width - own) * by / 2;
}
constexpr std::size_t even(std::size_t words) { return (words + 3) / 4 * 4; }  // what is read in fours begins at one
// Whose rows the copies of a frame have in its key views, each once: the elements of its port CopiedRows.
std::vector<std::shared_ptr<const eval::RowWork>> works_there(std::span<const CopiedIn> all) {
  std::vector<std::shared_ptr<const eval::RowWork>> out;
  for (const CopiedIn& c : all)
    if (std::ranges::none_of(out, [&](const auto& w) { return w->hash == c.rows->hash; })) out.push_back(c.rows);
  return out;
}
bool thens(const Node& n) { return form_of(n) == Form::Frame && !n.inputs[Keys].empty(); }
bool carries(const Node& n, const scene::Scene3& s) {
  return form_of(n) == Form::Frame && !n.inputs[Now].empty() && shadows::moved(s, n.params[kStep].u, n.params[kFrom].u);
}

}  // namespace

std::size_t frame_bytes(const Node& n, const view3d::FrameData& view) {
  const auto& s = *view.source->scene3;
  const std::size_t chunks = form_of(n) == Form::Key ? 0 : even(view3d::chunk_draws(view).size());
  return sizeof(Frame) + 4 * chunks + (carries(n, s) ? 48 * s.draw_count : 0) + (thens(n) ? sizeof(Carried) * n.inputs[Keys].size() * s.draw_count + most_boxes(*view.source) : 0) + (n.params[kThrough].hash != ir::Hash{} ? taken_by(s).bytes() : 0);
}

namespace {

Sizes sizes(const SizeContext& c) {
  Sizes s;
  const A tiles = A((c.width + 7) / 8) * ((c.height + 7) / 8), own = own_room(c), rest = rest_room(c), pixels = A(c.width) * c.height;
  try {
    const auto& view = view_of(c.frame);
    const Node& n = *c.nodes[0];
    const Form form = form_of(n);
    const U margin = margin_of(n, c.width, view), by = form == Form::Front ? now_by(n) : 1;
    if (c.width != (view.width + 2 * margin + by - 1) / by || c.height != (view.height + 2 * margin + by - 1) / by) throw std::invalid_argument("sky: the node's data is of another size");
    if (form != Form::Key && (!view.source->around || (form == Form::Frame && view.source->around->keys.size() < n.inputs[Keys].size())))
      throw std::invalid_argument("sky: the frame's light from all round is not the node's");
    s.slots = {frame_bytes(n, view), kTilesHead + 3 * 4 * tiles, kOwnHead + 8 * own, 4 * 16 * (pixels + rest) + 4096,
               4 * A((c.width + 3) / 4) * ((c.height + 3) / 4), kReportBytes, sizeof(From) + (thens(n) ? copied_there(*view.source, n.params[kStep].u).size() * sizeof(CopiedThere) : 0), kOwnHead};
    s.slots.resize(c.fragment.slots.size());
  } catch (const std::exception& e) {
    s.error = e.what();
    return s;
  }
  if (c.dispatch_limit && tiles > c.dispatch_limit)
    s.error = "sky: " + std::to_string(tiles) + " tiles of 8 x 8, past the " + std::to_string(c.dispatch_limit) + " that one dispatch covers here";
  else if (own > UINT32_MAX / 2 - 8 || 4 * (pixels + rest) > UINT32_MAX)
    s.error = "sky: more surfaces than 32 bits count";
  else if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit)
    s.error = "sky: a slot exceeds the contiguous byte limit";
  return s;
}

ir::Hash hash_of(const void* data, std::size_t bytes) { return ir::blake3({static_cast<const std::uint8_t*>(data), bytes}); }

// By key views `w` by `h`.
void put_keys(const scene::Around& a, U w, U h, Frame& f) {
  f.keys = U(a.keys.size()), f.weight = a.weight;
  for (U k = 0; k < f.keys; ++k) f.key[k] = key_place(a.keys[k], w, h);
}
// What a frame's view of `step` reads beside its camera, the rooms and the points: all that its key covers by kValues,
// with the boxes of what moves (boxes_of) and where things are in the key views (carried, copied_there).
void put_values(const scene::FrameDescription& d, U step, bool whole, bool front, bool keys, Frame& f) {
  const scene::Around& a = *d.around;
  f.mask = moments_of(step, U(scene::scene3_steps(d)), whole);
  f.reach = a.reach;
  f.flags = front ? kFront : 0;
  if (!keys) return;
  const auto copied = [&](U draw) { return draw != scene::KeyView::kNotThere && d.scene3->draw(draw).copied; };
  if (std::ranges::any_of(a.moving, [&](const auto& m) { return copied(m.now.draw); }) || std::ranges::any_of(a.beside, [&](const auto& b) { return copied(b.draw); })) f.flags |= kLoose;
}

void record(RecordContext& c) {
  const Node& n = *c.nodes[0];
  const Form form = form_of(n);
  const bool key = form == Form::Key;
  const Step& s = steps(form)[c.template_index];
  if (s.kind == gpu::PassKind::Fill) {
    c.list.fill(c.pass, 0, s.uses[0].what == Of::Tiles ? kTilesHead : kOwnHead, 0);
    return;
  }
  if (s.kind == gpu::PassKind::Copy) {
    c.list.copy(c.pass, 0, 0, kReportBytes);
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
  const auto bytes_of = [&](const SlotRef& at) -> A {
    const U u = find(at);
    return u < c.tmpl.uses.size() ? c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + u].slot].bytes : 0;
  };
  std::memset(&p, 0, sizeof p);
  std::size_t bytes = 0;
  if (s.module == Module::Take) {
    const TableRow row = c.table(*e);
    From from{};
    from.linear = c.device.samplerHandle({});
    for (U k = 0; k < n.inputs[Keys].size(); ++k) {
      const std::int32_t at = first(Keys, k);
      from.key_k[k] = handle(SlotRef::input(Keys, at, KeyK)), from.key_light[k] = handle(SlotRef::input(Keys, at, KeyLightPart));
      from.key_a[k] = handle(SlotRef::input(Keys, at, KeyA)), from.key_b[k] = handle(SlotRef::input(Keys, at, KeyB));
      const SlotRef rest = SlotRef::input(Keys, at, KeyRest);
      from.key_rest[k] = address(rest), from.key_room[k] = U((bytes_of(rest) / 4 - (key_pixels(c.frame, n) + 3) / 4 * 4) / kKeptWords);
    }
    if (!n.inputs[Now].empty()) {
      const U seen = n.inputs[NowSeen].empty() ? U(Seen) : U(NowSeen);
      from.now_k = handle(SlotRef::input(seen, 0, view3d::SurfacesK)), from.now_more = handle(SlotRef::input(seen, 0, view3d::SurfacesMore));
      from.now_others = address(SlotRef::input(seen, 0, view3d::SurfacesRest));
      from.now_light = handle(SlotRef::input(Now, 0, view3d::AroundLightPart)), from.now_rest = address(SlotRef::input(Now, 0, view3d::AroundRest));
      from.now_a = handle(SlotRef::input(Now, 0, view3d::AroundA)), from.now_b = handle(SlotRef::input(Now, 0, view3d::AroundB));
      from.now_room = U(bytes_of(SlotRef::input(Now, 0, view3d::AroundRest)) / view3d::kAroundBytes), from.now_by = now_by(n);
    }
    from.draws = regions::FrameContext::from(c.frame).description->scene3->draw_count;
    if (!n.inputs[Copied].empty()) {
      const U then[]{n.params[kFrom].u};
      from.copies = address(SlotRef::input(Copied)), from.places = view3d::Copies::of_frame(c.frame, view_of(c.frame)).seen_at(n.params[kStep].u, then);
    }
    if (!row.bytes.empty()) {
      std::memcpy(row.bytes.data(), &from, sizeof from);
      if (thens(n)) {
        const auto there = copied_there(*view_of(c.frame).source, n.params[kStep].u);
        const auto works = works_there(there);
        for (std::size_t i = 0; i < there.size(); ++i) {
          CopiedThere to = there[i].there;
          const rows::Layout l = rows::layout_of(*there[i].rows);
          const A at = address(SlotRef::input(CopiedRows, std::int32_t(std::ranges::find(works, there[i].rows->hash, [](const auto& w) { return w->hash; }) - works.begin())));
          to.which = at + 4 * l.which, to.matrices = at + 4 * l.matrices;
          std::memcpy(row.bytes.data() + sizeof from + i * sizeof to, &to, sizeof to);
        }
      }
    }
    p.take = {a(Of::Values), a(Of::Tiles), a(Of::Own), a(Of::Work), a(Of::Edge), a(Of::Others), a(Of::Rest), h(Of::K), h(Of::S), h(Of::More), h(Of::Light), h(Of::OpenA), h(Of::OpenB), row.address, a(Of::Doubts)};
    bytes = sizeof(PushTake);
  } else if (s.module == Module::Keep) {
    p.keep = {a(Of::Values), 0, 0, a(Of::Work), 0, a(Of::Others), 0, h(Of::K), h(Of::S), h(Of::More), h(Of::Light), h(Of::OpenA), h(Of::OpenB), h(Of::KeptK), a(Of::KeptRest)};
    bytes = sizeof(PushKeep);
  } else {
    p.rays = {a(Of::Values), a(Of::Tiles), a(Of::Own), a(Of::Work), a(Of::Edge), a(Of::Others), a(Of::Rest), h(Of::K), h(Of::S), h(Of::More), h(Of::Light), h(Of::OpenA), h(Of::OpenB), h(Of::Scene)};
    if (s.over >= kOwnBand) p.rays.edge = (s.over - kOwnBand) / 16;
    if (key) p.rays.light = p.rays.a = p.rays.b = p.rays.rest = 0;
    bytes = sizeof(Push);
  }
  const bool glass = n.params[kThrough].hash != ir::Hash{};
  const auto& all = made(form);
  const std::size_t which = std::size_t(std::ranges::find(all, std::string(s.entry), &Made::entry) - all.begin());
  gpu::Pipeline* pipeline = c.pipelines[(glass ? all.size() : 0) + which];
  if (s.over >= kList) {
    U sizes = 0;
    for (std::size_t u = 0; u < c.tmpl.uses.size(); ++u)
      if (c.tmpl.uses[u].stages & gpu::kStageIndirect) sizes = c.uses[u].at(0);
    e->dispatchIndirect(pipeline, &p, bytes, sizes, s.over - kList);
  } else {
    const U over = s.over == kKnots ? 8 * apart_of(n) : s.over;
    e->dispatch(pipeline, &p, bytes, (c.width + over - 1) / over, (c.height + over - 1) / over);
  }
  e->end();
}

// The heads of the lists of those that ask for themselves: how many would have, the most of `rest` any pixel names, and
// how many of each there was room for.
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, 2> demand{}, given{};
  for (const auto& some : words) {
    std::array<U, kReportBytes / 4> w{};
    std::memcpy(w.data(), some.data(), kReportBytes);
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
  const U margin = margin_of(n, c.width, view);
  const auto camera = [&](U at) { return view3d::surface_camera(views[std::min<std::size_t>(at, views.size() - 1)], view.width, view.height, margin); };
  f.camera = camera(step), f.by = 1;
  if (form == Form::Key) {
    f.mask = (1u << kMoments) - 1, f.reach = n.params[kReach].f[0];
  } else {
    put_values(d, step, n.params[kWhole].u != 0, n.params[kAlone].u != 0, thens(n), f);
    if (form == Form::Frame && !n.inputs[Keys].empty()) {
      // The key views' sizes are their products'.
      const auto [w, h] = key_size(c.frame, n);
      put_keys(*d.around, w, h, f);
    }
  }
  const auto less = [&](const view3d::SurfaceCamera& of) {
    const U by = now_by(n);
    return every(by, of, (of.width + by - 1) / by, (of.height + by - 1) / by);
  };
  if (form == Form::Front) f.camera = less(f.camera), f.by = now_by(n), f.flags |= kParts;
  if (form == Form::Frame) f.apart = apart_of(n);
  if (form == Form::Frame && !n.inputs[Now].empty()) f.now = place_of(less(camera(n.params[kFrom].u)));
  // A veil's light counts by its opacity, and so does what is wrong with it.
  const float opacity = form == Form::Key ? 1 : n.params[kOpacity].f[0];
  f.rays = opacity < .5f ? std::min(quality.shared, 2u) : quality.shared;
  f.own = std::clamp(U(std::ceil(float(quality.own) * opacity)), std::min(4u, quality.own), quality.own);
  f.room = form == Form::Key ? U((c.sizes.output_bytes[0][KeyRest] / 4 - (A(view.width) * view.height + 3) / 4 * 4) / kKeptWords) : U(c.sizes.output_bytes[0][view3d::AroundRest] / view3d::kAroundBytes);
  f.list = U((c.sizes.slots[U(Of::Own)] - kOwnHead) / 8);
  put_points(f);
  std::byte* to = c.stream[0].data();
  std::vector<U> after;
  if (form != Form::Key) {
    after = view3d::chunk_draws(view);
  }
  after.resize(even(after.size()));
  if (carries(n, *d.scene3)) {
    f.carry = U(after.size());
    after.resize(after.size() + 12 * d.scene3->draw_count);
    shadows::put_carries(*d.scene3, step, n.params[kFrom].u, reinterpret_cast<std::byte*>(after.data() + f.carry));
  }
  if (thens(n)) {
    const auto boxes = boxes_of(d, step);
    f.boxes = U(boxes.size() / 3), f.box = U(after.size());
    const auto ways = ways_of(boxes);
    after.resize(after.size() + ways.size() * sizeof(MoverWay) / 4 + boxes.size() * sizeof(MoverBox) / 4);
    if (!boxes.empty()) {
      std::memcpy(after.data() + f.box, ways.data(), ways.size() * sizeof(MoverWay));
      std::memcpy(after.data() + f.box + ways.size() * sizeof(MoverWay) / 4, boxes.data(), boxes.size() * sizeof(MoverBox));
    }
    const auto there = carried(d, step);
    f.then = U(after.size());
    after.resize(after.size() + there.size() * sizeof(Carried) / 4);
    std::memcpy(after.data() + f.then, there.data(), there.size() * sizeof(Carried));
  }
  if (n.params[kThrough].hash != ir::Hash{}) {
    f.through = U(even(after.size()));
    after.resize(f.through);
    taken_by(*d.scene3).put(&view, to, sizeof f + after.size() * 4);
  }
  std::memcpy(to, &f, sizeof f);
  std::memcpy(to + sizeof f, after.data(), after.size() * 4);
}

namespace {

ir::Hash through_hash(const scene::Scene3& s) {
  return taken_by(s).hash;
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

Casting Casting::of(const std::shared_ptr<const scene::FrameDescription>& d, U steps, const std::function<std::size_t(const ir::Hash&)>& bytes) {
  const scene::Around& a = *d->around;
  Casting out;
  out.all = rays::Casters::of(d, steps, kMoments, {.bytes = bytes});
  if (!out.all) return out;
  for (const scene::KeyView& k : a.keys) out.keys.push_back(rays::Casters::of(k.seen, 1, kMoments, {.bytes = bytes}));
  // Of one in which nothing is in the way there is no scene to ask, and a frame does without them.
  if (std::ranges::any_of(out.keys, [](const auto& c) { return !c; })) out.keys.clear();
  return out;
}

Lit Lit::of(std::shared_ptr<const scene::FrameDescription> d, const ResolvedPreset& preset, const std::function<std::size_t(const ir::Hash&)>& bytes) {
  if (!d || !d->around) throw std::invalid_argument("sky: a frame that no light from all round falls on");
  const scene::Around& a = *d->around;
  if (a.keys.size() > kMostKeys || std::ranges::any_of(a.keys, [&](const scene::KeyView& k) { return k.draw.size() != d->scene3->draw_count; })) throw std::invalid_argument("sky: the frame's draws or key views are not what it says of them");
  Lit l;
  const auto& settings = *preset.table.settings;
  l.settings_ = settings, l.divide_ = divide_of(preset);
  Casting c = Casting::of(d, U(scene::scene3_steps(*d)), bytes);
  l.all_ = std::move(c.all);
  l.d_ = d;
  if (!l.all_) return l;
  if (scene::scene3_steps(*d) > kMoments)
    throw std::invalid_argument("sky: a shutter of " + std::to_string(scene::scene3_steps(*d)) + " plain steps, past the " + std::to_string(kMoments) + " moments that rays tell apart");
  for (std::size_t k = 0; k < c.keys.size(); ++k) l.keys_.push_back({a.keys[k].seen, std::move(c.keys[k]), {}, {}, {}, {}});
  return l;
}

std::optional<NodeRef> Lit::add(GraphBuilder& b, NodeRef surfaces, U step, bool whole, float opacity, bool nearest, const TodayRoots::FirstView* first, std::optional<NodeRef> copies) {
  if (!all_) return std::nullopt;
  if (!all_at_) all_at_ = rays::add_scene(b, *all_);
  const NodeRef all = *all_at_;
  const ir::Hash through = through_hash(*d_->scene3);
  const bool alone = nearest && !keys_.empty();
  // All that upload writes but the camera, which the surfaces' node has, and the rooms.
  const auto values = [&](bool of_frame) {
    Frame f{};
    const bool keys = of_frame && !alone && !keys_.empty();
    put_values(*d_, step, whole, alone, keys, f);
    std::vector<std::uint8_t> bytes;
    const auto take = [&](const auto& of) {
      const auto* at = reinterpret_cast<const std::uint8_t*>(of.data());
      bytes.insert(bytes.end(), at, at + of.size() * sizeof of[0]);
    };
    if (keys) put_keys(*d_->around, (settings_.output_width + divide_ - 1) / divide_, (settings_.output_height + divide_ - 1) / divide_, f);
    take(std::span(&f, 1));
    if (keys) {
      take(boxes_of(*d_, step)), take(carried(*d_, step));
      for (const CopiedIn& c : copied_there(*d_, step)) take(std::span(&c.there, 1));
    }
    return Value::of(hash_of(bytes.data(), bytes.size()));
  };
  // See-through surfaces, the first view's or a node of its own.
  std::optional<Front> now;
  if (alone && first)
    if (const auto it = now_.find(first->surfaces.index); it != now_.end()) now = it->second;
  const bool taken = now.has_value();
  if (alone && !now) {
    // A second name of the scene tells this kind of node from a key view's.
    now = Front{b.add(kSkyNow, {Value::of(through), Value::f32(d_->around->reach), values(false), Value::u32(step), Value::boolean(whole), Value::f32(opacity), Value::boolean(alone), Value::u32(divide_)},
                      {{Input::of(surfaces)}, {Input::of(all), Input::of(all)}}),
                surfaces, step};
    now_.emplace(surfaces.index, *now);
  }
  std::vector<Input> keys;
  for (Key& k : keys_) {
    if (alone) break;
    if (!k.light) {
      const auto twin = std::ranges::find_if(keys_, [&](const Key& o) { return o.light && o.seen->digest == k.seen->digest; });
      if (twin != keys_.end()) {
        k.formulas = twin->formulas, k.surfaces = twin->surfaces, k.scene = twin->scene, k.light = twin->light;
      } else {
        k.formulas = formula_surfaces(b, *k.seen->scene3);
        if (std::ranges::any_of(k.seen->scene3->runs, [](const auto& p) { return p.run->copied; }))
          k.formulas.push_back(Input::of(view3d::add_copies(b, *k.seen, (settings_.output_width + divide_ - 1) / divide_, (settings_.output_height + divide_ - 1) / divide_, 0)));
        k.surfaces = b.add(view3d::key_surfaces(divide_), {Value::of(k.seen->view->hash), Value::of(k.seen->scene3->hash), Value::u32(0)}, {k.formulas});
        k.scene = rays::add_scene(b, *k.casters);
        k.light = b.add(kKeyLight, {Value::of(through_hash(*k.seen->scene3)), Value::f32(d_->around->reach)},
                        {{Input::of(*k.surfaces)}, {Input::of(*k.scene)}});
      }
    }
    keys.push_back(Input::of(*k.light));
  }
  std::vector<Input> front, seen, copied, its_rows;
  if (!keys.empty() && std::ranges::any_of(d_->scene3->runs, [](const auto& p) { return p.run->copied; })) {
    if (!copies) throw std::invalid_argument("sky: copies, and no node that says where they are");
    copied.push_back(Input::of(*copies));
    for (const auto& w : works_there(copied_there(*d_, step))) its_rows.push_back(Input::of(b.add(rows::kKind, {Value::of(w->hash)})));
  }
  U from = step;
  ir::Hash places{};  // where each draw is, now and in the view taken from, which the two views' own keys leave out
  if (now) front.push_back(Input::of(now->light)), from = now->step;
  if (taken) {
    seen.push_back(Input::of(now->surfaces));
    if (shadows::moved(*d_->scene3, step, from)) {
      std::vector<float> rows(12 * d_->scene3->draw_count);
      shadows::put_carries(*d_->scene3, step, from, reinterpret_cast<std::byte*>(rows.data()));
      places = hash_of(rows.data(), rows.size() * 4);
      if (shadows::copies_moved(*d_->scene3, step, from)) {
        if (!copies) throw std::invalid_argument("sky: copies that move, and no node that says where");
        if (copied.empty()) copied.push_back(Input::of(*copies));
      }
    }
  }
  return b.add(kSkyLight,
               {Value::of(through), Value::f32(d_->around->reach), values(true), Value::u32(step), Value::boolean(whole), Value::f32(opacity), Value::boolean(alone), Value::u32(divide_),
                Value::u32(from), Value::of(places)},
               {{Input::of(surfaces)}, {Input::of(all)}, keys, front, seen, copied, its_rows});
}

Lit::Contexts Lit::contexts(const Graph& g, const std::shared_ptr<const view3d::FrameData>& view, const regions::ResourceFn& resources,
                            const std::shared_ptr<const exprnodes::Package>& formulas, const std::shared_ptr<const rows::FrameData>& rows, KeptViews& kept) const {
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
    regions::Producers data;
    data.view = view, data.rays = rays_of(all_, view), data.rows = rows;
    give(*all_at_, std::make_shared<const regions::FrameContext>(d_, settings_, resources, std::move(data)));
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
      data.rays = rays_of(k.casters, data.view), data.rows = rows;
      if (!data.view->view3d.list->copied.empty()) data.copies = view3d::Copies::of(data.view, 0);
      if (!k.formulas.empty()) data.expressions = exprnodes::FrameData::make(*k.seen, formulas);
      return std::make_shared<const regions::FrameContext>(k.seen, small, resources, std::move(data));
    });
    for (const NodeRef n : {*k.surfaces, *k.light}) out.emplace(hash_of_node(n), data);
    for (const Input& n : k.formulas) {
      out.emplace(hash_of_node(n.node), data);
      for (const auto& port : g.nodes()[g.resolved(n.node)].inputs)  // the rows that copies stand on
        for (const Input& part : port) out.emplace(g.nodes()[part.node.index].hash, data);
    }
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
  rows::ensure_form(r);
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_sky: " + error); };
  const auto texture = [](const char* name, gpu::Format format, const char* defined_by) {
    return Component{name, gpu::SlotKind::Texture, format, gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc, 0, gpu::Memory::Scratch, defined_by};
  };
  Component rest;
  rest.name = "rest", rest.kind = gpu::SlotKind::Bytes, rest.record_bytes = 4, rest.defined_by = "k";
  require(r.add_form({kKeyForm, {texture("k", gpu::Format::RG32Uint, ""), texture("light", gpu::Format::RGBA16Float, "k"),
                                 texture("open", gpu::Format::RGBA16Float, "k"), texture("open 2", gpu::Format::RGBA16Float, "k"), rest}, "", false}, &error));
  for (const Form form : {Form::Key, Form::Front, Form::Frame}) {
    const bool key = form == Form::Key;
    NodeKind k;
    k.id = key ? kKeyLight : form == Form::Front ? kSkyNow : kSkyLight;
    k.stage = Stage::Data;
    const auto port = [&](const char* name, bool list) {
      PortDecl p;
      p.name = name, p.list = list;
      return p;
    };
    PortDecl scenes = port("scenes", true);
    scenes.structure = Structure::Records;
    k.inputs = {port("surfaces", false), scenes};
    if (form == Form::Frame) k.inputs.insert(k.inputs.end(), {port("keys", true), port("now", true), port("now surfaces", true), port("copies", true), port("rows", true)});
    if (form == Form::Frame) k.inputs.end()[-1].structure = k.inputs.end()[-2].structure = Structure::Records, k.inputs.end()[-1].domain = Domain::Data;
    const auto param = [&](const char* name, ParamType type) {
      ParamDecl p;
      p.name = name, p.type = type;
      k.params.push_back(p);
    };
    param("through", ParamType::Hash), param("reach", ParamType::F32);
    if (!key) param("values", ParamType::Hash), param("step", ParamType::U32), param("whole", ParamType::Bool), param("opacity", ParamType::F32), param("alone", ParamType::Bool), param("divide", ParamType::U32);
    if (form == Form::Frame) param("from", ParamType::U32), param("places", ParamType::Hash);
    k.output = as_port(0);  // as large as the surfaces
    if (form == Form::Front)
      k.output = [as = as_port(0)](const TypeArgs& a) {
        ProductType t = as(a);
        Grid& of = t.raster.grid;
        const U by = kNowBy * a.params[kDivide].u;
        of = of.kind == Grid::Kind::Extent ? Grid::extent((of.width + by - 1) / by, (of.height + by - 1) / by) : Grid::frame(of.num, of.den * by);
        return t;
      };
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
      i.classes = {gpu::DeviceClass::VulkanCore};
      i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
      i.forms = {key ? kKeyForm : view3d::kAroundForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {rays::kSceneForm}}};
      if (form == Form::Frame)
        i.forms.inputs.insert(i.forms.inputs.end(), {{kKeyForm}, {view3d::kAroundForm}, {view3d::kSurfacesForm, view3d::kDrawnForm}, {view3d::kCopiesForm}, {rows::kForm}});
      auto& x = i.exec;
      x.modules = modules;
      for (const bool glass : {false, true})
        for (const Made& m : made(form))
          x.pipelines.push_back(gpu::ComputePipelineDesc{m.module != Module::Rays ? other : modules[glass], m.entry, name_of(form) + m.entry});
      x.plan = plan, x.outputs = outputs, x.sizes = sizes, x.record = record, x.judge = judge;
      x.cpu = [quality](const CpuContext& c) { put_frame(c, quality); };
      require(r.add_implementation(std::move(i), &error));
    }
    require(r.prefer(id, gpu::DeviceClass::VulkanCore, {group_of(key ? kKeyQuality : kQualities[0])}, &error));
  }
}

}  // namespace palladion::render::sky
