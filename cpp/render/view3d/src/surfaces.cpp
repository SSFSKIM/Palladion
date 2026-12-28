#include "palladion/render/view3d/surfaces.h"
#include "palladion/render/view3d/copies.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "formula_hits.h"
#include "id_step.h"
#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

// find_surfaces.slang's.
struct Find {
  Bytes shaded, pool, rest, left;
  U origin[2], end[2];
  U from, copies;
  Bytes ids, k, s, more;
};
static_assert(sizeof(Find) == shaders::push::find_surfaces::g::size && sizeof(Find) <= gpu::kPushBytes);
constexpr U kRecordWords = 4;

enum class Of { View, Drawn, Front, Under, Behind };  // which surfaces: engine.surfaces', the same with their raster, engine.surfaces.front's, engine.surfaces.under's, engine.surfaces.behind's
constexpr bool leaves_out(Of of) { return of == Of::Under || of == Of::Behind; }
enum Slot : U { Initial = id_step::kSlots, Pool, Report, Left };
constexpr U kOpen = 1, kNear = 2;  // a wide view's ports after engine.view3d's
template <class N>
bool opened(const N& node, bool front) { return node.inputs.size() > kOpen + front && !node.inputs[kOpen].empty(); }
// Whether a node of engine.surfaces.front is given the raster of what is opaque, in its last port.
template <class N>
bool given(const N& node, bool front) { return front && !node.inputs.back().empty(); }
enum Pass : U { Addresses, Numbers, Initialize, ClearLeft, FindSurfaces, FindLeft, Keep, FormulaPasses };
enum : U { FormulaSlots = Left + 1 };
// Whether its hits are moved onto the formulas: what lies in front keeps its triangles', as transparent things are shaded.
template <class N>
bool moves(const N& node, const FormulaHits* formulas) { return formulas && !node.inputs.at(0).empty(); }
constexpr U kFound = 2;  // of the last but one's uses, the first that they write

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc, Of of, const FormulaHits* formulas) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  Fragment f;
  f.cpu = true;
  f.slots = id_step::slots();
  f.slots.push_back({"initial", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  f.slots.push_back({"pool"});
  f.slots.push_back({"report", gpu::SlotKind::Bytes, gpu::Memory::Readback});
  f.slots.push_back({"left"});
  // The raster is the node's own, or part of what it gives.
  const auto raster = [of](U slot) { return of != Of::Drawn ? SlotRef::own(slot) : SlotRef::output(Port::Main, slot == id_step::kIds ? U(DrawnIds) : U(DrawnDepth)); };
  PassTemplate draw = id_step::pass(pc.device_class, nodes.front());
  for (auto& use : draw.uses)
    if (use.slot == SlotRef::own(id_step::kIds) || use.slot == SlotRef::own(raster_step::kDepth)) use.slot = raster(use.slot.index);
  const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
  PassTemplate find{"surfaces", gpu::PassKind::Compute, 0, Axis::None, {{raster(id_step::kIds), Read, cs}, {SlotRef::own(Left), ReadWrite, cs}}, {}, {}};
  for (const U component : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) find.uses.push_back({SlotRef::output(Port::Main, component), Write, cs});
  for (auto& use : id_step::uses(nodes.front())) find.uses.push_back(use);
  // Twice what an L4 took, raster included, for Classroom at 4K when one kernel did every pixel: 1.73 ms, which is 209 ps a
  // pixel. The second may have them all to do. A Mac's is provisional, ten times as much.
  find.cost = Cost{Cost::Fs::fs(20'000'000), {}, {{"pixels", Cost::Fs::fs((apple ? 10 : 1) * 400'000)}}};
  if (apple) find.cut = CutAxis{"rows", 1, std::nullopt};  // both
  PassTemplate left = find;
  left.name = "surfaces left";
  left.uses[1] = {SlotRef::own(Left), Read, apple ? cs : cs | gpu::kStageIndirect};
  for (U k = 0; k < 4; ++k) left.uses[kFound + k].access = ReadWrite;
  left.uses.push_back({SlotRef::own(Pool), ReadWrite, cs});
  find.cut = CutAxis{"rows", 1, std::nullopt};
  f.passes = {id_step::addresses_pass(nodes.front()), std::move(draw),
              {"initialize pool", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Initial), Read, copy}, {SlotRef::own(Pool), Write, copy}}, {}, {}},
              {"clear left", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Left), Write, copy}}, {}, {}},
              std::move(find), std::move(left),
              {"report", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Pool), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}}};
  if (given(nodes.front(), of == Of::Front)) f.passes[Numbers].uses.push_back({SlotRef::input(U(nodes.front().inputs.size() - 1), 0, DrawnDepth), Read, gpu::kStageFragment});
  else if (opened(nodes.front(), of == Of::Front)) f.passes[Numbers].uses.push_back({SlotRef::input(kOpen, 0, OpenTiles), Read, gpu::kStageIndirect | gpu::kStageVertex});
  if (leaves_out(of)) f.passes[Numbers].uses.push_back({SlotRef::input(kNear, 0, OpenNear), Read, gpu::kStageFragment});
  f.judged = {{"surfaces", {Report}}};
  f.capacities = {"rest"};
  if (moves(nodes.front(), formulas)) formulas->plan(f, nodes.front(), FormulaSlots);
  else f.passes[FindSurfaces].uses.push_back({SlotRef::output(Port::Main, SurfacesMoved), Write, cs});  // a word that nobody reads: who makes a product names all of it
  return f;
}

