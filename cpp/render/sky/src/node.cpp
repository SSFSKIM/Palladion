#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "../../shadows/src/frame.h"
#include "frame.h"
#include "palladion/graph/neighbours.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/rays/parts.h"
#include "palladion/render/regions/context.h"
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

// `kReach` is below 0 where there is no sky, and only what stands within it is looked for.
// Parameters: of a key view's node the first two; of what moves without the last two; of a frame's all.
enum : U { kThrough, kReach, kValues, kStep, kWhole, kOpacity, kAlone, kDivide, kBy, kFrom, kPlaces };
enum Port : U { Seen, Scenes, Keys, Now, NowSeen, Copied, First, FirstSeen };  // a frame's has all, the others two

// around.slang's, by what a module is built for.
using Part = std::array<U, 2>;
struct Push {
  A frame, lists, own, work, edge, others, rest, light, a, b, k, s, more, scene, moving, still;  // a part: see record
};
struct PushKeep {
  A frame, lists, own, work, edge, others, rest, pixels, kept_rest, cells;
  Part part;
  A k, s, more;
};
struct PushTake {
  A frame, lists, own, work, edge, others, rest, from;
  Part part;
  A light, a, b, k, s, more;
};
struct From {  // a row of its pass's table
  A key_pixels[2], key_rest[2], key_cells[2], now_k, now_more, now_light, now_a, now_b, now_others, now_rest;
  U now_room, now_by, key_room[2];
  A copies;
  view3d::abi::CopiedPlaces places;
  U draws, pad;
  A knots, first_knots, first_k, first_more, first_light, first_a, first_b, first_others, first_rest;
  U first_room, pad1;
};
static_assert(sizeof(From) == 296 && offsetof(From, places) == 128);  // around.slang's placesOf
static_assert(sizeof(Push) == shaders::push::around::g::size && sizeof(PushKeep) == shaders::push::around_keep::g::size &&
              sizeof(PushTake) == shaders::push::around_take::g::size);
// around.slang's: a band of the surfaces that ask for themselves is a dispatch, and has its arguments in the head of `own`.
constexpr U kBands = 16, kFrameBands = 4;
constexpr A kTilesHead = 64, kReportBytes = 64, kOwnHead = kReportBytes + 16 * kBands, kWorkHead = 16;  // bytes
constexpr U kOwnCount = 4, kOwnRest = 5;     // words of the latter
constexpr U kCellSide = 4, kCellBytes = 2 * 32, kPixelBytes = 24;
constexpr U kKeptWords = 6;                  // of one of a key view's other surfaces

// The nodes' own slots, in this order, and what else a pass uses.
enum class Of : U { Values, Tiles, Own, Work, Edge, Report, Table, K, S, More, Others, Scene, Moving, Still, Light, OpenA, OpenB, Rest, Knots, Pixels, KeptRest, Cells, KeyViews, Now, First, Copies };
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
constexpr U kAsk = kList, kEdge = kList + 16, kNear = kList + 32, kMissing = kList + 32, kKnotsLeft = kList + 48, kLeft = kList;  // of `own` twice, and of `work`
constexpr U kOwnBand = kList + kReportBytes;  // and on, of `own`
constexpr U kKnots = 8 * view3d::kKnotsApart, kCells = 8 * kCellSide;  // `over`, of the knots
// Past so much from a knot to the next of what there is of a light, the pixels between look for themselves: what is left out is
// then a code at most in classroom and diorama, but for one pixel in 500.
constexpr float kFine = .04f;
Over over_of(const Step& s) { return s.over >= kList ? Over::List : s.over == 64 ? Over::Whole : Over::Rows; }

enum class Form : U { Key, Moving, Frame };  // of a node: a key view, what moves in a view, a frame's view
Form form_of(const NodeShape& n) { return n.inputs.size() > 2 ? Form::Frame : n.inputs[Scenes].size() > 1 ? Form::Moving : Form::Key; }
Form form_of(const Node& n) { return n.inputs.size() > 2 ? Form::Frame : n.inputs[Scenes].size() > 1 ? Form::Moving : Form::Key; }
U now_by(const Node& n) { return n.params[kBy].u; }  // of a frame's and of what moves
const char* name_of(Form f) { return f == Form::Key ? "key_light." : f == Form::Moving ? "sky_now." : "sky_light."; }

