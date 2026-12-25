// A dense formula surface that changes, as structures over clusters (rays.h, kClusterRays), and the templates that they are
// filled from. How a tile of the grid becomes a cluster is shaders/rays/clusters.slang.
//
// Rays meet the same as in a structure of the surface's triangles: a cluster has a tile's triangles by the same corners in the
// same order. The templates are of a flat grid, so nothing of any frame is in them, and all tiles of one shape share one.
//
// Anything else that comes in runs of few triangles can be built so: a template a run where runs differ, each with as many
// triangles as it has, and a kernel that writes what csTiles does.
#include <array>
#include <cstring>

#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/exprnodes/layout.h"
#include "palladion/shaders/pld_rays_shaders.h"
#include "parts.h"

namespace palladion::render::rays {
namespace {

using U = std::uint32_t;
using A = std::uint64_t;

// clusters.slang's.
constexpr U kAcross = 8, kDown = 4, kShapes = kAcross * kDown, kTemplates = 2 * kShapes, kCorners = 6 * kShapes;
constexpr U kTriangles = 2 * kShapes, kPoints = (kAcross + 1) * (kDown + 1);
constexpr A kPlaces = 72 * kTemplates, kAsked = kPlaces + 8 * kTemplates, kIndices = kAsked + 32 * kTemplates,
            kApart = kIndices + 4 * kCorners * kTemplates, kFlat = kApart + 12 * kCorners * kShapes;
constexpr A kLists = 16;
constexpr U kCounted = 8;
struct State {  // what each cluster and each of a tile with holes has room for and takes, how many of the latter there is room for, and how many there are, by step
  U each, most, holed, most_holed, holes, pad[3], counted[kMoments];
};
static_assert(sizeof(State) == 4 * (kCounted + kMoments));

struct TemplatesPush {
  A named, told;
  U row, each, opaque, pad = 0;
};
struct TilesPush {
  A points, flags, indices, named, sizes, told, corners, state, at;
  U u, v, step, steps, holes, each, holed, under, each_template, pad = 0;
};
namespace layout = shaders::push::clusters;
static_assert(layout::gTemplates::size == sizeof(TemplatesPush) && layout::gTemplates::offset::opaque == offsetof(TemplatesPush, opaque));
static_assert(layout::gTiles::size == sizeof(TilesPush) && layout::gTiles::offset::at == offsetof(TilesPush, at) &&
              layout::gTiles::offset::eachTemplate == offsetof(TilesPush, each_template));
static_assert(sizeof(TilesPush) <= gpu::kPushBytes);

constexpr U kTold = gpu::kStageStructure | gpu::kStageIndirect;  // how a command reads what tells it what to make
constexpr U kKernel = gpu::kStageCompute;

Need clusters() {
  return {"clusters", [](const gpu::DeviceFacts& f) { return f.rays.clusters.enabled; }};
}

gpu::ClusterSizes measured(const gpu::Device* device, const gpu::ClusterDesc& d) {
  if (!device) throw std::invalid_argument("rays: a cluster's size is the device's to say, and the instance has none");
  gpu::ClusterSizes z = device->clusterSizes(d);
  if (!z.refusal.empty()) throw std::invalid_argument("rays: " + z.refusal);
  return z;
}

// `vertices` that a cluster names at most: of tiles whose triangles share their corners, or of all.
constexpr gpu::ClusterDesc filling(U count, U vertices = kCorners) {
  return {.work = gpu::ClusterWork::Fill, .count = count, .triangles = kTriangles, .vertices = vertices, .fastBuild = true};
}

// ---- The templates --------------------------------------------------------------------------------------------------

namespace templates {

constexpr gpu::ClusterDesc kMade{.work = gpu::ClusterWork::Templates, .count = kTemplates, .triangles = kTriangles, .vertices = kCorners};
constexpr A kSizes = 4 * (kTemplates + 2);

enum Slot : U { Named, Told, Scratch };

Fragment plan() {
  Fragment f;
  f.slots = {{"named", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"told"}, scratch()};
  f.slots[Named].recorded = true;
  const auto out = [](U component) { return SlotRef::output(Port::Main, component); };
  const auto own = [](U slot) { return SlotRef::own(slot); };
  f.passes = {pass("cluster_templates.name", kBuild, {use(own(Named), Read), use(out(0), Write)}),
              pass("cluster_templates.tell", gpu::PassKind::Compute, {use(own(Named), Read, kKernel), use(own(Told), Write, kKernel)}),
              pass("cluster_templates.build", kBuild, {use(own(Told), Read, kTold), use(out(0), ReadWrite), use(own(Scratch), Write)}),
              pass("cluster_templates.measure", kBuild, {use(own(Told), Read, kTold), use(out(0), Read), use(own(Scratch), Write), use(out(1), Write)}),
              pass("cluster_templates.most", gpu::PassKind::Compute, {use(out(1), ReadWrite, kKernel)})};
  return f;
}

Sizes sizes(const SizeContext& c) {
  return sized([&](Sizes& s) {
    const A flat = 12 * (A(kDown) * c.nodes[0]->params[0].u + kAcross + 1);
    s.slots = {8, kFlat + flat, std::max(measured(c.device, kMade).scratch, measured(c.device, filling(kTemplates)).measure)};
  });
}
std::vector<std::vector<std::uint64_t>> outputs(const SizeContext& c) {
  try {
    return {{kTemplates * measured(c.device, kMade).each, kSizes}};
  } catch (const std::exception&) {
    return {{256, kSizes}};
  }
}

void record(RecordContext& c) {
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto at = [&](U t) { return c.uses[t].at(0); };
  if (c.template_index == 4) {
    const A sizes = e->address(at(0));
    e->dispatch(c.pipelines[1], &sizes, sizeof sizes, 1);
    return e->end();
  }
  const A whole = c.sizes.output_bytes[0][0];
  const gpu::StructurePlace all{at(1), 0, whole, true};
  static constexpr gpu::ClusterDesc kFilled = filling(kTemplates);
  gpu::ClusterBuild b;
  b.records = gpu::BuildSource::slot(at(0));
  switch (c.template_index) {
    case 0: e->references({&all, 1}, at(0), 0); break;
    case 1: {
      const TemplatesPush p{e->address(at(0)), e->address(at(1)), c.nodes[0]->params[0].u, U(whole / kTemplates), c.nodes[0]->params[1].u};
      e->dispatch(c.pipelines[0], &p, sizeof p, (kTemplates + 31) / 32);
      break;
    }
    case 2:
      b.desc = &kMade, b.places = gpu::BuildSource::slot(at(0), kPlaces), b.into = {&all, 1}, b.scratch = at(2);
      e->buildClusters({&b, 1});
      break;
    default:
      b.desc = &kFilled, b.records.offset = kAsked, b.from = {&all, 1}, b.sizes = gpu::ClusterBuild::Sizes{at(3), 0}, b.scratch = at(2);
      e->buildClusters({&b, 1});
  }
  e->end();
}

}  // namespace templates

// ---- A surface's structures -----------------------------------------------------------------------------------------

namespace tiles {

// What a first frame has room for, of what only the card knows. How much a filled cluster takes is the driver's, which gives
// beforehand a bound of nearly twice that; and how many tiles have holes is the formula's. A frame that needs more is drawn again.
constexpr A kEach = 1920, kHoled = 3072, kHoles = 256;
enum Capacity : U { Holes, Each, Holed };

struct Way {
  Sheet s;
  exprnodes::StreamsLayout streams;
  std::vector<U> steps;
  U tiles = 0, holes = 0, each_template = 0;
  gpu::ClusterDesc fill, over;
  A each = 0, holed = 0;           // bytes for a cluster, and for one of a tile with holes
  A under = 0, structure = 0;      // a step's: the structure over them, which they follow, and all of it
  A scratch = 0, corners = 0;      // the corners: a step's
  // Of what tells the builds what to make (clusters.slang).
  A lists() const { return kLists; }
  A structures() const { return kLists + 16 * steps.size(); }
  A head() const { return structures() + 8 * steps.size(); }
  A places() const { return head() + 8 * steps.size() * tiles; }
  A records() const { return places() + 8 * steps.size() * tiles; }
  A told() const { return records() + 32 * steps.size() * tiles; }
};
// `learned`: by Capacity; as it is recorded, what the node was sized with.
Way way(const gpu::Device* device, const void* frame, const Node& n, std::span<const std::optional<std::uint64_t>> learned) {
  Way w;
  const std::vector<Sheet>& sheets = data_of(frame).sheets(n.params[0].hash)[0];
  w.s = sheets.at(0);
  w.streams = exprnodes::streams_layout(w.s.u, w.s.v, n.params[1].u);
  w.steps = moment_steps(n.params[1].u, n.params[2].u);
  w.tiles = ((w.s.u - 1 + kAcross - 1) / kAcross) * ((w.s.v - 1 + kDown - 1) / kDown);
  const U steps = U(w.steps.size());
  w.fill = filling(w.tiles * steps);
  w.over = {.work = gpu::ClusterWork::Bottom, .count = steps, .clusters = w.tiles, .fastBuild = true};
  const gpu::ClusterSizes fill = measured(device, w.fill), over = measured(device, w.over);
  const U align = device->facts().rays.clusters.clusterAlign;
  const auto room = [&](Capacity c, A first, A most) { return std::min(most, up(c < learned.size() && learned[c] ? *learned[c] : first, align)); };
  w.each = room(Each, kEach, measured(device, filling(w.tiles * steps, kPoints)).each);
  w.holed = room(Holed, kHoled, fill.each);
  w.holes = U(std::min<A>(w.tiles, Holes < learned.size() && learned[Holes] ? *learned[Holes] : kHoles));
  w.each_template = U(measured(device, templates::kMade).each);
  w.under = up(over.each, align);
  w.structure = up(w.under + w.tiles * w.each + w.holes * w.holed, 256);
  w.scratch = std::max(fill.scratch, over.scratch);
  w.corners = 12ull * kCorners * w.holes;
  if (w.under > ~0u || w.each > ~0u || w.holed > ~0u) throw std::length_error("rays: a surface of too many cells");
  return w;
}

enum Slot : U { Named, Told, Corners, Counted, Scratch, Report };
enum Pass : U { Clear, ClearTold, Name, Tell, Fill, Over, Say };

Fragment plan() {
  Fragment f;
  f.slots = {{"named", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"told"}, {"corners"}, {"counted"}, scratch(), {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  f.slots[Named].recorded = true;
  const auto own = [](U slot) { return SlotRef::own(slot); };
  const auto points = SlotRef::input(0), of = SlotRef::input(1, 0, 0), sizes = SlotRef::input(1, 0, 1), out = SlotRef::output();
  constexpr U copy = gpu::kStageCopy;
  f.passes = {pass("cluster_rays.clear", gpu::PassKind::Fill, {use(own(Counted), Write, copy)}),
              pass("cluster_rays.clear", gpu::PassKind::Fill, {use(own(Told), Write, copy)}),
              pass("cluster_rays.name", kBuild, {use(own(Named), Read), use(of, Read), use(out, Write)}),
              pass("cluster_rays.tell", gpu::PassKind::Compute,
                   {use(points, Read, kKernel), use(own(Named), Read, kKernel), use(sizes, Read, kKernel), use(own(Told), ReadWrite, kKernel), use(own(Corners), Write, kKernel),
                    use(own(Counted), ReadWrite, kKernel)}),
              pass("cluster_rays.fill", kBuild,
                   {use(own(Told), Read, kTold), use(out, ReadWrite), use(own(Scratch), Write), use(of, Read), use(points, Read), use(own(Corners), Read)}),
              pass("cluster_rays.over", kBuild, {use(own(Told), Read, kTold), use(out, ReadWrite), use(own(Scratch), Write)}),
              pass("cluster_rays.report", gpu::PassKind::Copy, {use(own(Counted), Read, copy), use(own(Report), Write, copy)})};
  f.judged = {{"cluster_rays", {Report}}};
  f.capacities = {"holes", "each", "holed"};
  return f;
}

Sizes sizes(const SizeContext& c) {
  return sized([&](Sizes& s) {
    const Way w = way(c.device, c.frame, *c.nodes[0], c.learned);
    s.slots = {16, w.told(), w.corners * w.steps.size(), sizeof(State), w.scratch, sizeof(State)};
    s.counts = {{"holes", w.holes, {}}, {"each", w.each, {}}, {"holed", w.holed, {}}};
    if (c.dispatch_limit && (A(w.tiles) + kGroup - 1) / kGroup > c.dispatch_limit)
      s.error = "rays: a surface of " + std::to_string(w.streams.cells) + " cells, past what one dispatch covers";
  });
}
std::vector<std::vector<std::uint64_t>> outputs(const SizeContext& c) {
  return laid_out([&] {
    const Way w = way(c.device, c.frame, *c.nodes[0], c.learned);
    return w.structure * w.steps.size();
  });
}

void record(RecordContext& c) {
  if (c.template_index == Clear) return void(c.list.fill(c.pass, 0, sizeof(State), 0));
  if (c.template_index == Say) return void(c.list.copy(c.pass, 0, 0, sizeof(State)));
  if (c.template_index == ClearTold) return void(c.list.fill(c.pass, 0, kLists + 24 * moment_steps(c.nodes[0]->params[1].u, c.nodes[0]->params[2].u).size(), 0));
  const std::array<std::optional<std::uint64_t>, 3> laid{c.sizes.counts[Holes].total, c.sizes.counts[Each].total, c.sizes.counts[Holed].total};
  const Way w = way(&c.device, c.frame, *c.nodes[0], laid);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto at = [&](U t) { return c.uses[t].at(0); };
  const gpu::StructurePlace own{at(c.template_index == Name ? 2 : 1), 0, w.structure * w.steps.size(), true};
  const auto templates = [&](U t) { return gpu::StructurePlace{at(t), 0, A(kTemplates) * w.each_template, true}; };
  const auto told = [&](A offset) { return gpu::BuildSource::slot(at(0), offset); };
  switch (c.template_index) {
    case Name: {
      const std::array both{templates(1), own};
      e->references(both, at(0), 0);
      break;
    }
    case Tell: {
      const A streams = e->address(at(0)) + w.s.offset;
      TilesPush p{};
      p.named = e->address(at(1)), p.sizes = e->address(at(2)), p.told = e->address(at(3)), p.state = e->address(at(5));
      p.u = w.s.u, p.v = w.s.v, p.steps = U(w.steps.size()), p.holes = w.holes, p.each = U(w.each), p.holed = U(w.holed), p.under = U(w.under);
      p.each_template = w.each_template;
      for (U k = 0; k < p.steps; ++k) {
        p.points = streams + w.streams.draw_offset(w.steps[k]);
        p.flags = streams + w.streams.flags_offset(w.steps[k]);
        p.indices = streams + w.streams.index_offset(w.steps[k]);
        p.corners = e->address(at(4)) + k * w.corners;
        p.at = k * w.structure, p.step = k;
        e->dispatch(c.pipelines[0], &p, sizeof p, (w.tiles + kGroup - 1) / kGroup);
      }
      break;
    }
    case Fill: {
      const gpu::StructurePlace of = templates(3);
      gpu::ClusterBuild b;
      b.desc = &w.fill, b.records = told(w.records()), b.count = told(0), b.places = told(w.places());
      b.into = {&own, 1}, b.from = {&of, 1}, b.scratch = at(2);
      e->buildClusters({&b, 1});
      break;
    }
    default: {
      gpu::ClusterBuild b;
      b.desc = &w.over, b.records = told(w.lists()), b.places = told(w.structures());
      b.into = {&own, 1}, b.from = {&own, 1}, b.scratch = at(2);
      e->buildClusters({&b, 1});
    }
  }
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  State s;
  std::memcpy(&s, words[0].data(), sizeof s);
  Judgement j;
  const auto hold = [&](Capacity c, A demand, A given) { demand > given ? j.overflowed(c, demand) : j.needed(c, demand); };
  hold(Holes, *std::ranges::max_element(s.counted), s.holes);
  hold(Each, s.most, s.each);
  hold(Holed, s.most_holed, s.holed);
  return j;
}

}  // namespace tiles
}  // namespace

void register_clusters(Registry& r) {
  const auto need = [](auto&& ok, const std::string& error) {
    if (!ok) throw std::logic_error("rays: " + error);
  };
  std::string error;
  {
    Component structures, sizes;
    structures.name = "templates", structures.kind = gpu::SlotKind::Structure;
    sizes.name = "sizes", sizes.kind = gpu::SlotKind::Bytes, sizes.record_bytes = 4;
    const bool added = r.add_form(Form{kTemplateForm, {structures, sizes}, ""}, &error);
    need(added, error);
  }
  const auto param = [](const char* name, ParamType type, bool shape = false) {
    ParamDecl p;
    p.name = name, p.type = type, p.shape = shape;
    return p;
  };
  PortDecl data;
  data.domain = Domain::Data, data.structure = Structure::Records;
  NodeKind made, surface;
  made.id = kClusterTemplates;
  made.params = {param("row", ParamType::U32), param("opaque", ParamType::Bool)};
  surface.id = kClusterRays;
  data.name = "surface", surface.inputs = {data};
  data.name = "templates", surface.inputs.push_back(data);
  surface.params = {param("sheets", ParamType::Hash), param("leaf_steps", ParamType::U32), param("moments", ParamType::U32), param("opaque", ParamType::Bool)};
  for (NodeKind* k : {&made, &surface}) {
    k->stage = Stage::Data;
    k->output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
    k->reuse = Reuse::Shared;
    const bool added = r.add_kind(std::move(*k), &error);
    need(added, error);
  }
  const auto module = shaders::clusters();
  {
    Implementation i;
    i.kind = kClusterTemplates, i.id = "cluster_templates";
    i.forms = {kTemplateForm, "", {}};
    i.exec.modules = {module};
    i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csTemplates", "rays.templates"}, gpu::ComputePipelineDesc{module, "csMost", "rays.most"}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) { return templates::plan(); };
    i.exec.sizes = templates::sizes, i.exec.outputs = templates::outputs, i.exec.record = templates::record;
    i.classes = {gpu::DeviceClass::VulkanCore}, i.needs = {rays(), clusters()};
    add(r, std::move(i));
  }
  {
    Implementation i;
    i.kind = kClusterRays, i.id = "cluster_rays";
    i.forms = {kPartForm, "", {{exprnodes::kForm}, {kTemplateForm}}};
    i.exec.modules = {module};
    i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csTiles", "rays.tiles"}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) { return tiles::plan(); };
    i.exec.sizes = tiles::sizes, i.exec.outputs = tiles::outputs, i.exec.record = tiles::record, i.exec.judge = tiles::judge;
    i.classes = {gpu::DeviceClass::VulkanCore}, i.needs = {rays(), clusters()};
    add(r, std::move(i));
  }
  for (const auto& [kind, id] : {std::pair{kClusterTemplates, "cluster_templates"}, {kClusterRays, "cluster_rays"}}) {
    const bool preferred = r.prefer(kind, gpu::DeviceClass::VulkanCore, {id}, &error);
    need(preferred, error);
  }
}

}  // namespace palladion::render::rays