const FrameData& data_of(const void* frame) { return *regions::FrameContext::from(frame).producers.view; }
// What a node of engine.surfaces.front looks for.
template <class Context>
U class_of(const Context& c) { return c.nodes.front()->params.back().u; }
template <class Context>
ChunkRange front_of(const Context& c) { return data_of(c.frame).front(class_of(c)); }

// The records of the pixels' other surfaces: three a pixel at most.
Bytes rest_records(const SizeContext& c) {
  const Bytes pixels = Bytes(c.width) * c.height;
  return std::min(3 * pixels, c.learned[0].value_or(first_rest(pixels)));
}

Sizes sizes(const SizeContext& c, Of of, const FormulaHits* formulas) {
  Sizes s = id_step::sizes(c);
  if (!s.error.empty()) return s;
  s.slots[0] += sizeof(SurfaceCamera);
  for (int k = 0; k < 3; ++k) s.slots.push_back(sizeof(gpu::BumpCounterWords));
  s.slots.push_back(left_bytes(c.width, c.height));
  s.counts = raster_step::counts(c.frame, c.width, c.height);
  if (of == Of::Front) {
    auto& drawn = std::ranges::find(s.counts, "opaque", &Count::name)->total;
    drawn = (given(*c.nodes.front(), true) ? 0 : drawn) + (Bytes(front_of(c).count) << data_of(c.frame).triangle_ids().bits);
  }
  s.counts.push_back({"rows", c.height, 1});
  if (moves(*c.nodes.front(), formulas)) formulas->sizes(c, s, FormulaSlots);
  if (rest_records(c) > (UINT32_MAX - Bytes(gpu::kBumpInFlight) * 3 * kRecordWords) / kRecordWords)
    s.error = "a view's surfaces exceed guarded pool addressing";
  if (c.slot_bytes_limit && rest_records(c) * kRecordWords * 4 > c.slot_bytes_limit)
    s.error = "a view's surfaces need banding: a slot exceeds the contiguous byte limit";
  return s;
}