using Uses = std::vector<Used>;
Uses with(Uses a, const Uses& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}
// `held`: of a device that holds a dispatch to some milliseconds, which cuts its passes by what they may take and needs no bands.
std::vector<Step> make(Form form, bool held) {
  using enum Of;
  const Uses seen{{Values, Read}, {K, Read}, {S, Read}, {More, Read}, {Others, Read}};
  const bool key = form == Form::Key;
  // The product as it is while the frame is worked on, for what reads it beside the rays.
  const Uses knots = form == Form::Frame ? Uses{{Knots, Read}} : Uses{};
  const Uses has = key ? Uses{} : with(Uses{{Light, Read}, {OpenA, Read}, {OpenB, Read}, {Rest, Read}}, knots);
  const Uses lent = key ? Uses{} : with(Uses{{Light, Read}, {Rest, Read}}, knots);  // of it what tells an edge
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
    for (U band = 0; band < (held ? 1 : key ? kBands : kFrameBands); ++band)
      out.push_back({"own", own, Module::Rays, kOwnBand + 16 * band, with(with(seen, scenes), {{Own, Read, true}, {Work, ReadWrite}})});
    out.push_back({"across", across, Module::Rays, kNear, with(with(seen, has), {{Tiles, Read, true}, {Work, ReadWrite}, {Edge, Read}})});
    out.push_back({"down", down, Module::Rays, kEdge, with(with(seen, has), {{Tiles, Read, true}, {Work, ReadWrite}, {Edge, Read}})});
  };
  const auto settle = [&] {
    out.push_back({"settle", "csSettle", Module::Rays, kAsk, with(with(with(seen, opens), knots), {{Tiles, Read, true}, {Work, Read}, {Light, ReadWrite}, {Rest, ReadWrite}})});
  };
  clear();
  if (key) {
    ask("ask", "csAskAll", "csAloneAll", "csOwnAll", "csAcrossAll", "csDownAll", {{Scene, Read}});
    for (const auto& [name, entry] : {std::pair{"across far", "csAcrossFar"}, std::pair{"down far", "csDownFar"}})
      out.push_back({name, entry, Module::Rays, 8, with(seen, {{Work, ReadWrite}, {Edge, Read}})});
    out.push_back({"keep", "csKeep", Module::Keep, 8, with(seen, {{Work, Read}, {Pixels, Write}, {KeptRest, Write}})});
    out.push_back({"cells", "csCells", Module::Keep, kCells, {{Values, Read}, {Pixels, Read}, {Cells, Write}}});
    report();
    return out;
  }
  if (form == Form::Moving) {
    out.push_back({"near", "csNear", Module::Rays, 8, with(with(seen, opens), {{Tiles, ReadWrite}, {Own, ReadWrite}, {Edge, Write}, {Light, Write}, {Rest, Write}})});
    ask("ask", "csAskMoved", "csAlone", "csOwnMoved", "csAcross", "csDown", {{Scene, Read}, {Of::Moving, Read}, {Still, Read}});
  } else {
    out.push_back({"clear", "", {}, 0, {{Work, Write}}, gpu::PassKind::Fill});
    const Uses from{{Table, Read}, {KeyViews, Read}, {Of::Now, Read}, {Of::First, Read}, {Of::Copies, Read}}, written{{Light, ReadWrite}, {OpenA, ReadWrite}, {OpenB, ReadWrite}};
    out.push_back({"knots", "csKnots", Module::Take, kKnots, with(with(seen, from), {{Work, ReadWrite}, {Own, ReadWrite}, {Knots, Write}})});
    out.push_back({"knots left", "csKnotsLeft", Module::Take, kKnotsLeft, with(with(seen, from), {{Own, Read, true}, {Work, ReadWrite}, {Knots, Write}})});
    out.push_back({"apart", "csApart", Module::Take, 8, with(with(seen, opens), {{Tiles, ReadWrite}, {Own, ReadWrite}, {Edge, Write}, {Light, Write}, {Work, ReadWrite}, {Knots, ReadWrite}, {Table, Read}})});
    out.push_back({"missing", "csMissing", Module::Take, kMissing, with(with(with(seen, from), written), {{Own, Read, true}, {Tiles, ReadWrite}, {Edge, ReadWrite}, {Rest, Write}, {Work, ReadWrite}, {Knots, Read}})});
    out.push_back({"left", "csLeft", Module::Take, kLeft, with(with(with(seen, from), written), {{Tiles, ReadWrite}, {Edge, ReadWrite}, {Rest, Write}, {Work, Read, true}, {Knots, Read}})});
    ask("ask", "csAskFresh", "csAlone", "csOwnFresh", "csAcross", "csDown", {{Scene, Read}});
  }
  settle();
  report();
  return out;
}
const std::vector<Step>& steps(Form f, gpu::DeviceClass c) {
  static const auto all = [](bool held) { return std::array{make(Form::Key, held), make(Form::Moving, held), make(Form::Frame, held)}; };
  static const std::array<std::array<std::vector<Step>, 3>, 2> both{all(false), all(true)};
  return both[rays::parts::held(c)][U(f)];
}

// A kind's pipelines, each once: the modules with rays twice, the second for a scene with something translucent.
struct Made {
  Module module;
  std::string entry;
};
const std::vector<Made>& made(Form form) {
  static const auto list = [](Form f) {
    std::vector<Made> out;
    for (const Step& s : make(f, true))
      if (s.kind == gpu::PassKind::Compute && std::ranges::none_of(out, [&](const Made& m) { return m.entry == s.entry; })) out.push_back({s.module, s.entry});
    return out;
  };
  static const std::array<std::vector<Made>, 3> all{list(Form::Key), list(Form::Moving), list(Form::Frame)};
  return all[U(form)];
}

