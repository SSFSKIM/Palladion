#include <algorithm>
#include <cstddef>
#include <cstring>
#include <span>
#include <limits>
#include <stdexcept>
#include <string>

#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/exprnodes/layout.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/form.h"
#include "palladion/shaders/pld_rays_shaders.h"

namespace palladion::render::rays {

using namespace graph;
void register_kinds(Registry&);  // casters.cpp

namespace {

using enum gpu::Access;
constexpr auto kBuild = gpu::PassKind::BuildStructures;
constexpr std::uint32_t kOn = gpu::kStageStructure;

struct PlacePush {
  std::uint64_t placed, structures, records;
  std::uint32_t count, pad = 0;
};
struct CopiesPush {
  std::uint64_t of, rows, structures, records, forms;
  std::uint32_t absent, count;
};
struct CornersPush {
  std::uint64_t points, indices, to, flags;
  std::uint32_t cells, row, fold, room;
};
struct FlatPush {
  std::uint64_t to;
  std::uint32_t cells, row, fold, pad;
};
namespace layout = shaders::push::scene;
static_assert(layout::gFlat::size == sizeof(FlatPush) && layout::gFlat::offset::cells == offsetof(FlatPush, cells) && layout::gFlat::offset::fold == offsetof(FlatPush, fold));
static_assert(layout::gPlace::size == sizeof(PlacePush) && layout::gPlace::offset::count == offsetof(PlacePush, count));
static_assert(layout::gCopies::size == sizeof(CopiesPush) && layout::gCopies::offset::records == offsetof(CopiesPush, records));
static_assert(layout::gCorners::size == sizeof(CornersPush) && layout::gCorners::offset::flags == offsetof(CornersPush, flags) &&
              layout::gCorners::offset::cells == offsetof(CornersPush, cells) && layout::gCorners::offset::fold == offsetof(CornersPush, fold));
constexpr std::uint32_t kGroup = 64, kFold = 32768;  // of a surface's cells: groups in a row

std::uint64_t up(std::uint64_t v, std::uint64_t to) { return (v + to - 1) / to * to; }

const FrameData& data_of(const void* frame) {
  const auto& data = regions::FrameContext::from(frame).producers.rays;
  if (!data) throw std::invalid_argument("rays: the frame context holds no casters (rays::FrameData)");
  return *data;
}

// What the device says a structure takes; throws where it cannot be built, by the device's reason.
gpu::StructureSizes measured(const gpu::Device* device, const gpu::StructureDesc& d) {
  if (!device) throw std::invalid_argument("rays: a structure's size is the device's to say, and the instance has none");
  const gpu::StructureSizes z = device->structureSizes(d);
  if (!z.refusal.empty()) throw std::invalid_argument("rays: " + z.refusal);
  return z;
}

// Every node here is one of works that go abreast (Fragment::abreast): a device builds many structures in little more than
// the time of the longest where nothing waits between them, and one by one in the sum of all.

// `f` as sizes: what it throws refuses the frame, by name.
template <class F>
Sizes sized(F&& f) {
  Sizes s;
  try {
    f(s);
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}
// As output sizes. A node that cannot be sized is laid out at the least a slot holds: its refusal is `sizes`' to give.
template <class F>
std::vector<std::vector<std::uint64_t>> laid_out(F&& f) {
  try {
    return {{f()}};
  } catch (const std::exception&) {
    return {{256}};
  }
}

SlotTemplate scratch() { return {"scratch"}; }
UseTemplate use(SlotRef s, gpu::Access a, std::uint32_t stage = kOn) { return {s, a, stage}; }
PassTemplate pass(const char* name, gpu::PassKind kind, std::vector<UseTemplate> uses, std::uint32_t flags = 0) {
  PassTemplate p;
  p.name = name;
  p.kind = kind;
  p.flags = flags;
  p.uses = std::move(uses);
  return p;
}

// A Mac holds each dispatch to a time of its own (Cost): per counted unit, before any was measured there, more than ten
// times what an L4 takes (0.7 ns an instance placed).
std::optional<Cost> cost(gpu::DeviceClass c, const char* count, std::uint32_t dispatches = 1) {
  if (c != gpu::DeviceClass::AppleTile) return std::nullopt;
  return Cost{Cost::Fs::fs(20'000'000'000), {}, {{count, Cost::Fs::fs(10'000'000)}}, dispatches};
}

Need rays() {
  return {"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }};
}

// ---- A mesh ---------------------------------------------------------------------------------------------------------
//
// Kept to the frame, it is built into its product and that is all. Published, its compacted size is worth having, and
// that is known only once it is built: so the first time it is published as built, and measured. The frame reads that one,
// and whoever stores it is told that made again it would be smaller. What a mesh's structure takes is learned by its node,
// and any later production of it is compacted at once. A ray meets the same in both.

namespace mesh {

enum Pass : std::uint32_t { Build, Compact, Measure, Room };
enum Slot : std::uint32_t { Scratch, Whole, Size, Said };

gpu::StructureDesc description(std::span<const FrameData::Mesh> meshes, const Node& n, bool compact) {
  gpu::StructureDesc d;
  d.triangles.reserve(meshes.size());
  for (const FrameData::Mesh& m : meshes) {
    gpu::TriangleDesc t;
    t.vertices = std::uint32_t(m.index_offset / 24);
    t.triangles = m.index_count / 3;
    t.stride = 24;
    t.opaque = n.params[1].u != 0;
    d.triangles.push_back(t);
  }
  d.compact = compact;
  return d;
}

// `published`: and of one mesh that stays, whose structure is found compact. Several, and a fleeting one, are as built.
Fragment plan(bool published) {
  Fragment f;
  f.slots = {scratch()};
  const auto out = SlotRef::output();
  if (!published) {
    f.abreast = true;
    f.passes = {pass("mesh_rays.build", kBuild, {use(SlotRef::own(Scratch), Write), use(out, Write)}, gpu::kPassBuildPinned)};
    return f;
  }
  f.slots.push_back({"whole", gpu::SlotKind::Structure});
  f.slots.push_back({"size", gpu::SlotKind::Bytes, gpu::Memory::Readback});
  f.slots.push_back({"room", gpu::SlotKind::Bytes, gpu::Memory::Readback});
  f.passes = {pass("mesh_rays.build", kBuild, {use(SlotRef::own(Scratch), Write), use(out, Write), use(SlotRef::own(Whole), Write)},
                   gpu::kPassBuildPinned),
              pass("mesh_rays.compact", kBuild, {use(SlotRef::own(Whole), Read), use(out, ReadWrite)}),
              pass("mesh_rays.measure", kBuild,
                   {use(SlotRef::own(Whole), Read), use(out, Read), use(SlotRef::own(Size), Write, gpu::kStageCopy)}),
              pass("mesh_rays.room", gpu::PassKind::Fill, {use(SlotRef::own(Said), Write, gpu::kStageCopy)})};
  f.judged = {{"mesh_rays.compacted", {Size, Said}}};
  f.capacities = {"compacted"};
  f.node_capacities = true;
  return f;
}

// What a production does. `room`, for its judge, in units of 256 bytes: what the product holds, with kFirst where a
// compacted one's size is yet to be found; kSettled where the product is as it will stay.
struct Way {
  gpu::StructureDesc desc;
  gpu::StructureSizes z;
  bool compact = false;
  std::uint64_t bytes = 0;  // the product's
  std::uint32_t room = 0;
};
constexpr std::uint32_t kSettled = ~0u, kFirst = 1u << 31;  // 512 GB

Way way(const gpu::Device* device, const FrameData& data, const Node& node, const Fragment& f,
        std::span<const std::optional<std::uint64_t>> learned, std::uint64_t laid = 0) {
  const bool published = !f.capacities.empty();
  Way w;
  w.desc = description(data.meshes(node.params[0].hash), node, published);
  w.z = measured(device, w.desc);
  const std::uint64_t whole = up(w.z.structure, 256);
  w.bytes = whole, w.room = kSettled;
  if (!published || whole <= kCompactFrom) return w;
  if (laid ? laid < whole : !learned.empty() && learned[0] && up(*learned[0], 256) < whole) {
    w.compact = true;
    w.bytes = laid ? laid : up(*learned[0], 256);
    w.room = std::uint32_t(w.bytes / 256);
  } else if (learned.empty() || !learned[0]) {
    w.room = kFirst | std::uint32_t(whole / 256);
  }
  return w;
}

Sizes sizes(const SizeContext& c) {
  return sized([&](Sizes& s) {
    const Way w = way(c.device, data_of(c.frame), *c.nodes[0], c.fragment, c.learned);
    s.slots = {w.z.build, w.compact ? up(w.z.structure, 256) : 256, 8, 4};
    s.slots.resize(c.fragment.slots.size());
    if (!c.fragment.capacities.empty()) s.counts = {{"room", w.room, {}}};
  });
}

std::vector<std::vector<std::uint64_t>> outputs(const SizeContext& c) {
  return laid_out([&] { return way(c.device, data_of(c.frame), *c.nodes[0], c.fragment, c.learned).bytes; });
}

void record(RecordContext& c) {
  const FrameData& data = data_of(c.frame);
  const Node& node = *c.nodes[0];
  const bool published = c.sizes.slots.size() > 1;
  const std::uint64_t laid = c.sizes.output_bytes[0][0];
  const std::span<const FrameData::Mesh> meshes = data.meshes(node.params[0].hash);
  const gpu::StructureDesc desc = description(meshes, node, published);
  const std::uint64_t whole = up(c.device.structureSizes(desc).structure, 256);
  const bool compact = published && c.sizes.slots[Whole] >= whole;
  if (c.template_index == Room) {
    c.list.fill(c.pass, 0, 4, std::uint32_t(c.sizes.counts[0].total));
    return;
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto at = [&](std::uint32_t t) { return c.uses[t].at(0); };
  switch (c.template_index) {
    case Build: {
      gpu::BottomBuild b;
      std::vector<gpu::TriangleData> triangles;
      triangles.reserve(meshes.size());
      bool ok = true;
      for (const FrameData::Mesh& m : meshes) {
        const gpu::Pin pin = data.residents->pin(c, m.place);
        gpu::TriangleData& t = triangles.emplace_back();
        t.vertices = gpu::BuildSource::pinned(pin);
        t.indices = gpu::BuildSource::pinned(pin, m.index_offset + 4ull * m.first);
        ok = ok && pin.ok();
      }
      b.desc = &desc;
      b.triangles = triangles;
      b.into = {compact ? at(2) : at(1), 0, compact ? whole : laid};
      b.scratch = at(0);
      if (ok) e->buildBottom({&b, 1});
      break;
    }
    case Compact:
      if (compact) e->compact({at(0), 0, whole}, {at(1), 0, laid});
      break;
    case Measure: {
      const gpu::StructurePlace built{compact ? at(0) : at(1), 0, compact ? whole : laid};
      e->compactedSizes({&built, 1}, at(2), 0);
      break;
    }
    default: break;
  }
  e->end();
}

Judgement judge(std::uint32_t, std::span<const std::span<const std::byte>> words) {
  std::uint64_t size = 0;
  std::uint32_t room = 0;
  std::memcpy(&size, words[0].data(), 8);
  std::memcpy(&room, words[1].data(), 4);
  Judgement j;
  // Built again as it was measured it takes what it took: a copy into less would have gone past its end.
  if (room != kSettled && (room & kFirst) && up(size, 256) < std::uint64_t(room ^ kFirst) * 256) j.smaller(0, size);
  else if (room != kSettled && !(room & kFirst) && size > std::uint64_t(room) * 256) j.exceeded("a mesh's compacted structure, bytes", std::uint64_t(room) * 256, size);
  else j.needed(0, size);
  return j;
}

}  // namespace mesh

// ---- Formula surfaces -----------------------------------------------------------------------------------------------

namespace surface {

// What the structures are built from. By their indices where each is built for itself. Refitted, by their corners: a refit
// may move a triangle's corners and not change its indices, which here say what a surface leaves out at a step.
struct Way {
  struct Part {
    Sheet s;
    exprnodes::StreamsLayout streams;
    std::uint64_t corners = 0;  // the bytes before its own of a step's
    std::uint32_t cells = 0;    // of its structure: of patches, with room for more
  };
  struct Set {  // the parts of one structure
    std::size_t first = 0, count = 0;
    gpu::StructureDesc desc;
    std::uint64_t scratch = 0;  // the bytes before its own of a step's
  };
  std::vector<Part> parts;
  std::vector<Set> sets;
  std::vector<std::uint32_t> steps;
  bool refits = false;
  std::uint64_t each = 0, scratch = 0, corners = 0;  // bytes: the largest structure's, and at a step the builds' and the corners'
  bool sheet = false;                                // they are all refitted from a flat grid's
  std::uint32_t rest = 0;                            // or from this one of them
};
Way way(const gpu::Device* device, const FrameData& data, const Node& n, bool refitted) {
  Way w;
  const std::uint32_t of_leaves = n.params[1].u;
  w.steps = moment_steps(of_leaves, n.params[2].u);
  w.sheet = refitted && !n.inputs[1].empty();  // of one part
  const bool many = w.sheet || (refitted && w.steps.size() > 1);
  w.refits = many;
  for (const std::vector<Sheet>& sheets : data.sheets(n.params[0].hash)) {
    Way::Set& set = w.sets.emplace_back();
    set.first = w.parts.size(), set.count = sheets.size(), set.scratch = w.scratch;
    for (const Sheet& s : sheets) {
      const Way::Part& p = w.parts.emplace_back(s, s.patches ? exprnodes::patches_layout(s.patches, s.edges, of_leaves) : exprnodes::streams_layout(s.u, s.v, of_leaves, false, s.folds), w.corners);
      w.parts.back().cells = w.sheet && s.patches ? exprnodes::kPatchCells * s.room() : p.streams.cells;
      gpu::TriangleDesc t;
      t.triangles = 2 * p.cells;
      t.vertices = many ? 3 * t.triangles : p.streams.reach();
      t.stride = many ? 12 : 24;
      t.indexed = !many;
      t.opaque = n.params[3].u != 0;
      set.desc.triangles.push_back(t);
      if (many) w.corners += 36ull * t.triangles;
    }
    set.desc.fastBuild = !w.sheet;
    set.desc.refit = many;
    const gpu::StructureSizes z = measured(device, set.desc);
    w.each = std::max(w.each, up(z.structure, 256));
    w.scratch += up(std::max(z.build, z.refit), 256);
  }
  w.rest = std::uint32_t(w.steps.size() / 2);
  return w;
}

enum Slot : std::uint32_t { Scratch, Corners };

Fragment plan(const NodeShape& n, const PlanContext& pc, bool refitted) {
  const std::size_t steps = moment_steps(n.param("leaf_steps")->u, n.param("moments")->u).size();
  const auto in = SlotRef::input(0), out = SlotRef::output();
  Fragment f;
  f.abreast = true;
  f.slots = {scratch()};
  const bool sheet = refitted && !n.inputs[1].empty();
  if (!refitted || (steps == 1 && !sheet)) {
    f.passes = {pass("surface_rays.build", kBuild, {use(SlotRef::own(Scratch), Write), use(in, Read), use(out, Write)})};
    return f;
  }
  f.slots.push_back({"corners"});
  const auto corners = [&](std::uint32_t of) {
    f.passes.push_back(pass("surface_rays.corners", gpu::PassKind::Compute, {use(in, Read, gpu::kStageCompute), use(SlotRef::own(Corners), Write, gpu::kStageCompute)}));
    f.passes.back().cost = cost(pc.device_class, "cells", of);
  };
  if (sheet) {  // so large that one fills the card: a step after another in the same corners, which are three times what they are read from
    for (std::size_t k = 0; k < steps; ++k) {
      corners(1);
      f.passes.push_back(pass("surface_rays.refit", kBuild, {use(SlotRef::own(Scratch), Write), use(SlotRef::own(Corners), Read), use(out, k ? ReadWrite : Write), use(SlotRef::input(1, 0), Read)}));
    }
    return f;
  }
  corners(std::uint32_t(steps) * n.param("count")->u);
  f.passes.insert(f.passes.end(),
             {pass("surface_rays.build", kBuild, {use(SlotRef::own(Scratch), Write), use(SlotRef::own(Corners), Read), use(out, Write)}),
              pass("surface_rays.refit", kBuild, {use(SlotRef::own(Scratch), Write), use(SlotRef::own(Corners), Read), use(out, ReadWrite)})});
  return f;
}

Sizes sizes(const SizeContext& c, bool refitted) {
  return sized([&](Sizes& s) {
    const Way w = way(c.device, data_of(c.frame), *c.nodes[0], refitted);
    const std::size_t abreast = w.sheet ? 1 : w.steps.size();
    s.slots = {w.scratch * abreast, w.corners * abreast};
    s.slots.resize(c.fragment.slots.size());
    std::uint64_t cells = 0;  // of the largest
    for (const Way::Part& p : w.parts) {
      cells = std::max<std::uint64_t>(cells, p.cells);
      if ((std::uint64_t(p.cells) + kGroup - 1) / kGroup > std::uint64_t(kFold) * c.dispatch_limit && c.dispatch_limit)
        s.error = "rays: a surface of " + std::to_string(p.cells) + " cells, past what one dispatch covers";
    }
    s.counts = {{.name = "cells", .total = cells, .per_dispatch = true}};
  });
}

std::vector<std::vector<std::uint64_t>> outputs(const SizeContext& c, bool refitted) {
  return laid_out([&] {
    const Way w = way(c.device, data_of(c.frame), *c.nodes[0], refitted);
    return w.each * w.sets.size() * w.steps.size();
  });
}

void record(RecordContext& c, bool refitted) {
  const Way w = way(&c.device, data_of(c.frame), *c.nodes[0], refitted);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto at = [&](std::uint32_t t) { return c.uses[t].at(0); };
  // The steps that this pass is of: all, or one, whose corners and scratch lie where the last one's were.
  const auto mine = [&](std::size_t k) { return !w.sheet || k == c.template_index / 2; };
  if (c.tmpl.kind == gpu::PassKind::Compute) {
    const std::uint64_t product = e->address(at(0)), corners = e->address(at(1));
    for (const Way::Part& of : w.parts)
      for (std::size_t k = 0; k < w.steps.size(); ++k) {
        if (!mine(k)) continue;
        const std::uint64_t streams = product + of.s.offset;
        CornersPush p;
        p.points = streams + of.streams.draw_offset(w.steps[k]);
        p.indices = streams + of.streams.index_offset(w.steps[k]);
        p.flags = streams + of.streams.flags_offset(w.steps[k]);
        p.to = corners + (w.sheet ? 0 : k * w.corners) + of.corners;
        p.cells = of.streams.cells;
        p.row = of.s.u;
        p.fold = kFold * kGroup, p.room = of.cells;
        const std::uint32_t groups = (p.room + kGroup - 1) / kGroup;
        e->dispatch(c.pipelines[0], &p, sizeof p, std::min(groups, kFold), (groups + kFold - 1) / kFold);
      }
    e->end();
    return;
  }
  const bool refit = c.template_index == 2;
  std::vector<gpu::TriangleData> triangles(w.steps.size() * w.parts.size());
  std::vector<gpu::BottomBuild> builds;
  for (std::uint32_t k = 0; k < w.steps.size(); ++k) {
    if (!mine(k) || (w.refits && !w.sheet && refit == (k == w.rest))) continue;
    const std::span<gpu::TriangleData> of = std::span(triangles).subspan(k * w.parts.size(), w.parts.size());
    for (std::size_t j = 0; j < of.size(); ++j) {
      const Way::Part& p = w.parts[j];
      if (w.corners) {
        of[j].vertices = gpu::BuildSource::slot(at(1), (w.sheet ? 0 : k * w.corners) + p.corners);
      } else {
        of[j].vertices = gpu::BuildSource::slot(at(1), p.s.offset + p.streams.draw_offset(w.steps[k]));
        of[j].indices = gpu::BuildSource::slot(at(1), p.s.offset + p.streams.index_offset(w.steps[k]));
      }
    }
    // A part's structures lie together, a step after another.
    for (std::size_t j = 0; j < w.sets.size(); ++j) {
      const Way::Set& set = w.sets[j];
      const auto place = [&](std::uint32_t step) { return (j * w.steps.size() + step) * w.each; };
      gpu::BottomBuild b;
      b.desc = &set.desc;
      b.triangles = of.subspan(set.first, set.count);
      b.into = {at(2), place(k), w.each};
      if (w.sheet) b.from = gpu::StructurePlace{at(3), 0, w.each};
      else if (refit) b.from = gpu::StructurePlace{at(2), place(w.rest), w.each};
      b.scratch = at(0);
      b.scratchOffset = (w.sheet ? 0 : k * w.scratch) + set.scratch;
      builds.push_back(b);
    }
  }
  e->buildBottom(builds);
  e->end();
}

}  // namespace surface

// ---- A flat grid ----------------------------------------------------------------------------------------------------
//
// The cells of a surface that are near one another in the grid are so on the surface, whatever its formula: a tree over the
// grid fits it. The grid is of no frame, so what is refitted from it is the same whichever was drawn before. Patches lie in the
// plane along Hilbert's curve, as their list does on the surface (patches/grid.h): what is near in the plane is near there.

namespace sheet {

enum Slot : std::uint32_t { Scratch, Corners };

gpu::StructureDesc description(const Node& n) {
  gpu::StructureDesc d;
  gpu::TriangleDesc t;
  t.triangles = 2 * (n.params[1].u ? (n.params[0].u - 1) * (n.params[1].u - 1) : exprnodes::kPatchCells * n.params[0].u), t.vertices = 3 * t.triangles;
  t.stride = 12, t.indexed = false, t.opaque = n.params[2].u != 0;
  d.triangles.push_back(t);
  d.refit = true;
  return d;
}
Fragment plan(const PlanContext& pc) {
  Fragment f;
  f.abreast = true;
  f.slots = {scratch(), {"corners"}};
  f.passes = {pass("sheet_rays.flat", gpu::PassKind::Compute, {use(SlotRef::own(Corners), Write, gpu::kStageCompute)}),
              pass("sheet_rays.build", kBuild, {use(SlotRef::own(Scratch), Write), use(SlotRef::own(Corners), Read), use(SlotRef::output(), Write)})};
  f.passes[0].cost = cost(pc.device_class, "cells");
  return f;
}
Sizes sizes(const SizeContext& c) {
  return sized([&](Sizes& s) {
    const gpu::StructureDesc d = description(*c.nodes[0]);
    s.slots = {up(measured(c.device, d).build, 256), 36ull * d.triangles[0].triangles};
    s.counts = {{.name = "cells", .total = d.triangles[0].triangles / 2}};
  });
}
std::vector<std::vector<std::uint64_t>> outputs(const SizeContext& c) {
  return laid_out([&] { return up(measured(c.device, description(*c.nodes[0])).structure, 256); });
}
void record(RecordContext& c) {
  const gpu::StructureDesc d = description(*c.nodes[0]);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto at = [&](std::uint32_t t) { return c.uses[t].at(0); };
  if (c.tmpl.kind == gpu::PassKind::Compute) {
    const FlatPush p{e->address(at(0)), d.triangles[0].triangles / 2, c.nodes[0]->params[1].u ? c.nodes[0]->params[0].u : 0, kFold * kGroup, 0};
    const std::uint32_t groups = (p.cells + kGroup - 1) / kGroup;
    e->dispatch(c.pipelines[0], &p, sizeof p, std::min(groups, kFold), (groups + kFold - 1) / kFold);
  } else {
    const gpu::TriangleData t{gpu::BuildSource::slot(at(1)), {}, {}};
    gpu::BottomBuild b;
    b.desc = &d, b.triangles = {&t, 1}, b.into = {at(2), 0, c.sizes.output_bytes[0][0]}, b.scratch = at(0);
    e->buildBottom({&b, 1});
  }
  e->end();
}

}  // namespace sheet

// ---- Meshes whose points are data over time ---------------------------------------------------------------------------
//
// Their triangles name the same vertices at every moment, so a structure is built from the posed points and the mesh's
// indices as they lie, and a refit may take it from any other moment's, in much less time than a build: from the one of its
// shape at rest, which is kept, or where it has none, at every step from the one in the middle of the shutter, which is built.

namespace posed {

gpu::TriangleDesc triangles_of(const Posed& p, bool opaque) {
  gpu::TriangleDesc t;
  t.vertices = p.layout.vertices, t.triangles = p.corners / 3;
  t.stride = std::uint32_t(shapes::PosedLayout::kVertex), t.opaque = opaque;
  return t;
}
gpu::StructureDesc described(std::span<const Posed> set, bool opaque) {
  gpu::StructureDesc d;
  for (const Posed& p : set) d.triangles.push_back(triangles_of(p, opaque));
  return d;
}

// The structures of shapes at rest, one behind another.
struct AtRest {
  struct Set {
    gpu::StructureDesc desc;
    std::uint64_t at = 0, bytes = 0, scratch = 0;  // `scratch`: the bytes before its own
  };
  std::vector<Set> sets;
  std::uint64_t bytes = 0, scratch = 0;
};
AtRest at_rest(const gpu::Device* device, const Casters::Rest& rest, bool opaque) {
  AtRest out;
  for (const std::vector<Posed>& of : rest.sets) {
    AtRest::Set& set = out.sets.emplace_back(described(of, opaque), out.bytes, 0, out.scratch);
    // Built as each frame's own would be: on an L4 a refit of that takes half the time of one built for tracing, and rays go
    // through either as fast (docs/doperpowers/ledgers/2026-12-27-c12-places-from-cells.md).
    set.desc.fastBuild = set.desc.refit = true;
    const gpu::StructureSizes z = measured(device, set.desc);
    out.bytes += set.bytes = up(z.structure, 256), out.scratch += up(z.build, 256);
  }
  return out;
}

struct Way {
  struct Set {  // one structure's meshes
    std::span<const Posed> of;
    gpu::StructureDesc desc;
    std::uint64_t scratch = 0, each = 0;  // the bytes before its own of a step's, and those of each form
    std::uint32_t forms = 1, first = 0;   // what it is of has so many, one after another; and how many structures a step has before its first
  };
  std::vector<Set> sets;
  std::vector<std::uint32_t> steps;
  std::optional<AtRest> rest;         // what they are refitted from
  std::vector<std::uint32_t> of;      // by set, which of those
  std::optional<std::uint32_t> from;  // else, of several steps, the one that is built, and the others refitted from it
  std::uint64_t each = 0, scratch = 0;
  std::uint32_t structures = 0;  // of a step
};
Way way(const gpu::Device* device, const FrameData& data, const Node& n) {
  Way w;
  w.steps = moment_steps(n.params[1].u, n.params[2].u);
  const bool opaque = n.params[3].u != 0;
  if (!n.inputs[1].empty()) {
    const Casters::Rest& rest = data.rest(n.params[0].hash);
    w.rest = at_rest(device, rest, opaque), w.of = rest.of;
  } else if (w.steps.size() > 1) {
    w.from = std::uint32_t(w.steps.size() / 2);
  }
  for (const std::vector<Posed>& all : data.posed(n.params[0].hash)) {
    const std::size_t j = w.sets.size();
    Way::Set& set = w.sets.emplace_back();
    set.of = all, set.scratch = w.scratch, set.first = w.structures, set.forms = all[0].forms;  // one with several is alone
    w.structures += set.forms;
    if (w.rest) {
      set.desc = w.rest->sets[w.of.at(j)].desc;
    } else {
      set.desc = described(all, opaque);
      set.desc.fastBuild = true, set.desc.refit = w.from.has_value();
    }
    const gpu::StructureSizes z = measured(device, set.desc);
    w.each = std::max(w.each, up(z.structure, 256));
    set.each = up(w.rest ? z.refit : w.from ? std::max(z.build, z.refit) : z.build, 256);
    w.scratch += set.forms * set.each;
  }
  return w;
}

Fragment plan(const NodeShape& n) {
  Fragment f;
  f.abreast = true;
  f.slots = {scratch()};
  f.passes = {pass("posed_rays.build", kBuild, {use(SlotRef::own(0), Write), use(SlotRef::input(0), Read), use(SlotRef::output(), Write)}, gpu::kPassBuildPinned)};
  if (!n.inputs[1].empty()) f.passes[0].name = "posed_rays.refit", f.passes[0].uses.push_back(use(SlotRef::input(1, 0), Read));
  else if (moment_steps(n.param("steps")->u, n.param("moments")->u).size() > 1)
    f.passes.push_back(pass("posed_rays.steps", kBuild, {use(SlotRef::own(0), Write), use(SlotRef::input(0), Read), use(SlotRef::output(), ReadWrite)}, gpu::kPassBuildPinned));
  return f;
}
Sizes sizes(const SizeContext& c) {
  return sized([&](Sizes& s) {
    const Way w = way(c.device, data_of(c.frame), *c.nodes[0]);
    s.slots = {std::max<std::uint64_t>(256, w.scratch * w.steps.size())};
  });
}
std::vector<std::vector<std::uint64_t>> outputs(const SizeContext& c) {
  return laid_out([&] {
    const Way w = way(c.device, data_of(c.frame), *c.nodes[0]);
    return w.each * w.structures * w.steps.size();
  });
}
void record(RecordContext& c) {
  const FrameData& data = data_of(c.frame);
  const Way w = way(&c.device, data, *c.nodes[0]);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto at = [&](std::uint32_t t) { return c.uses[t].at(0); };
  std::vector<std::vector<gpu::TriangleData>> triangles;  // a structure's each
  std::vector<gpu::BottomBuild> builds;
  triangles.reserve(w.structures * w.steps.size());
  bool ok = true;
  const auto here = [&](std::uint32_t k) { return !w.from || (k == *w.from) == (c.template_index == 0); };
  for (std::size_t i = 0; i < w.sets.size(); ++i) {
    const Way::Set& set = w.sets[i];
    std::vector<gpu::Pin> faces;
    for (const Posed& p : set.of) faces.push_back(data.residents->pin(c, data.faces(p.faces))), ok = ok && faces.back().ok();
    for (std::uint32_t f = 0; f < set.forms; ++f)
      for (std::uint32_t k = 0; k < w.steps.size(); ++k) {
        if (!here(k)) continue;
        auto& own = triangles.emplace_back();
        for (std::size_t j = 0; j < set.of.size(); ++j) {
          const Posed& p = set.of[j];
          gpu::TriangleData& t = own.emplace_back();
          t.vertices = gpu::BuildSource::slot(at(1), p.offset + f * p.layout.bytes() + p.layout.vertices_at(w.steps[k]));
          t.indices = gpu::BuildSource::pinned(faces[j]);
        }
        const auto place = [&](std::uint32_t step) { return gpu::StructurePlace{at(2), (std::uint64_t(set.first + f) * w.steps.size() + step) * w.each, w.each}; };
        gpu::BottomBuild b;
        b.desc = &set.desc;
        b.triangles = own;
        b.into = place(k);
        if (w.rest) b.from = gpu::StructurePlace{at(3), w.rest->sets[w.of[i]].at, w.rest->sets[w.of[i]].bytes};
        else if (w.from && k != *w.from) b.from = place(*w.from);
        b.scratch = at(0), b.scratchOffset = k * w.scratch + set.scratch + f * set.each;
        builds.push_back(b);
      }
  }
  if (ok) e->buildBottom(builds);
  e->end();
}

namespace rest {
AtRest way(const gpu::Device* device, const FrameData& data, const Node& n) { return at_rest(device, data.rest(n.params[0].hash), n.params[1].u != 0); }
Fragment plan(const NodeShape& n) {
  Fragment f;
  f.abreast = true;
  f.slots = {scratch()};
  f.passes = {pass("rest_rays.build", kBuild, {use(SlotRef::own(0), Write), use(SlotRef::output(), Write)}, gpu::kPassBuildPinned)};
  for (std::uint32_t k = 0; k < n.inputs[0].size(); ++k) f.passes[0].uses.push_back(use(SlotRef::input(0, k), Read));
  return f;
}
Sizes sizes(const SizeContext& c) {
  return sized([&](Sizes& s) { s.slots = {way(c.device, data_of(c.frame), *c.nodes[0]).scratch}; });
}
std::vector<std::vector<std::uint64_t>> outputs(const SizeContext& c) {
  return laid_out([&] { return way(c.device, data_of(c.frame), *c.nodes[0]).bytes; });
}
void record(RecordContext& c) {
  const FrameData& data = data_of(c.frame);
  const Casters::Rest& rest = data.rest(c.nodes[0]->params[0].hash);
  const AtRest w = way(&c.device, data, *c.nodes[0]);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  std::vector<std::vector<gpu::TriangleData>> triangles(w.sets.size());
  std::vector<gpu::BottomBuild> builds;
  bool ok = true;
  for (std::size_t j = 0; j < w.sets.size(); ++j) {
    for (const Posed& p : rest.sets[j]) {
      const gpu::Pin faces = data.residents->pin(c, data.faces(p.faces));
      ok = ok && faces.ok();
      gpu::TriangleData& t = triangles[j].emplace_back();
      t.vertices = gpu::BuildSource::slot(c.uses[2 + p.offset].at(0)), t.indices = gpu::BuildSource::pinned(faces);
    }
    gpu::BottomBuild& b = builds.emplace_back();
    b.desc = &w.sets[j].desc, b.triangles = triangles[j];
    b.into = {c.uses[1].at(0), w.sets[j].at, w.sets[j].bytes};
    b.scratch = c.uses[0].at(0), b.scratchOffset = w.sets[j].scratch;
  }
  if (ok) e->buildBottom(builds);
  e->end();
}
}  // namespace rest

}  // namespace posed

// ---- Copies that stay in one field -----------------------------------------------------------------------------------

namespace field {
using U = std::uint32_t;
using A = std::uint64_t;
struct LayoutPush {
  A rows, indices, to;
  U count, child;
  float below[12];
  U vertices, corners, first, end;
  U steps, table_rows;
  A selected;
};
struct Push {
  A layout, points, forms, to;
  U vertices, first, form_words, end;
  U masks, bit, row_numbers, pad;
};
static_assert(layout::gLayout::size == sizeof(LayoutPush) && layout::gLayout::offset::below0 == offsetof(LayoutPush, below) &&
              layout::gLayout::offset::vertices == offsetof(LayoutPush, vertices));
static_assert(layout::gField::size == sizeof(Push) && layout::gField::offset::formWords == offsetof(Push, form_words));

const Field& of(const auto& c) { return data_of(c.frame).field(c.nodes[0]->params[0].hash); }
void launch(gpu::PassEncoder& e, gpu::Pipeline* pipe, const auto& push, U count) {
  const U groups = (count + kGroup - 1) / kGroup;
  e.dispatch(pipe, &push, sizeof push, std::min(groups, kFold), (groups + kFold - 1) / kFold);
}

// Same conservative price for a point or an index as for placing an instance. A chunk covers the same
// range of points in every dispatch, one per step; dispatch_ns bounds each of them.
void cut(PassTemplate& p, const char* axis, U dispatches = 1) {
  p.cost = Cost{Cost::Fs::fs(20'000'000'000), Cost::Fs::fs(10'000'000), {}, dispatches};
  p.cut = CutAxis{axis, kGroup, std::nullopt};
}
Fragment layout_plan(std::span<const NodeShape>, const PlanContext&) {
  Fragment f;
  f.passes = {pass("field_layout.expand", gpu::PassKind::Compute,
                   {use(SlotRef::input(0), Read, gpu::kStageCompute), use(SlotRef::output(), Write, gpu::kStageCompute)})};
  cut(f.passes[0], "corners");
  return f;
}
Sizes layout_sizes(const SizeContext& c) {
  return sized([&](Sizes& s) {
    const Field& f = of(c);
    s.counts = {{.name = "corners", .total = 3ull * f.count * f.triangles}};
  });
}
std::vector<std::vector<A>> layout_outputs(const SizeContext& c) {
  return laid_out([&] {
    const Field& f = of(c);
    return f.indices() + 12ull * f.count * f.triangles;
  });
}
void layout_record(RecordContext& c) {
  const Field& f = of(c);
  const FrameData& data = data_of(c.frame);
  const auto* m = f.rigid ? &data.meshes(f.mesh).front() : nullptr;
  const gpu::Pin pin = data.residents->pin(c, m ? m->place : data.faces(f.mesh));
  if (!pin.ok()) return;
  A selected = 0;
  if (f.row_numbers()) {
    const auto& rows = *regions::FrameContext::from(c.frame).producers.rows->residents;
    const auto source = rows.set()->pin(c, rows.selected(f.selected));
    if (!source.ok()) return;
    selected = source.address;
  }
  auto* e = c.open();
  if (!e) return;
  LayoutPush p{e->address(c.uses[0][0]), pin.address + (m ? m->index_offset : 0), e->address(c.uses[1][0]),
               f.count, f.child, {}, f.vertices, f.triangles * 3, U(c.chunk.begin), U(c.chunk.end), f.row_steps, f.table_rows, selected};
  std::ranges::copy(f.below, p.below);
  launch(*e, c.pipelines[0], p, p.end - p.first);
  e->end();
}

// A plain, unchanging mesh needs just the one build. The layout and shape at rest of a field have no
// input that follows the gusts, or the camera; what moves is always refitted from that same structure.
struct Way {
  gpu::StructureDesc desc;
  std::vector<U> steps;
  A positions = 0, structure = 0, scratch = 0;
  bool refit = false;
};
Way way(const gpu::Device* device, const Field& f, const Node& n) {
  Way w;
  w.refit = !n.inputs[3].empty();
  w.steps = moment_steps(w.refit ? f.steps() : 1, n.params[2].u);
  gpu::TriangleDesc t;
  t.vertices = f.count * f.vertices, t.triangles = f.count * f.triangles;
  t.stride = 12, t.opaque = n.params[1].u != 0;
  w.desc.triangles.push_back(t);
  w.desc.refit = w.desc.fastBuild = f.changes();
  const auto z = measured(device, w.desc);
  w.positions = up(12ull * t.vertices, 16), w.structure = up(z.structure, 256);
  w.scratch = up(std::max<A>(256, w.refit ? z.refit : z.build), 256);
  return w;
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  const NodeShape& n = nodes.front();
  Fragment f;
  f.abreast = true;
  f.slots = {scratch(), {"positions"}};
  const auto cs = gpu::kStageCompute;
  auto points = pass("field_rays.place", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), Read, cs), use(SlotRef::own(1), Write, cs)});
  for (U i : {1u, 2u})
    if (!n.inputs[i].empty()) points.uses.push_back(use(SlotRef::input(i, 0), Read, cs));
  cut(points, "points", n.param("moments")->u);
  const bool refit = !n.inputs[3].empty();
  auto build = pass(refit ? "field_rays.refit" : "field_rays.build", kBuild,
                    {use(SlotRef::input(0), Read), use(SlotRef::own(1), Read), use(SlotRef::own(0), Write), use(SlotRef::output(), Write)});
  if (refit) build.uses.push_back(use(SlotRef::input(3, 0), Read));
  f.passes = {std::move(points), std::move(build)};
  return f;
}
Sizes sizes(const SizeContext& c) {
  return sized([&](Sizes& s) {
    const Way w = way(c.device, of(c), *c.nodes[0]);
    s.slots = {w.scratch * w.steps.size(), w.positions * w.steps.size()};
    s.counts = {{.name = "points", .total = w.desc.triangles[0].vertices}};
  });
}
std::vector<std::vector<A>> outputs(const SizeContext& c) {
  return laid_out([&] {
    const Way w = way(c.device, of(c), *c.nodes[0]);
    return w.structure * w.steps.size();
  });
}
void record(RecordContext& c) {
  const Field& f = of(c);
  const Way w = way(&c.device, f, *c.nodes[0]);
  const auto at = [&](U i) { return c.uses[i][0]; };
  auto* e = c.open();
  if (!e) return;
  if (c.template_index == 0) {
    const auto& data = data_of(c.frame);
    const bool formed = w.refit && f.posed.forms > 1;
    const A points = f.rigid ? data.residents->pin(c, data.meshes(f.mesh).front().place).address
                             : e->address(at(2)) + (w.refit ? f.posed.offset : 0);
    const A forms = formed ? e->address(at(3)) + 4ull * f.forms : 0;
    if (points)
      for (U k = 0; k < w.steps.size(); ++k) {
        const U step = f.posed.layout.steps > 1 ? w.steps[k] : 0;
        const bool masked = w.refit && f.row_steps > 1;
        const Push p{e->address(at(0)), points + f.posed.layout.vertices_at(step), forms, e->address(at(1)) + k * w.positions,
                     f.vertices, U(c.chunk.begin), formed ? U(f.posed.layout.bytes() / 4) : 0, U(c.chunk.end),
                     masked ? f.masks() : 0, masked ? 1u << w.steps[k] : 0, f.row_numbers(), 0};
        launch(*e, c.pipelines[0], p, p.end - p.first);
      }
  } else {
    std::vector<gpu::TriangleData> triangles(w.steps.size());
    std::vector<gpu::BottomBuild> builds(w.steps.size());
    for (U k = 0; k < w.steps.size(); ++k) {
      auto& t = triangles[k];
      t.vertices = gpu::BuildSource::slot(at(1), k * w.positions);
      t.indices = gpu::BuildSource::slot(at(0), f.indices());
      auto& b = builds[k];
      b.desc = &w.desc, b.triangles = {&t, 1};
      b.into = {at(3), k * w.structure, w.structure};
      if (w.refit) b.from = gpu::StructurePlace{at(4), 0, w.structure};
      b.scratch = at(2), b.scratchOffset = k * w.scratch;
    }
    e->buildBottom(builds);
  }
  e->end();
}
}  // namespace field

// ---- The scene ------------------------------------------------------------------------------------------------------

namespace whole {

enum Slot : std::uint32_t { PlacedAt, Named, Records, Scratch };
enum Pass : std::uint32_t { Name, Place, Build };

gpu::StructureDesc description(const Node& n) {
  gpu::StructureDesc d;
  d.top = true;
  d.instances = n.params[1].u;
  return d;
}

Fragment plan(const NodeShape& n, const PlanContext& pc) {
  Fragment f;
  f.cpu = true;
  f.abreast = true;
  f.slots = {{"placed", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"named", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"records"}, scratch()};
  f.slots[Named].recorded = true;  // PassEncoder::references writes it
  constexpr std::uint32_t kernel = gpu::kStageCompute;
  std::vector<UseTemplate> name{use(SlotRef::own(Named), Read)};
  std::vector<UseTemplate> build{use(SlotRef::own(Records), Read), use(SlotRef::own(Scratch), Write), use(SlotRef::output(), Write)};
  for (std::uint32_t k = 0; k < n.inputs[0].size(); ++k)
    for (auto* uses : {&name, &build}) uses->push_back(use(SlotRef::input(0, std::int32_t(k)), Read));
  f.passes = {pass("scene_rays.name", kBuild, std::move(name)),
              pass("scene_rays.place", gpu::PassKind::Compute,
                   {use(SlotRef::own(PlacedAt), Read, kernel), use(SlotRef::own(Named), Read, kernel), use(SlotRef::own(Records), Write, kernel)}),
              pass("scene_rays.build", kBuild, std::move(build))};
  for (std::uint32_t k = 0; k < n.inputs[1].size(); ++k) f.passes[Place].uses.push_back(use(SlotRef::input(1, std::int32_t(k)), Read, kernel));  // no two alike
  if (!n.inputs[2].empty()) f.passes[Place].uses.push_back(use(SlotRef::input(2, 0), Read, kernel));  // the last
  f.passes[Place].cost = cost(pc.device_class, "instances");
  return f;
}

std::uint64_t copies_at(const Casters& k) { return up(k.placed.size() * sizeof(Placed), 16); }

Sizes sizes(const SizeContext& c) {
  return sized([&](Sizes& s) {
    const Casters& k = data_of(c.frame).casters(c.nodes[0]->params[0].hash);
    const gpu::StructureSizes z = measured(c.device, description(*c.nodes[0]));
    if (k.instances != c.nodes[0]->params[1].u || k.nodes.size() != c.nodes[0]->inputs[0].size() || k.works.size() != c.nodes[0]->inputs[1].size() || k.formed != !c.nodes[0]->inputs[2].empty())
      throw std::invalid_argument("rays: the frame's casters are not the node's");
    if (c.dispatch_limit && (k.placed.size() + kGroup - 1) / kGroup > c.dispatch_limit)
      throw std::invalid_argument("rays: " + std::to_string(k.placed.size()) + " instances, past what one dispatch places");
    std::uint32_t most = 0;
    for (const CopiesOf& o : k.copies) most = std::max(most, o.rows);
    if (c.dispatch_limit && (std::uint64_t(most) + kGroup - 1) / kGroup > c.dispatch_limit)
      throw std::invalid_argument("rays: a table of " + std::to_string(most) + " rows, past what one dispatch places");
    s.slots = {copies_at(k) + k.copies.size() * sizeof(CopiesOf), k.structures.size() * 8, k.instances * c.device->facts().rays.instanceBytes, z.build};
    s.counts = {{.name = "instances", .total = k.instances}};
  });
}

std::vector<std::vector<std::uint64_t>> outputs(const SizeContext& c) {
  return laid_out([&] { return up(measured(c.device, description(*c.nodes[0])).structure, 256); });
}

void cpu(const CpuContext& c) {
  const Casters& k = data_of(c.frame).casters(c.nodes[0]->params[0].hash);
  std::memcpy(c.stream[PlacedAt].data(), k.placed.data(), k.placed.size() * sizeof(Placed));
  std::ranges::copy(std::as_bytes(std::span(k.copies)), c.stream[PlacedAt].begin() + copies_at(k));
}

void record(RecordContext& c) {
  const Casters& k = data_of(c.frame).casters(c.nodes[0]->params[0].hash);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto at = [&](std::uint32_t t) { return c.uses[t].at(0); };
  // Every structure of a node has as many bytes of its slot as the next.
  const auto places = [&](std::uint32_t first) {
    std::vector<gpu::StructurePlace> out;
    out.reserve(k.structures.size());
    for (const Casters::Structure& s : k.structures) {
      const Casters::Part& p = k.parts[s.part];
      const std::uint32_t slot = c.uses[first + p.node].at(0);
      const gpu::PassDecl& pd = c.graph.passes[c.pass];
      const std::uint64_t each = c.graph.slots[c.graph.uses[pd.firstUse + slot].slot].bytes / k.nodes[p.node].structures;
      out.push_back({slot, (p.before + s.ordinal) * each, each});
    }
    return out;
  };
  switch (c.template_index) {
    case Name: e->references(places(1), at(0), 0); break;
    case Place: {
      PlacePush p;
      p.placed = e->address(at(0));
      p.structures = e->address(at(1));
      p.records = e->address(at(2));
      p.count = std::uint32_t(k.placed.size());
      if (p.count) e->dispatch(c.pipelines[0], &p, sizeof p, (p.count + kGroup - 1) / kGroup);
      for (std::size_t j = 0, end; j < k.copies.size(); j = end) {  // those that share their places at once
        for (end = j + 1; end < k.copies.size() && k.copies[end].first == k.copies[j].first;) ++end;
        const CopiesPush q{p.placed + copies_at(k) + j * sizeof(CopiesOf), e->address(c.uses[3 + k.copies[j].work][0]), p.structures, p.records, k.formed ? e->address(c.uses[3 + k.works.size()][0]) : 0, c.device.facts().rays.absentInstances, std::uint32_t(end - j)};
        e->dispatch(c.pipelines[1], &q, sizeof q, (k.copies[j].rows + kGroup - 1) / kGroup);
      }
      break;
    }
    case Build: {
      const gpu::StructureDesc desc = description(*c.nodes[0]);
      const std::vector<gpu::StructurePlace> named = places(3);
      gpu::TopBuild b;
      b.desc = &desc;
      b.into = at(2);
      b.scratch = at(1);
      b.records = at(0);
      b.count = k.instances;
      b.named = named;
      e->buildTop(b);
      break;
    }
    default: break;
  }
  e->end();
}

}  // namespace whole

void add_form(Registry& r, const char* id, bool names) {
  Component c;
  c.name = "structures";
  c.kind = gpu::SlotKind::Structure;
  Form f{id, {c}, ""};
  f.names_inputs = names;
  std::string error;
  if (!r.add_form(std::move(f), &error)) throw std::logic_error("rays: " + error);
}

void add(Registry& r, Implementation i) {
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.needs = {rays()};
  std::string error;
  if (!r.add_implementation(std::move(i), &error)) throw std::logic_error("rays: " + error);
}

}  // namespace

void register_rays(Registry& r) {
  register_kinds(r);
  exprnodes::ensure_streams_form(r), shapes::ensure_form(r), shapes::ensure_table_form(r);
  rows::ensure_form(r);
  {
    Component c;
    c.name = "field", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4;
    std::string error;
    if (!r.add_form({kFieldForm, {c}, ""}, &error)) throw std::logic_error("rays: " + error);
  }
  add_form(r, kPartForm, false);
  add_form(r, kSceneForm, true);
  const auto module = shaders::scene();
  {
    Implementation i;
    i.kind = kMeshRays, i.id = "mesh_rays";
    i.forms = {kPartForm, "", {}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) { return mesh::plan(false); };
    i.exec.plan_published = [](std::span<const NodeShape> s, const PlanContext&) { return mesh::plan(s[0].param("count")->u == 1); };
    i.exec.sizes = mesh::sizes, i.exec.outputs = mesh::outputs, i.exec.record = mesh::record, i.exec.judge = mesh::judge;
    add(r, std::move(i));
  }
  for (const bool refitted : {true, false}) {
    Implementation i;
    i.kind = kSurfaceRays, i.id = refitted ? kRefitted : kRebuilt, i.group = "surface_rays";
    i.forms = {kPartForm, "", {{exprnodes::kForm}, {kPartForm}}};
    i.exec.modules = {module};
    i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csCorners", "rays.corners"}};
    i.exec.plan = [=](std::span<const NodeShape> s, const PlanContext& c) { return surface::plan(s[0], c, refitted); };
    i.exec.sizes = [=](const SizeContext& c) { return surface::sizes(c, refitted); };
    i.exec.outputs = [=](const SizeContext& c) { return surface::outputs(c, refitted); };
    i.exec.record = [=](RecordContext& c) { surface::record(c, refitted); };
    add(r, std::move(i));
  }
  {
    Implementation i;
    i.kind = kSheetRays, i.id = "sheet_rays";
    i.forms = {kPartForm, "", {}};
    i.exec.modules = {module};
    i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csFlat", "rays.flat"}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext& c) { return sheet::plan(c); };
    i.exec.sizes = sheet::sizes, i.exec.outputs = sheet::outputs, i.exec.record = sheet::record;
    add(r, std::move(i));
  }
  {
    Implementation i;
    i.kind = kPosedRays, i.id = "posed_rays";
    i.forms = {kPartForm, "", {{shapes::kForm}, {kPartForm}}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) { return posed::plan(s[0]); };
    i.exec.sizes = posed::sizes, i.exec.outputs = posed::outputs, i.exec.record = posed::record;
    add(r, std::move(i));
  }
  {
    Implementation i;
    i.kind = kRestRays, i.id = "rest_rays";
    i.forms = {kPartForm, "", {{shapes::kForm}}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) { return posed::rest::plan(s[0]); };
    i.exec.sizes = posed::rest::sizes, i.exec.outputs = posed::rest::outputs, i.exec.record = posed::rest::record;
    add(r, std::move(i));
  }
  {
    Implementation i;
    i.kind = kFieldLayout, i.id = "field_layout";
    i.forms = {kFieldForm, "", {{rows::kForm}}};
    i.exec.modules = {module};
    i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csFieldLayout", "rays.field_layout"}};
    i.exec.plan = field::layout_plan, i.exec.sizes = field::layout_sizes, i.exec.outputs = field::layout_outputs, i.exec.record = field::layout_record;
    add(r, std::move(i));
  }
  {
    Implementation i;
    i.kind = kFieldRays, i.id = "field_rays";
    i.forms = {kPartForm, "", {{kFieldForm}, {shapes::kForm}, {shapes::kTableForm}, {kPartForm}}};
    i.exec.modules = {module};
    i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csField", "rays.field"}};
    i.exec.plan = field::plan, i.exec.sizes = field::sizes, i.exec.outputs = field::outputs, i.exec.record = field::record;
    add(r, std::move(i));
  }
  {
    Implementation i;
    i.kind = kSceneRays, i.id = "scene_rays";
    i.forms = {kSceneForm, "", {{kPartForm}, {rows::kForm}, {shapes::kTableForm}}};
    i.exec.modules = {module};
    i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csPlace", "rays.place"}, gpu::ComputePipelineDesc{module, "csCopies", "rays.copies"}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext& c) { return whole::plan(s[0], c); };
    i.exec.sizes = whole::sizes, i.exec.outputs = whole::outputs, i.exec.cpu = whole::cpu, i.exec.record = whole::record;
    add(r, std::move(i));
  }
  for (const auto& [kind, group] : {std::pair{kMeshRays, "mesh_rays"}, {kSurfaceRays, "surface_rays"}, {kSheetRays, "sheet_rays"}, {kPosedRays, "posed_rays"}, {kRestRays, "rest_rays"}, {kFieldLayout, "field_layout"}, {kFieldRays, "field_rays"}, {kSceneRays, "scene_rays"}})
    for (auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile})
      if (std::string error; !r.prefer(kind, cls, {group}, &error)) throw std::logic_error("rays: " + error);
}

}  // namespace palladion::render::rays