void upload(const CpuContext& c, Of of, const FormulaHits* formulas) {
  id_step::upload(c);
  if (moves(*c.nodes.front(), formulas)) formulas->upload(c, FormulaSlots);
  const auto& f = data_of(c.frame);
  const auto& steps = f.source->view->steps;
  const U k = c.nodes.front()->params[2].u;
  const SurfaceCamera camera = surface_camera(steps[std::min<std::size_t>(k, steps.size() - 1)], f.width, f.height, raster_step::target_of(f, c.width, c.height).margin);
  std::memcpy(c.stream[0].data() + sizeof(StepUniforms), &camera, sizeof camera);
  const gpu::BumpCounterWords pool{0, U(c.sizes.output_bytes[0][SurfacesRest] / 4), 0, 0};
  std::memcpy(c.stream[Initial].data(), &pool, sizeof pool);
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += sizeof camera + sizeof pool;
}

// `own`: the pipelines without the formulas'.
void record(RecordContext& c, Of of, const FormulaHits* formulas, U own) {
  if (c.template_index >= FormulaPasses) return formulas->record(c, FormulaHits::Pass(c.template_index - FormulaPasses), c.pipelines.subspan(own));
  switch (c.template_index) {
    case Addresses: return id_step::record_addresses(c, c.pipelines[0]);
    case Numbers: {
      const raster_step::Pipelines pipelines{c.pipelines[1], c.pipelines[3], c.pipelines[1]};
      if (leaves_out(of)) return id_step::record_under(c, pipelines, c.pipelines[4], of == Of::Behind ? std::optional(c.nodes.front()->params.back().f[0]) : std::nullopt);
      if (given(*c.nodes.front(), of == Of::Front)) {
        const auto over = c.pipelines.first(own).last(3);
        return id_step::record_over(c, {over[0], over[1], over[0]}, class_of(c));
      }
      return id_step::record(c, pipelines, of == Of::Front ? std::optional(class_of(c)) : std::nullopt, of == Of::Drawn, opened(*c.nodes.front(), of == Of::Front) ? c.pipelines[4] : nullptr);
    }
    case Initialize:
    case Keep: c.list.copy(c.pass, 0, 0, sizeof(gpu::BumpCounterWords)); return;
    case ClearLeft: c.list.fill(c.pass, 0, kLeftHead, 0); return;
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  const auto out = [&](U component) { return c.uses[kFound + component][0]; };
  const bool left = c.template_index == FindLeft;
  const bool whole = left && !c.tmpl.cut;  // by one indirect dispatch
  const U begin = whole ? 0 : U(c.chunk.begin), end = whole ? c.height : U(c.chunk.end), pool = c.uses.back()[0];
  if (left) e->bump({pool, 0, U(c.sizes.output_bytes[0][SurfacesRest] / 4), 3 * kRecordWords, 0, gpu::BumpForm::Guarded});
  U from = 1;  // the first number that it looks for
  U copies = 1;  // and of the copies' numbers
  if (of == Of::Front) {
    const auto& f = data_of(c.frame);
    const U bits = f.triangle_ids().bits;
    from = front_of(c).count ? (front_of(c).first << bits) + 1 : UINT32_MAX;
    using Kind = DrawList::Copied::Kind;
    copies = f.front_copies(class_of(c)) ? ((f.chunk_count() + Copies::of_frame(c.frame, f).head.first_chunk[U(class_of(c) == kFrontGlass ? Kind::Glass : Kind::Fading)]) << bits) + 1 : UINT32_MAX;
  }
  const Find push{e->address(c.uses[kFound + 4][0]), left ? e->address(pool) : 0, e->address(out(SurfacesRest)), e->address(c.uses[1][0]), {0, begin}, {c.width, end}, from, copies,
                  e->handle(c.uses[0][0]), e->handle(out(SurfacesK)), e->handle(out(SurfacesS)), e->handle(out(SurfacesMore))};
  if (whole) e->dispatchIndirect(c.pipelines[own - 1], &push, sizeof push, c.uses[1][0], 0);
  else if (left) e->dispatch(c.pipelines[own - 1], &push, sizeof push, (c.width + 63) / 64, end - begin);
  else e->dispatch(c.pipelines[2], &push, sizeof push, (c.width + 7) / 8, (end - begin + 7) / 8);
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  gpu::BumpCounterWords pool;
  if (!words.empty() && words[0].size() >= sizeof pool) std::memcpy(&pool, words[0].data(), sizeof pool);
  const Bytes demand = pool.demand(gpu::BumpForm::Guarded) / kRecordWords;
  if (!pool.capacity) j.exceeded("invalid report of a view's surfaces", 0, 1);
  else if (pool.overflowed(gpu::BumpForm::Guarded)) j.overflowed(0, demand);
  else j.needed(0, demand);
  return j;
}

}  // namespace