SlotRef slot(Of what) {
  switch (what) {
    case Of::K: return SlotRef::input(Seen, 0, view3d::SurfacesK);
    case Of::S: return SlotRef::input(Seen, 0, view3d::SurfacesS);
    case Of::More: return SlotRef::input(Seen, 0, view3d::SurfacesMore);
    case Of::Others: return SlotRef::input(Seen, 0, view3d::SurfacesRest);
    case Of::Scene: return SlotRef::input(Scenes, 0);
    case Of::Moving: return SlotRef::input(Scenes, 1);
    case Of::Still: return SlotRef::input(Scenes, 2);
    case Of::Light: return SlotRef::output(graph::Port::Main, view3d::AroundLightPart);
    case Of::OpenA: return SlotRef::output(graph::Port::Main, view3d::AroundA);
    case Of::OpenB: return SlotRef::output(graph::Port::Main, view3d::AroundB);
    case Of::Rest: return SlotRef::output(graph::Port::Main, view3d::AroundRest);
    case Of::Knots: return SlotRef::output(graph::Port::Main, view3d::AroundKnots);
    case Of::Pixels: return SlotRef::output(graph::Port::Main, KeyPixels);
    case Of::Cells: return SlotRef::output(graph::Port::Main, KeyCells);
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
  // Every node's first pass that uses it writes it whole, and none has a pool in it: a frame's nodes work one after another in
  // one room (at 4K 680 MB each).
  f.slots[U(Of::Work)].lifetime_local = true;
  if (form == Form::Frame) f.slots.push_back({"from", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  for (const Step& s : steps(form, pc.device_class)) {
    PassTemplate p;
    p.name = std::string(name_of(form)) + s.name, p.kind = s.kind;
    if (s.module == Module::Take) p.table = U(Of::Table);
    const U stage = s.kind == gpu::PassKind::Compute ? gpu::kStageCompute : gpu::kStageCopy;
    for (const Used& u : s.uses) {
      const U stages = stage | (u.sizes && !rays::parts::held(pc.device_class) ? U(gpu::kStageIndirect) : 0u);
      if (u.what == Of::KeyViews) {
        for (U e = 0; e < n.inputs[Keys].size(); ++e)
          if (n.inputs[Keys][e].first_same == e)
            for (const U part : {KeyPixels, KeyRest, KeyCells}) p.uses.push_back({SlotRef::input(Keys, std::int32_t(e), part), u.access, stages});
        continue;
      }
      if (u.what == Of::Copies) {
        if (!n.inputs[Copied].empty()) p.uses.push_back({SlotRef::input(Copied), u.access, stages});
        continue;
      }
      if (u.what == Of::First) {
        if (n.inputs[Port::First].empty()) continue;
        for (const U part : std::initializer_list<U>{view3d::AroundLightPart, view3d::AroundA, view3d::AroundB, view3d::AroundRest, view3d::AroundKnots}) p.uses.push_back({SlotRef::input(Port::First, 0, part), u.access, stages});
        if (!n.inputs[NowSeen].empty()) continue;  // the same view
        for (const U part : {view3d::SurfacesK, view3d::SurfacesMore, view3d::SurfacesRest}) p.uses.push_back({SlotRef::input(FirstSeen, 0, part), u.access, stages});
        continue;
      }
      if (u.what == Of::Now) {
        if (n.inputs[Now].empty()) continue;
        for (const U part : {view3d::AroundLightPart, view3d::AroundA, view3d::AroundB, view3d::AroundRest}) p.uses.push_back({SlotRef::input(Now, 0, part), u.access, stages});
        if (n.inputs[NowSeen].empty()) continue;  // the view's own
        for (const U part : {view3d::SurfacesK, view3d::SurfacesMore, view3d::SurfacesRest}) p.uses.push_back({SlotRef::input(NowSeen, 0, part), u.access, stages});
        continue;
      }
      if (u.what >= Of::Scene && u.what <= Of::Still)
        if (const U e = U(u.what) - U(Of::Scene); n.inputs[Scenes][e].first_same != e) continue;  // another's name for the same
      p.uses.push_back({slot(u.what), u.access, stages});
    }
    if (s.kind == gpu::PassKind::Compute) rays::parts::tell(p, pc.device_class, over_of(s));
    f.passes.push_back(std::move(p));
  }
  f.judged = {{key ? "key light" : form == Form::Moving ? "sky now" : "sky light", {U(Of::Report)}}};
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
  // Of what moves too the surfaces' records are those of the whole view.
  const A by = form_of(*c.nodes[0]) == Form::Moving ? now_by(*c.nodes[0]) : 1, pixels = A(c.width) * c.height * by * by;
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
A cells_of(A width, A height) { return ((width + kCellSide - 1) / kCellSide) * ((height + kCellSide - 1) / kCellSide); }
std::vector<std::vector<A>> outputs(const SizeContext& c) {
  if (form_of(*c.nodes[0]) == Form::Key) return {{cells_of(c.width, c.height) * kCellSide * kCellSide * kPixelBytes, (places(c) + kKeptWords * rest_room(c)) * 4, cells_of(c.width, c.height) * kCellBytes}};
  std::vector<A> out{0, 0, 0, rest_room(c) * view3d::kAroundBytes};
  if (form_of(*c.nodes[0]) == Form::Frame) out.push_back(view3d::knots_bytes(c.width, c.height));
  return {out};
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
  const U by = form == Form::Moving ? now_by(n) : 1, own = (view.width + by - 1) / by;
  return width < own ? 0 : (width - own) * by / 2;
}
constexpr std::size_t even(std::size_t words) { return (words + 3) / 4 * 4; }  // what is read in fours begins at one
// What moves in the shutter of a frame whose light is asked for over all of it (around.slang, moverOf): four words, the first
// where the rows begin; a word a draw, and one for all copies; and the rows of shadows::put_rows. Empty where nothing does.
constexpr U kShapes = 1u << 31;  // it is asked about as it stands at its step
std::vector<U> movers_of(const scene::FrameDescription& d, U step) {
  const shadows::Movers m = shadows::movers(d, step);
  if (!m.any) return {};
  std::vector<U> out(even(4 + d.scene3->draw_count + 1));
  const std::size_t rows = out.size();
  out[0] = U(rows);
  for (std::size_t k = 0; k < m.draws.size(); ++k) out[4 + m.draws[k]] = U(k + 1);
  for (const U i : m.shapes) out[4 + i] = kShapes;
  if (m.copies) out[4 + d.scene3->draw_count] = kShapes;
  out.resize(rows + 12 * kMoments * m.draws.size());
  shadows::put_rows(d, m, step, reinterpret_cast<std::byte*>(out.data() + rows));
  return out;
}
bool carries(const Node& n, const scene::Scene3& s) {
  return form_of(n) == Form::Frame && !n.inputs[Now].empty() && shadows::moved(s, n.params[kStep].u, n.params[kFrom].u);
}

}  // namespace

std::size_t frame_bytes(const Node& n, const view3d::FrameData& view) {
  const auto& s = *view.source->scene3;
  const std::size_t chunks = even(view3d::chunk_draws(view).size());
  const std::size_t moves = form_of(n) != Form::Key && n.params[kWhole].u ? movers_of(*view.source, n.params[kStep].u).size() : 0;
  return sizeof(Frame) + 4 * chunks * (form_of(n) == Form::Key ? 2 : 3) + 4 * moves + (carries(n, s) ? 48 * s.draw_count : 0) + (n.params[kThrough].hash != ir::Hash{} ? taken_by(s).bytes() : 0);
}

namespace {

Sizes sizes(const SizeContext& c, const Quality& quality) {
  Sizes s;
  const A tiles = A((c.width + 7) / 8) * ((c.height + 7) / 8), own = own_room(c), rest = rest_room(c), pixels = A(c.width) * c.height;
  try {
    const auto& view = view_of(c.frame);
    const Node& n = *c.nodes[0];
    const Form form = form_of(n);
    const U margin = margin_of(n, c.width, view), by = form == Form::Moving ? now_by(n) : 1;
    if (c.width != (view.width + 2 * margin + by - 1) / by || c.height != (view.height + 2 * margin + by - 1) / by) throw std::invalid_argument("sky: the node's data is of another size");
    if (form != Form::Key && (!view.source->around || (form == Form::Frame && view.source->around->keys.size() < n.inputs[Keys].size())))
      throw std::invalid_argument("sky: the frame's light from all round is not the node's");
    const A part = pixels / 8 + 1, room = (pixels + rest + part - 1) / part * part;  // by eighths: alike in all of a frame's nodes, so that they share it
    s.slots = {frame_bytes(n, view), kTilesHead + 3 * 4 * tiles, kOwnHead + 8 * own, 4 * 16 * room + 4096,
               4 * A((c.width + 3) / 4) * ((c.height + 3) / 4), kReportBytes, sizeof(From)};
    s.slots.resize(c.fragment.slots.size());
    using namespace rays::parts;
    const A across = (c.width + 7) / 8, down = (c.height + 7) / 8, ray = kRay * (n.params[kThrough].hash != ir::Hash{} ? 2 : 1);
    const auto say = [&](const char* pass, A many, A each) { count(s, std::string(name_of(form)) + pass, many, each); };
    // A surface that moves asks the whole scene and any other the two of its parts; what is near is a box a moving thing.
    if (form == Form::Key) say("ask", down, across * 64 * (kPixel + quality.shared * ray)), say("keep", down, across * 64 * kPixel), say("cells", (c.height + kCells - 1) / kCells, (c.width + kCells - 1) / kCells * 64 * 16 * kPixel);
    else say("ask", tiles, 64 * (kPixel + (form == Form::Moving ? 2 : 1) * quality.shared * ray)), say("settle", tiles, 64 * kPixel);
    if (form == Form::Moving) say("near", down, across * 64 * (kPixel + kPixel / 4 * view.source->scene3->draw_count));
    if (form == Form::Key) say("across far", down, across * 64 * kFiltered), say("down far", down, across * 64 * kFiltered);
    if (form == Form::Frame) {
      const A knots = (c.width + kKnots - 1) / kKnots * 64;  // of a row of groups
      say("knots", (c.height + kKnots - 1) / kKnots, knots * 2 * kPixel), say("knots left", (c.height + kKnots - 1) / kKnots * knots / 64, 64 * 2 * kPixel);
      say("apart", down, across * 64 * 2 * kPixel), say("missing", (pixels + rest + 63) / 64, 64 * 2 * kPixel), say("left", (pixels + rest + 63) / 64, 64 * 2 * kPixel);
    }
    say("edges", 1, tiles * kTile);
    say("own", own / 64, 64 * (kPixel + (form == Form::Moving ? 2 : 1) * quality.own * ray));
    say("alone", tiles, 64 * kFiltered), say("across", tiles, 64 * kFiltered), say("down", tiles, 64 * kFiltered);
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
// What a frame's view of `step` reads beside its camera, the rooms and the points: all that its key covers by kValues.
void put_values(const scene::FrameDescription& d, U step, bool whole, bool open, bool moved, Frame& f) {
  const scene::Around& a = *d.around;
  f.mask = moments_by(step, U(scene::scene3_steps(d)));
  f.reach = a.reach;
  f.flags = (moved ? kMoved : 0) | (open ? kOpen : 0) | (a.sky ? 0 : kNoSky) | (whole ? kOverShutter : 0);
  if (moved) {
    const auto boxes = boxes_at(d, step, whole);
    f.boxes = U(boxes.size());
    std::ranges::copy(boxes, f.box);
  }
}

void record(RecordContext& c) {
  const Node& n = *c.nodes[0];
  const Form form = form_of(n);
  const bool key = form == Form::Key;
  const Step& s = steps(form, c.device.deviceClass())[c.template_index];
  if (s.kind == gpu::PassKind::Fill) {
    c.list.fill(c.pass, 0, s.uses[0].what == Of::Own ? kOwnHead : s.uses[0].what == Of::Work ? kWorkHead : kTilesHead, 0);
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
  const auto a = [&](Of what) { return address(slot(what)); };
  const auto h = [&](Of what) { return handle(slot(what)); };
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
  const Over over = over_of(s);
  const Part part = rays::parts::part(c, over);
  if (s.module == Module::Take) {
    const TableRow row = c.table(*e);
    From from{};
    for (U k = 0; k < n.inputs[Keys].size(); ++k) {
      const std::int32_t at = first(Keys, k);
      from.key_pixels[k] = address(SlotRef::input(Keys, at, KeyPixels));
      const SlotRef rest = SlotRef::input(Keys, at, KeyRest);
      from.key_cells[k] = address(SlotRef::input(Keys, at, KeyCells));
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
    from.knots = a(Of::Knots);
    if (!n.inputs[Port::First].empty()) {
      const U seen = n.inputs[NowSeen].empty() ? U(FirstSeen) : U(NowSeen);
      from.first_k = handle(SlotRef::input(seen, 0, view3d::SurfacesK)), from.first_more = handle(SlotRef::input(seen, 0, view3d::SurfacesMore));
      from.first_others = address(SlotRef::input(seen, 0, view3d::SurfacesRest)), from.first_rest = address(SlotRef::input(Port::First, 0, view3d::AroundRest));
      from.first_knots = address(SlotRef::input(Port::First, 0, view3d::AroundKnots)), from.first_light = handle(SlotRef::input(Port::First, 0, view3d::AroundLightPart));
      from.first_a = handle(SlotRef::input(Port::First, 0, view3d::AroundA)), from.first_b = handle(SlotRef::input(Port::First, 0, view3d::AroundB));
      from.first_room = U(bytes_of(SlotRef::input(Port::First, 0, view3d::AroundRest)) / view3d::kAroundBytes);
    }
    from.draws = regions::FrameContext::from(c.frame).description->scene3->draw_count;
    if (!n.inputs[Copied].empty()) {
      const U then[]{n.params[kFrom].u};
      from.copies = address(SlotRef::input(Copied)), from.places = view3d::Copies::of_frame(c.frame, view_of(c.frame)).seen_at(n.params[kStep].u, then);
    }
    if (!row.bytes.empty()) std::memcpy(row.bytes.data(), &from, sizeof from);
    p.take = {a(Of::Values), a(Of::Tiles), a(Of::Own), a(Of::Work), a(Of::Edge), a(Of::Others), a(Of::Rest), row.address, part, h(Of::Light), h(Of::OpenA), h(Of::OpenB), h(Of::K), h(Of::S), h(Of::More)};
    bytes = sizeof(PushTake);
  } else if (s.module == Module::Keep) {
    p.keep = {a(Of::Values), 0, 0, a(Of::Work), 0, a(Of::Others), 0, a(Of::Pixels), a(Of::KeptRest), a(Of::Cells), part, h(Of::K), h(Of::S), h(Of::More)};
    bytes = sizeof(PushKeep);
  } else {
    p.rays = {a(Of::Values), a(Of::Tiles), a(Of::Own), a(Of::Work), a(Of::Edge), a(Of::Others), a(Of::Rest), h(Of::Light), h(Of::OpenA), h(Of::OpenB), h(Of::K), h(Of::S), h(Of::More), h(Of::Scene), 0, 0};
    if (n.inputs[Scenes].size() > 1)
      p.rays.moving = handle(SlotRef::input(Scenes, first(Scenes, 1))), p.rays.still = handle(SlotRef::input(Scenes, first(Scenes, 2)));
    if (s.over >= kOwnBand) p.rays.edge = (s.over - kOwnBand) / 16;
    if (key) p.rays.light = p.rays.a = p.rays.b = p.rays.rest = 0;
    if (over != Over::Whole) {  // a part's place (around.slang, inList)
      A& to = p.rays.b == 0 ? p.rays.b : p.rays.own == 0 ? p.rays.own : p.rays.work;
      if (to) throw std::logic_error("sky: a pass has no room for where its part begins");
      std::memcpy(&to, part.data(), sizeof to);
    }
    bytes = sizeof(Push);
  }
  const bool glass = n.params[kThrough].hash != ir::Hash{};
  const auto& all = made(form);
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
    f.mask = (1u << kMoments) - 1, f.reach = std::abs(n.params[kReach].f[0]), f.flags = n.params[kReach].f[0] < 0 ? kNoSky : 0;
  } else {
    const bool alone = n.params[kAlone].u != 0, open = form == Form::Frame && n.inputs[Keys].empty() && !alone && !d.around->keys.empty();
    put_values(d, step, n.params[kWhole].u != 0, open, form == Form::Moving || !n.inputs[Now].empty(), f);
    if (alone) f.flags |= kFront;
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
  if (form == Form::Moving) f.camera = less(f.camera), f.by = now_by(n), f.flags |= kParts;
  if (form == Form::Frame) f.flags |= kKnotted, f.fine = kFine;
  if (form == Form::Frame && !n.inputs[Now].empty()) f.now = place_of(less(camera(n.params[kFrom].u)));
  if (form == Form::Frame && !n.inputs[First].empty()) f.flags |= kFromFirst, f.first = place_of(camera(n.params[kFrom].u));
  // A veil's light counts by its opacity, and so does what is wrong with it.
  const float opacity = form == Form::Key ? 1 : n.params[kOpacity].f[0];
  f.rays = opacity < .5f ? std::min(quality.shared, 2u) : quality.shared;
  f.own = std::clamp(U(std::ceil(float(quality.own) * opacity)), std::min(4u, quality.own), quality.own);
  f.room = form == Form::Key ? U((c.sizes.output_bytes[0][KeyRest] / 4 - (A(view.width) * view.height + 3) / 4 * 4) / kKeptWords) : U(c.sizes.output_bytes[0][view3d::AroundRest] / view3d::kAroundBytes);
  f.list = U((c.sizes.slots[U(Of::Own)] - kOwnHead) / 8);
  put_points(f);
  if (n.params[kThrough].hash != ir::Hash{}) put_glass(view, f);
  std::byte* to = c.stream[0].data();
  std::vector<U> after;
  if (form != Form::Key) {
    after = view3d::chunk_draws(view);
    const auto moves = [&](U i, const scene::Draw3& w) { return w.domain == schema::RadiometricDomain::SceneReferred && !d.around->still[i]; };
    bool copies = false;  // the last word is all of theirs
    d.scene3->each_draw([&](U i, const scene::Draw3& w) { copies = copies || (w.copied && moves(i, w)); });
    if (copies) after.back() |= 1u << 31;
    for (std::size_t k = 1; k + 1 < after.size(); ++k)
      if (moves(after[k], d.scene3->draw(after[k]))) after[k] |= 1u << 31;
  }
  after.resize(even(after.size()));
  if (f.flags & kOverShutter)
    if (const std::vector<U> moves = movers_of(d, step); !moves.empty()) f.moves = U(after.size()), after.insert(after.end(), moves.begin(), moves.end());
  if (carries(n, *d.scene3)) {
    f.carry = U(after.size());
    after.resize(after.size() + 12 * d.scene3->draw_count);
    shadows::put_carries(*d.scene3, step, n.params[kFrom].u, reinterpret_cast<std::byte*>(after.data() + f.carry));
  }
  const auto& scale = form == Form::Moving ? camera(step) : f.camera;  // whose pixels the view's are
  if (const std::vector<U> starts = view3d::chunk_starts(view, scale, step); !starts.empty()) {
    f.starts = U(after.size()), after.insert(after.end(), starts.begin(), starts.end());
    after.resize(even(after.size()));
  }
  if (n.params[kThrough].hash != ir::Hash{}) {
    f.through = U(even(after.size()));
    after.resize(f.through);
    taken_by(*d.scene3).put(&view, step, to, sizeof f + after.size() * 4);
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
U divide_of(const ResolvedPreset& p, const char* kind) {
  const auto group = p.group(kind);
  const auto it = std::ranges::find_if(kQualities, [&](const Quality& q) { return group_of(q) == group; });
  const U lines = (it == std::end(kQualities) ? kQualities[0] : *it).lines, height = p.table.settings->output_height;
  if (!lines || height <= lines) return 1;
  const U under = height / lines;  // which of the two next to it, by the lines that it gives
  const U divide = double(height) / under - lines <= lines - double(height) / (under + 1) ? under : under + 1;
  return std::min(divide, view3d::kMostDivide);
}

Casting Casting::of(const std::shared_ptr<const scene::FrameDescription>& d, U steps, const std::function<std::size_t(const ir::Hash&)>& bytes,
                    const std::function<double(const ir::Hash&)>& reach, bool between) {
  const scene::Around& a = *d->around;
  // Copies are asked about as they stand at the view's step (movers_of), so they stand there for all of its rays.
  const auto of = [&](std::span<const std::uint8_t> only, bool at_each = false) { return rays::Casters::of(d, steps, kMoments, {.between = at_each, .copies = false, .veils = true, .only = only, .bytes = bytes, .reach = reach}); };
  Casting out;
  out.all = of({});
  if (!out.all) return out;
  between = between && steps > 1;
  out.asked = between ? of({}, true) : out.all;
  std::vector<std::uint8_t> moving(a.still.size());
  for (std::size_t i = 0; i < moving.size(); ++i) {
    moving[i] = !a.still[i];
    out.moves = out.moves || (moving[i] && d->scene3->draw(i).domain == schema::RadiometricDomain::SceneReferred);
  }
  out.still = out.moves ? of(a.still) : out.all;
  if (out.moves) out.moving = of(moving, between);
  if (out.still)
    for (const scene::KeyView& k : a.keys) out.keys.push_back(rays::Casters::of(k.seen, 1, kMoments, {.veils = true, .bytes = bytes, .reach = reach}));
  return out;
}

Lit Lit::of(std::shared_ptr<const scene::FrameDescription> d, const ResolvedPreset& preset, const std::function<std::size_t(const ir::Hash&)>& bytes,
            const std::function<double(const ir::Hash&)>& reach, bool between) {
  if (!d || !d->around) throw std::invalid_argument("sky: a frame that no light from all round falls on");
  const scene::Around& a = *d->around;
  if (a.still.size() != d->scene3->draw_count || a.keys.size() > kMostKeys) throw std::invalid_argument("sky: the frame's draws or key views are not what it says of them");
  Lit l;
  const auto& settings = *preset.table.settings;
  l.settings_ = settings, l.divide_ = divide_of(preset, kKeyLight), l.by_ = kNowBy * divide_of(preset, kSkyNow), l.beside_ = !preset.group(kRecord).empty();
  Casting c = Casting::of(d, U(scene::scene3_steps(*d)), bytes, reach, between);
  l.all_ = std::move(c.all), l.asked_ = std::move(c.asked), l.moving_ = std::move(c.moving), l.still_ = std::move(c.still), l.moved_ = c.moves;
  l.d_ = d;
  if (!l.all_) return l;
  if (scene::scene3_steps(*d) > kMoments)
    throw std::invalid_argument("sky: a shutter of " + std::to_string(scene::scene3_steps(*d)) + " plain steps, past the " + std::to_string(kMoments) + " moments that rays tell apart");
  for (std::size_t k = 0; k < c.keys.size(); ++k) l.keys_.push_back({a.keys[k].seen, std::move(c.keys[k]), {}, {}, {}, {}});
  return l;
}

std::optional<NodeRef> Lit::add(GraphBuilder& b, NodeRef surfaces, U step, bool whole, float opacity, bool nearest, const TodayRoots::FirstView* first, std::optional<NodeRef> copies) {
  if (!all_) return std::nullopt;
  if (!asked_at_) {
    if (asked_ == all_ && !all_at_) all_at_ = rays::add_scene(b, *all_);
    asked_at_ = asked_ == all_ ? all_at_ : rays::add_scene(b, *asked_);
  }
  const NodeRef all = *asked_at_;
  const ir::Hash through = through_hash(*d_->scene3);
  const bool alone = nearest && still_;
  // All that upload writes but the camera, which the surfaces' node has, and the rooms.
  const auto values = [&](bool of_frame) {
    Frame f{};
    put_values(*d_, step, whole, of_frame && !still_ && !d_->around->keys.empty(), moved_, f);
    if (of_frame && !alone && (still_ || d_->around->keys.empty()))
      put_keys(*d_->around, (settings_.output_width + divide_ - 1) / divide_, (settings_.output_height + divide_ - 1) / divide_, f);
    std::vector<std::uint8_t> bytes(sizeof f + d_->around->still.size());
    std::memcpy(bytes.data(), &f, sizeof f);
    std::ranges::copy(d_->around->still, bytes.begin() + sizeof f);
    if (whole) {
      const std::vector<U> moves = movers_of(*d_, step);
      const std::size_t from = bytes.size();
      bytes.resize(from + 4 * moves.size());
      if (!moves.empty()) std::memcpy(bytes.data() + from, moves.data(), 4 * moves.size());
    }
    return Value::of(hash_of(bytes.data(), bytes.size()));
  };
  // What moves, and see-through surfaces whether they do or not: the first view's, or a node of its own.
  std::optional<Moving> now;
  if ((moved_ || alone) && first)
    if (const auto it = now_.find(first->surfaces.index); it != now_.end()) now = it->second;
  const bool taken = now.has_value();
  if ((moved_ || alone) && !now) {
    if (moving_ && !moving_at_) moving_at_ = still_ ? rays::add_scene(b, *moving_) : all;
    if (still_ && !still_at_) still_at_ = moving_ ? rays::add_scene(b, *still_) : all;
    // Without one of the two nobody asks it.
    now = Moving{b.add(kSkyNow, {Value::of(through), Value::f32(d_->around->sky ? d_->around->reach : -d_->around->reach), values(false), Value::u32(step), Value::boolean(whole), Value::f32(opacity), Value::boolean(alone), Value::u32(divide_), Value::u32(by_)},
                       {{Input::of(surfaces)}, {Input::of(all), Input::of(moving_at_.value_or(all)), Input::of(still_at_.value_or(all))}}),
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
        k.light = b.add(kKeyLight, {Value::of(through_hash(*k.seen->scene3)), Value::f32(d_->around->sky ? d_->around->reach : -d_->around->reach)},
                        {{Input::of(*k.surfaces)}, {Input::of(*k.scene)}});
      }
    }
    keys.push_back(Input::of(*k.light));
  }
  // The first view of the shutter, whose light is of all of it, as this one's is.
  std::vector<Input> moving, seen, copied, lit, lit_seen;
  U from = step;
  if (first && whole && !alone && (!now || taken))
    if (const auto it = lit_.find(first->surfaces.index); it != lit_.end()) lit.push_back(Input::of(it->second)), lit_seen.push_back(Input::of(first->surfaces)), from = first->step;
  ir::Hash places{};  // where each draw is, now and in the view taken from, which the two views' own keys leave out
  if (now) moving.push_back(Input::of(now->light)), from = now->step;
  if (taken) {
    seen.push_back(Input::of(now->surfaces));
    if (shadows::moved(*d_->scene3, step, from)) {
      std::vector<float> rows(12 * d_->scene3->draw_count);
      shadows::put_carries(*d_->scene3, step, from, reinterpret_cast<std::byte*>(rows.data()));
      places = hash_of(rows.data(), rows.size() * 4);
      if (shadows::copies_moved(*d_->scene3, step, from)) {
        if (!copies) throw std::invalid_argument("sky: copies that move, and no node that says where");
        copied.push_back(Input::of(*copies));
      }
    }
  }
  const NodeRef light = b.add(kSkyLight,
               {Value::of(through), Value::f32(d_->around->sky ? d_->around->reach : -d_->around->reach), values(true), Value::u32(step), Value::boolean(whole), Value::f32(opacity), Value::boolean(alone), Value::u32(divide_),
                Value::u32(by_), Value::u32(from), Value::of(places)},
               {{Input::of(surfaces)}, {Input::of(all)}, keys, moving, seen, copied, lit, lit_seen});
  if (whole && !alone) lit_.emplace(surfaces.index, light);
  return light;
}

namespace {
std::shared_ptr<const rays::FrameData> rays_of(const std::shared_ptr<const rays::Casters>& casters, const std::shared_ptr<const view3d::FrameData>& data) {
  return std::make_shared<const rays::FrameData>(std::vector{casters}, data->residents(), [&](U draw) {
    const auto& m = data->mesh(draw);
    return rays::FrameData::Mesh{m, m.place};
  });
}
}  // namespace

std::shared_ptr<const rays::FrameData> Lit::around(const std::shared_ptr<const view3d::FrameData>& view) const { return record_ ? rays_of(all_, view) : nullptr; }

Lit::Contexts Lit::contexts(const Graph& g, const std::shared_ptr<const view3d::FrameData>& view, const regions::ResourceFn& resources,
                            const std::shared_ptr<const exprnodes::Package>& formulas, const std::shared_ptr<const rows::FrameData>& rows,
                            const std::shared_ptr<const package::FrameData>& shaders, const std::shared_ptr<const shapes::Residents>& samples, KeptViews& kept) const {
  Contexts out;
  const auto hash_of_node = [&](NodeRef n) { return g.nodes()[g.resolved(n)].hash; };
  // The meshes' and the formulas' own structures too: no lamp of the frame need cast anything, or the same things.
  const auto give = [&](NodeRef scene, const std::shared_ptr<const regions::FrameContext>& data) {
    const Node& n = g.nodes()[g.resolved(scene)];
    out.emplace(n.hash, data);
    for (const auto& port : n.inputs)
      for (const Input& part : port) {
        const Node& structures = g.nodes()[part.node.index];
        out.emplace(structures.hash, data);
        // What a mesh whose points are data over time is refitted from is made of points that no picture of it shows.
        if (structures.kind->id != rays::kPosedRays || !data->producers.shapes) continue;
        for (const Input& rest : structures.inputs[1]) {
          const Node& at = g.nodes()[rest.node.index];
          out.emplace(at.hash, data);
          for (const Input& points : at.inputs[0]) out.emplace(g.nodes()[points.node.index].hash, data);
        }
      }
  };
  if (asked_at_) {
    std::vector<std::pair<std::shared_ptr<const rays::Casters>, NodeRef>> own{{asked_, *asked_at_}};
    if (all_at_) own.emplace_back(all_, *all_at_);
    if (moving_ && still_) own.emplace_back(moving_, *moving_at_), own.emplace_back(still_, *still_at_);
    for (const auto& [casters, node] : own) {
      regions::Producers data;
      data.view = view, data.rays = rays_of(casters, view), data.rows = rows, data.shaders = shaders;
      if (samples) data.shapes = shapes::FrameData::make(*d_->scene3, samples);
      give(node, std::make_shared<const regions::FrameContext>(d_, settings_, resources, std::move(data)));
    }
  }
  for (const Key& k : keys_) {
    if (!k.light) continue;
    const bool shaped = samples && std::ranges::any_of(k.seen->scene3->runs, [](const auto& placed) { return placed.run->sampled; });
    // Of the frame's set of meshes too, whose places it holds.
    struct {
      ir::Hash seen;
      const void *residents, *formulas, *samples;
      U width, height, divide, pad;
    } what{k.seen->digest, view->residents().get(), formulas.get(), shaped ? samples->set().get() : nullptr, settings_.output_width, settings_.output_height, divide_, 0};
    const auto data = kept.get(hash_of(&what, sizeof what), [&] {
      schema::PresetSettingsT small = settings_;
      small.output_width = (small.output_width + divide_ - 1) / divide_, small.output_height = (small.output_height + divide_ - 1) / divide_;
      small.shutter_steps = 1;
      regions::Producers data;
      data.view = std::make_shared<const view3d::FrameData>(k.seen, small, resources, *view);
      data.rays = rays_of(k.casters, data.view), data.rows = rows, data.shaders = shaders;
      if (!data.view->view3d.list->copied.empty()) data.copies = view3d::Copies::of(data.view, 0);
      if (!k.formulas.empty()) data.expressions = exprnodes::FrameData::make(*k.seen, formulas);
      if (shaped) data.shapes = shapes::FrameData::make(*k.seen->scene3, samples);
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
  if (last_.size() == most_) last_.erase(last_.begin());
  last_.push_back({what, made});
  return made;
}

void register_sky(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_sky: " + error); };
  std::vector<Component> parts;
  for (const char* name : {"pixels", "rest", "cells"}) {
    Component c;
    c.name = name, c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4;
    if (!parts.empty()) c.defined_by = "pixels";
    parts.push_back(c);
  }
  require(r.add_form({kKeyForm, parts, "", false}, &error));
  for (const Form form : {Form::Key, Form::Moving, Form::Frame}) {
    const bool key = form == Form::Key;
    NodeKind k;
    k.id = key ? kKeyLight : form == Form::Moving ? kSkyNow : kSkyLight;
    k.stage = Stage::Data;
    const auto port = [&](const char* name, bool list) {
      PortDecl p;
      p.name = name, p.list = list;
      return p;
    };
    PortDecl scenes = port("scenes", true);
    scenes.structure = Structure::Records;
    k.inputs = {port("surfaces", false), scenes};
    if (form == Form::Frame) k.inputs.insert(k.inputs.end(), {port("keys", true), port("now", true), port("now surfaces", true), port("copies", true)});
    if (form == Form::Frame) k.inputs.back().structure = Structure::Records;
    if (form == Form::Frame) k.inputs.insert(k.inputs.end(), {port("first", true), port("first surfaces", true)});
    const auto param = [&](const char* name, ParamType type) {
      ParamDecl p;
      p.name = name, p.type = type;
      k.params.push_back(p);
    };
    param("through", ParamType::Hash), param("reach", ParamType::F32);
    if (!key) param("values", ParamType::Hash), param("step", ParamType::U32), param("whole", ParamType::Bool), param("opacity", ParamType::F32), param("alone", ParamType::Bool), param("divide", ParamType::U32), param("by", ParamType::U32);
    if (form == Form::Frame) param("from", ParamType::U32), param("places", ParamType::Hash);
    k.output = as_port(0);  // as large as the surfaces
    if (form == Form::Moving)
      k.output = [as = as_port(0)](const TypeArgs& a) {
        ProductType t = as(a);
        Grid& of = t.raster.grid;
        const U by = a.params[kBy].u;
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
      i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
      i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
      i.forms = {key ? kKeyForm : form == Form::Frame ? view3d::kKnottedForm : view3d::kAroundForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {rays::kSceneForm}}};
      if (form == Form::Frame) i.forms.inputs.insert(i.forms.inputs.end(), {{kKeyForm}, {view3d::kAroundForm}, {view3d::kSurfacesForm, view3d::kDrawnForm}, {view3d::kCopiesForm}, {view3d::kKnottedForm}, {view3d::kSurfacesForm, view3d::kDrawnForm}});
      auto& x = i.exec;
      x.modules = modules;
      for (const bool glass : {false, true})
        for (const Made& m : made(form))
          x.pipelines.push_back(gpu::ComputePipelineDesc{m.module != Module::Rays ? other : modules[glass], m.entry, name_of(form) + m.entry});
      x.plan = plan, x.outputs = outputs, x.sizes = [quality](const SizeContext& c) { return sizes(c, quality); }, x.record = record, x.judge = judge;
      x.cpu = [quality](const CpuContext& c) { put_frame(c, quality); };
      require(r.add_implementation(std::move(i), &error));
    }
    for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(id, cls, {group_of(key ? kKeyQuality : kQualities[0])}, &error));
  }
}

}  // namespace palladion::render::sky