std::uint64_t first_room(std::uint64_t pixels, std::uint32_t part, std::uint32_t along) {
  return std::max<Bytes>({1, pixels / part, Bytes(along * std::sqrt(double(pixels)))});
}

std::vector<std::uint32_t> chunk_draws(const FrameData& f) {
  std::vector<U> out{f.triangle_ids().bits | U(f.set->chunks.size()) << 5};
  out.reserve(2 + f.set->chunks.size());
  for (const abi::Chunk& c : f.set->chunks) out.push_back(c.draw);
  out.push_back(f.source->scene3->draw_count);
  return out;
}

static double box_reach(const regions::Box& b) {
  double out = 0;
  for (int k = 0; k < 3; ++k) out = std::max({out, std::abs(double(b.lo[k])), std::abs(double(b.hi[k]))});
  return out;
}

std::vector<float> draw_starts(const FrameData& f, const SurfaceCamera& c, U step) {
  constexpr double kBits = 4. / (1 << 23), kAside = .1;  // surfaces.slang's rayBegins has the second
  const scene::Scene3& s = *f.source->scene3;
  std::vector<float> of(s.draw_count, 0.f);
  bool some = false;
  s.each_draw([&](U i, const scene::Draw3& d) {
    const scene::Mat4 m = seen_from(d.model.at(std::min<std::size_t>(step, d.model.size() - 1)), s.origin);
    regions::Box local;  // of a formula's surface and of copies the CPU knows where they stand alone
    local.lo.fill(0), local.hi.fill(0);
    if (d.kind == scene::Draw3::Kind::Mesh && !d.copied) local = f.mesh(i).bounds;
    double worth = 0, away = 0;
    for (int r = 0; r < 3; ++r) {
      double reach = std::abs(m[12 + r]), lo = m[12 + r], hi = lo;
      for (int k = 0; k < 3; ++k) {
        const double a = m[4 * k + r] * local.lo[k], b = m[4 * k + r] * local.hi[k];
        reach += std::max(std::abs(a), std::abs(b)), lo += std::min(a, b), hi += std::max(a, b);
      }
      worth = std::max(worth, kBits * reach);
      const double off = std::max({lo - c.origin[r], c.origin[r] - hi, 0.});
      away += off * off;
    }
    const bool unknown = d.kind != scene::Draw3::Kind::Mesh || d.copied;
    if (worth > kAside * c.pixel * (c.perspective == 0 ? 1 : unknown ? 0 : std::sqrt(away))) of[i] = float(reaches(d, box_reach(local)) >= kFarReaching ? -worth : worth), some = true;
  });
  if (!some) of.clear();
  return of;
}

std::vector<std::uint32_t> chunk_starts(const FrameData& f, const SurfaceCamera& c, U step) {
  std::vector<float> of = draw_starts(f, c, step);
  if (of.empty()) return {};
  of.push_back(0);  // a copies' chunk's
  std::vector<U> out = chunk_draws(f);
  const std::vector<U> draws = out;
  for (std::size_t k = 1; k < out.size(); ++k) out[k] = std::bit_cast<U>(of[out[k]]);
  out.insert(out.end(), draws.begin(), draws.end());
  return out;
}

namespace {
void add_kind(Registry& r, std::string id, Grid grid, Reuse reuse, bool wide = false, bool front = false) {
  const NodeKind* view = r.kind("engine.view3d");
  if (!view) throw std::logic_error("register_surfaces_kind: after the engine's kinds");
  NodeKind k;
  k.id = std::move(id);
  k.stage = Stage::Data;
  k.inputs = {view->inputs.at(0)};  // no pictures of cards
  k.params = view->params;
  Raster raster;
  raster.grid = grid;
  k.output = fixed({Domain::Data, Structure::PerPixel, Coverage::None, raster});
  if (wide) {
    for (const char* side : {"width", "height"}) {
      ParamDecl p;
      p.name = side, p.type = ParamType::U32, p.shape = true;
      k.params.push_back(p);
    }
    PortDecl open;
    open.name = "open", open.list = true;
    k.inputs.push_back(open);
    k.output = [raster](const TypeArgs& a) {
      ProductType t{Domain::Data, Structure::PerPixel, Coverage::None, raster};
      t.raster.grid = Grid::extent(a.params[3].u, a.params[4].u);
      return t;
    };
  }
  if (front) {
    ParamDecl p;
    p.name = "glass", p.type = ParamType::U32;
    k.params.push_back(p);
    PortDecl drawn;
    drawn.name = "drawn", drawn.list = true;
    k.inputs.push_back(drawn);
  }
  k.reuse = reuse;
  std::string error;
  if (!r.add_kind(std::move(k), &error)) throw std::logic_error("register_surfaces_kind: " + error);
}
}  // namespace

void register_surfaces_kind(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_surfaces_kind: " + error); };
  const auto texture = [](const char* name, gpu::Format format, const char* defined_by) {
    return Component{name, gpu::SlotKind::Texture, format, gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc, 0, gpu::Memory::Scratch, defined_by};
  };
  // `rest` lies in the order that the GPU's threads come in, which differs from run to run. So a form that keeps something
  // under Surface::index declares graph::Form::lies_as_inputs, and nothing kept from frame to frame may hold such an index
  // without the surfaces themselves beside it, as the sky's key views do. Lamps' shares or a still view that are to be kept
  // some day need places that follow from the picture alone first.
  Form found{kSurfacesForm,
             {texture("k", gpu::Format::RG32Uint, ""), texture("s", gpu::Format::RG32Uint, "k"), texture("more", gpu::Format::R32Uint, "k"),
              {"rest", gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, 16, gpu::Memory::Scratch, "k"},
              {"moved", gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, sizeof(U), gpu::Memory::Scratch, "k"}},
             "", false};
  require(r.add_form(found, &error));
  const auto target = [&](const char* name, gpu::Format format, U usage) {
    Component c{name, gpu::SlotKind::Texture, format, usage | gpu::kTexSampled};
    c.samples = 4;
    found.components.push_back(std::move(c));
  };
  found.id = kDrawnForm;
  target("ids", gpu::Format::R32Uint, gpu::kTexColorTarget), target("depth", gpu::Format::Depth32Float, gpu::kTexDepthTarget);
  require(r.add_form(std::move(found), &error));
  const auto cleared = [](const char* name, gpu::Format format) {  // where a view is not drawn
    return Component{name, gpu::SlotKind::Texture, format, gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc | gpu::kTexColorTarget};
  };
  const auto words = [](const char* name, U bytes) { return Component{name, gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, bytes}; };
  require(r.add_form({kOpenForm, {words("tiles", 4), cleared("near", gpu::Format::RG32Uint)}, "", false}, &error));
  require(r.add_form({kShutterForm, {words("tiles", 4), cleared("near", gpu::Format::RG32Uint), cleared("motion", gpu::Format::RG16Float), cleared("glass", gpu::Format::RG16Float),
                                     words("lists", 40), words("kinds", 4), words("queue", 4)}, "", false}, &error));
  require(r.add_form({kHiddenForm, {words("bits", 4)}, "", false}, &error));
  add_kind(r, kSurfaces, Grid::frame(), Reuse::Shared);
  add_kind(r, kDrawnSurfaces, Grid::frame(), Reuse::Frame);
  add_kind(r, kWideSurfaces, Grid::frame(), Reuse::Frame, true);
  add_kind(r, kWideDrawnSurfaces, Grid::frame(), Reuse::Frame, true);
  add_kind(r, kFrontSurfaces, Grid::frame(), Reuse::Shared, false, true);
  add_kind(r, kWideFrontSurfaces, Grid::frame(), Reuse::Frame, true, true);
}

std::string surfaces_implementation(gpu::DeviceClass cls) { return cls == gpu::DeviceClass::AppleTile ? "surfaces.ids.metal" : "surfaces.ids"; }

namespace {
void implement(Registry& r, std::string kind, Of of = Of::View, bool wide = false, const std::shared_ptr<const FormulaHits>& kernels = nullptr, bool apple = false) {
  static const auto tape = std::make_shared<const FormulaHits>(FormulaHits::tape());
  // A Mac shades a formula's surface as its triangles have it.
  const auto formulas = apple || of == Of::Front ? nullptr : kernels ? kernels : tape;
  ensure_surface_forms(r);
  Implementation i;
  std::string name = kind;
  i.kind = kind;
  const auto cls = apple ? gpu::DeviceClass::AppleTile : gpu::DeviceClass::VulkanCore;
  i.id = kernels ? "surfaces.ids.kernel" : surfaces_implementation(cls);
  if (formulas) i.group = kernels ? exprnodes::kKernelGroup : exprnodes::kTapeGroup;
  i.classes = {cls};
  i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
             {"4x sampled R32Uint", [](const auto& f) { return (f.msaa.sampledTargetR32Uint & 4) != 0; }},
             {"standard sample locations at 4x", [](const auto& f) { return f.msaa.standardSampleLocations; }}};
  i.forms = {of == Of::Drawn ? kDrawnForm : kSurfacesForm, "", {surface_forms()}};
  auto& x = i.exec;
  x.modules = {shaders::addresses(), shaders::view_ids(), shaders::find_surfaces()};
  x.pipelines = {id_step::addresses_pipeline(), id_step::pipeline("surfaces.view"),
                 gpu::ComputePipelineDesc{x.modules[2], "csFindSurfaces", "surfaces.find"}};
  if (wide) i.forms.inputs.push_back({kOpenForm, kShutterForm}), x.modules.push_back(shaders::view_open());
  if (leaves_out(of)) {
    i.forms.inputs.push_back({kOpenForm, kShutterForm});
    x.modules[1] = of == Of::Under ? shaders::view_ids_under() : shaders::view_ids_behind();
    x.pipelines[1] = of == Of::Under ? id_step::under_pipeline("surfaces.under") : id_step::behind_pipeline("surfaces.behind");
  }
  x.pipelines.push_back(raster_step::cut(std::get<gpu::RenderPipelineDesc>(x.pipelines[1])));
  if (wide) x.pipelines.push_back(id_step::open_pipeline("surfaces.open"));
  if (of == Of::Front) {
    i.forms.inputs.push_back({kDrawnForm}), x.modules.push_back(shaders::view_ids_over());
    const auto over = id_step::over_pipeline("surfaces.over");
    x.pipelines.push_back(over), x.pipelines.push_back(raster_step::cut(over));
  }
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[2], "csFindLeft", "surfaces.find.left"});
  x.plan = [of, formulas](std::span<const NodeShape> nodes, const PlanContext& pc) { return plan(nodes, pc, of, formulas.get()); };
  const U own = U(x.pipelines.size());
  if (formulas) {
    x.modules.insert(x.modules.end(), formulas->modules().begin(), formulas->modules().end());
    for (auto& p : formulas->pipelines()) x.pipelines.push_back(std::move(p));
  }
  x.outputs = [of, formulas](const SizeContext& c) {
    return std::vector<std::vector<Bytes>>{{0, 0, 0, rest_records(c) * 16, moves(*c.nodes.front(), formulas.get()) ? formulas->moved_bytes(c, rest_records(c)) : sizeof(U)}};
  };
  x.sizes = [of, formulas](const SizeContext& c) { return sizes(c, of, formulas.get()); };
  x.cpu = [of, formulas](const CpuContext& c) { upload(c, of, formulas.get()); };
  x.record = [of, formulas, own](RecordContext& c) { record(c, of, formulas.get(), own); };
  x.judge = judge;
  std::string error;
  bool ok = r.add_implementation(std::move(i), &error);
  if (!kernels) ok = ok && r.prefer(kind, cls, {formulas ? std::string(exprnodes::kTapeGroup) : surfaces_implementation(cls)}, &error);
  if (!ok) throw std::logic_error("register_surfaces: " + error);
  if (!kernels && !apple) implement(r, std::move(name), of, wide, nullptr, true);
}
}  // namespace

void register_surfaces(Registry& r) {
  implement(r, kSurfaces), implement(r, kDrawnSurfaces, Of::Drawn), implement(r, kWideSurfaces, Of::View, true), implement(r, kWideDrawnSurfaces, Of::Drawn, true);
  implement(r, kFrontSurfaces, Of::Front), implement(r, kWideFrontSurfaces, Of::Front, true);
}

void register_surfaces_kernels(Registry& r, const exprnodes::Package& package) {
  const auto kernels = std::make_shared<const FormulaHits>(FormulaHits::kernels(package));
  const auto add = [&](const std::string& kind, Of of, bool wide) {
    if (r.kind(kind)) implement(r, kind, of, wide, kernels);
  };
  add(kSurfaces, Of::View, false), add(kDrawnSurfaces, Of::Drawn, false), add(kWideSurfaces, Of::View, true), add(kWideDrawnSurfaces, Of::Drawn, true);
  add(kWideUnderSurfaces, Of::Under, true), add(kWideBehindSurfaces, Of::Behind, true);
  for (U k = 1; k <= kMostDivide; ++k) add(key_surfaces(k), Of::View, false);
}

void register_under_surfaces_kind(Registry& r, bool behind_too) {
  const NodeKind* wide = r.kind(kWideSurfaces);
  if (!wide) throw std::logic_error("register_under_surfaces_kind: after register_surfaces_kind");
  NodeKind k = *wide;
  k.id = kWideUnderSurfaces;
  k.inputs.at(kOpen).list = false;
  PortDecl near;
  near.name = "near";
  k.inputs.push_back(near);
  NodeKind behind = k;
  behind.id = kWideBehindSurfaces;
  ParamDecl apart;
  apart.name = "apart", apart.type = ParamType::F32;
  behind.params.push_back(apart);
  std::string error;
  if (!r.add_kind(std::move(k), &error) || (behind_too && !r.add_kind(std::move(behind), &error))) throw std::logic_error("register_under_surfaces_kind: " + error);
}
void register_under_surfaces(Registry& r) {
  implement(r, kWideUnderSurfaces, Of::Under, true);
  if (r.kind(kWideBehindSurfaces)) implement(r, kWideBehindSurfaces, Of::Behind, true);
}

std::string key_surfaces(U divide) { return kKeySurfaces + std::to_string(divide); }
void register_key_surfaces(Registry& r) {
  for (U k = 1; k <= kMostDivide; ++k) add_kind(r, key_surfaces(k), Grid::frame(1, k), Reuse::Frame), implement(r, key_surfaces(k));
}

}  // namespace palladion::render::view3d
