#include <algorithm>
#include <cstddef>
#include <cstring>
#include <stdexcept>

#include "palladion/eval/shaders.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/glow/glow.h"
#include "palladion/render/materials/materials.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/form.h"
#include "palladion/render/shapes/faces.h"
#include "palladion/render/view3d/view.h"
#include "palladion/shaders/pld_glow_shaders.h"

namespace palladion::render::glow {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
namespace layout = shaders::push;

constexpr U kTriangles = 256, kSizes = 6;  // pieces.slang's
constexpr U kRun = 128;                    // maps.slang's

struct ShineRecord {
  Bytes vertices, indices, image, light, fade, takes, rows, which;
  float own[12], below[12], glow[3], part;
  U first, triangles, body, child, draw, flags, every;
  U worn;  // 1 + its WornRecord
};
static_assert(sizeof(ShineRecord) == 208);
struct WornRecord {
  Bytes skin;
  U uv[2], color, value, across, down;
  U reads, look, code, pad = 0;
};
static_assert(sizeof(WornRecord) == 48);
struct CodeRecord {
  U from, to, words, pad = 0;
};
struct Build {
  Bytes shines, bodies, tried, starts, args, pieces, keys, sorted, order;
  U shine_count, triangles, room, bits;
  Bytes worn, codes, runs, points, worn_args;
  U code_count, perspective;
  float eye[3], tall, ahead[3], pad0 = 0, anchor[3], pad1 = 0;
};
static_assert(sizeof(Build) == 184);
/// cpp/shaderc/src/wrapper.cpp's, for shining_kernel().
struct ShiningPush {
  Bytes points, run, looks, pieces, keys;
};
constexpr U kRunBytes = 16;  // piece_points.slang's PieceRun
constexpr U words_of(U reads) {
  return 26 + (reads & eval::kReadsUv ? 10 : 0) + (reads & eval::kReadsUv2 ? 6 : 0) + (reads & eval::kReadsColor ? 12 : 0) + (reads & eval::kReadsValue ? 3 : 0);
}
struct BuildPush {
  Bytes build;
  U of = 0, pad = 0;
};
static_assert(sizeof(BuildPush) == layout::pieces::g::size);
struct Maps {
  Bytes head, leaves, cells, pairs, lit, pieces, bodies, args, rows, parts, sums, kept, running, texels, owners;
  U room, pad = 0;
};
static_assert(sizeof(Maps) == 128);
struct MapsPush {
  Bytes maps;
  U asks = 0, pad = 0;
  Bytes scene = 0;
};
static_assert(sizeof(MapsPush) == layout::maps::p::size && offsetof(MapsPush, scene) == layout::maps::p::offset::scene);
struct Packed {
  Bytes cells, walk;
};
constexpr Bytes kMapRow = 32;

enum Slot : U { Work, Args, Frame, Rows, Shines };
enum Kernel : U { Try, Choose, Starts, Runs, Cut, Sorted, Pack, MapArgs, Send, RunParts, Run, Texels };
constexpr const char* kNames[] = {"glow.try", "glow.choose", "glow.starts", "glow.runs", "glow.pieces", "glow.sorted", "glow.pack", "glow.map_args", "glow.maps", "glow.run_parts", "glow.run", "glow.texels"};

// The node's own dispatches' arguments, behind the tree's.
constexpr Bytes kCutArgs = cells::kArgsBytes, kMapArgs = kCutArgs + 16, kAllArgs = kMapArgs + 48, kWornArgs = kAllArgs;

/// What lies in the scratch behind the tree's.
struct Scratch {
  cells::Scratch tree;
  Bytes pieces = 0, tried = 0, starts = 0, rows = 0, parts = 0, sums = 0, runs = 0, points = 0, bytes = 0;
};
/// What the shaders of what glows read of a surface, as its codes stand.
U reads_of(const FrameData& d, const Shining::Code& code) {
  for (const auto& c : d.materials->calls())
    if (c.of->of->program == code.program) return c.of->of->point == schema::ShaderPoint::Matter ? 0 : d.materials->shaders().package().shaders()[c.of->shader].row->reads();
  throw std::invalid_argument("engine.glow_worn: a shader whose light is asked is none of the frame's");
}
Scratch scratch_of(const FrameData& d) {
  const Shining& g = *d.shining;
  Scratch s;
  s.tree = cells::scratch_of({g.key_bits, sizeof(abi::Sum)}, g.room);
  s.bytes = s.tree.bytes;
  const auto take = [&](Bytes bytes) {
    const Bytes at = s.bytes;
    s.bytes += (bytes + 255) / 256 * 256;
    return at;
  };
  s.pieces = take(Bytes(g.room.items) * sizeof(abi::Piece));
  s.tried = take(4ull * (kSizes + 1) * ((g.triangles + kTriangles - 1) / kTriangles)), s.starts = take(4ull * g.triangles + 8);
  s.rows = take(kMapRow * kDirections * g.room.cells), s.parts = take(kMapRow * kDirections * ((g.room.cells + kRun - 1) / kRun));
  s.sums = take(kMapRow * kDirections * g.room.cells);
  if (!g.codes.empty()) {
    U words = 0;
    for (const Shining::Code& c : g.codes) words = std::max(words, words_of(reads_of(d, c)));
    s.runs = take(Bytes(kRunBytes) * g.codes.size()), s.points = take(4ull * words * g.room.items);
  }
  return s;
}

const FrameData& data_of(const void* frame) {
  const auto& data = regions::FrameContext::from(frame).producers.glow;
  if (!data || !data->shining) throw std::invalid_argument("the frame context holds nothing that glows (glow::FrameData)");
  return *data;
}
const FrameData& data_of(const void* frame, const Node& n) {
  const FrameData& data = data_of(frame);
  if (data.shining->hash != n.params[0].hash) throw std::invalid_argument("engine.glow: the frame's glowing draws are not the node's");
  if (!data.shining->codes.empty() && !data.materials) throw std::invalid_argument("engine.glow_worn: the frame has no data of its surfaces' shaders");
  return data;
}

// What the CPU writes for the frame: the words of what draws let by, from the start on, as they name their records from there; the
// bodies; the images of what glows; and where shaders are asked, their surfaces' looks and the values, both as the materials' FrameData has them.
struct FrameLayout {
  Bytes bodies = 0, images = 0, looks = 0, values = 0, bytes = 0;
};
FrameLayout frame_of(const FrameData& d) {
  const Shining& g = *d.shining;
  FrameLayout f;
  f.bodies = (g.takes.bytes() + 15) / 16 * 16;
  f.images = f.bodies + g.bodies.size() * sizeof(abi::Body);
  f.looks = (f.images + g.images * sizeof(view3d::abi::RayImage) + 15) / 16 * 16;
  f.values = f.looks;
  if (!g.codes.empty()) f.values += d.materials->looks().size() * sizeof(materials::Look);
  f.bytes = std::max<Bytes>(16, f.values + (g.codes.empty() ? 0 : 4ull * d.materials->value_words()));
  return f;
}

struct Parts {  // the passes as they stand in the fragment, for a shape
  cells::Passes tree;
  Fragment fragment;
  std::array<U, std::size(kNames)> at{};
  U worn = 0;  // the first of the authors' kernels, a pass each
};
Parts parts_of(U key_bits, std::size_t surfaces, std::size_t works, bool scene, U codes) {
  constexpr U on = gpu::kStageCompute;
  using enum gpu::Access;
  Parts p{cells::Passes({key_bits, sizeof(abi::Sum)}, {SlotRef::own(Work), SlotRef::own(Args), SlotRef::output(), Rows}), {}, {}};
  Fragment& f = p.fragment;
  f.cpu = true;
  f.slots = {{"work"}, {"args"}, {"frame", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"rows", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"shines", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  const auto add = [&](Kernel k, bool indirect, U table, bool geometry = false) {
    PassTemplate t;
    t.name = kNames[k];
    t.uses = {{SlotRef::own(Work), ReadWrite, on}, indirect ? UseTemplate{SlotRef::own(Args), Read, gpu::kStageIndirect} : UseTemplate{SlotRef::own(Args), ReadWrite, on},
              {SlotRef::output(), ReadWrite, on}, {SlotRef::own(Frame), Read, on}, {SlotRef::own(table), Read, on}};
    if (geometry) {
      for (std::size_t j = 0; j < surfaces; ++j) t.uses.push_back({SlotRef::input(0, std::int32_t(j)), Read, on});
      for (std::size_t j = 0; j < works; ++j) t.uses.push_back({SlotRef::input(1, std::int32_t(j)), Read, on});
    }
    if (k == Send && scene) t.uses.push_back({SlotRef::input(2), Read, on});
    t.table = table;
    t.cost = Cost{Cost::Fs::fs(1'000'000'000'000), {}, {}};  // provisional: a millisecond
    p.at[k] = U(f.passes.size());
    f.passes.push_back(std::move(t));
  };
  add(Try, false, Shines, true), add(Choose, false, Rows), add(Starts, false, Shines, true);
  p.at[Runs] = ~0u;
  if (codes) add(Runs, false, Shines, true);
  add(Cut, true, Shines, true);
  p.worn = U(f.passes.size());
  for (U k = 0; k < codes; ++k) {
    PassTemplate t;
    t.name = "glow.worn";
    t.uses = {{SlotRef::own(Work), ReadWrite, on}, {SlotRef::own(Args), Read, gpu::kStageIndirect}, {SlotRef::own(Frame), Read, on}};
    t.cost = Cost{Cost::Fs::fs(1'000'000'000'000), {}, {}};
    f.passes.push_back(std::move(t));
  }
  p.tree.order(f, "glow");
  add(Sorted, true, Rows);
  p.tree.sums(f, "glow");
  add(Pack, true, Rows), add(MapArgs, false, Rows), add(Send, true, Rows), add(RunParts, true, Rows), add(Run, true, Rows), add(Texels, true, Rows);
  // Whoever is the first to name a slot has it new.
  for (U use = 0; use < 3; ++use)
    if (auto first = std::ranges::find_if(f.passes, [&](const PassTemplate& t) { return t.uses.size() > use && t.uses[use].access != Read; }); first != f.passes.end()) first->uses[use].access = Write;
  return p;
}
Parts parts_of(const Node& n) { return parts_of(n.params[1].u, n.inputs[0].size(), n.inputs[1].size(), !n.inputs[2].empty(), n.params.size() > 2 ? n.params[2].u : 0); }

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const FrameData& data = data_of(c.frame, *c.nodes[0]);
    const Shining& g = *data.shining;
    const Bytes product = layout_of(g.room).bytes;
    s.slots = {scratch_of(data).bytes, kAllArgs + 16 * g.codes.size(), frame_of(data).bytes, 256,
               sizeof(Build) + g.shines.size() * (sizeof(ShineRecord) + (g.codes.empty() ? 0 : sizeof(WornRecord))) + g.codes.size() * sizeof(CodeRecord)};
    if (c.slot_bytes_limit && std::max(product, s.slots[Work]) > c.slot_bytes_limit)
      s.error = "engine.glow: what gives off light here needs " + std::to_string(std::max(product, s.slots[Work])) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit);
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void cpu(const CpuContext& c) {
  const FrameData& data = data_of(c.frame, *c.nodes[0]);
  const Shining& g = *data.shining;
  const FrameLayout f = frame_of(data);
  std::byte* to = c.stream[Frame].data();
  if (!g.takes.words.empty()) g.takes.put(data.view.get(), U(scene::scene3_steps(*g.description) / 2), to, 0);
  std::memcpy(to + f.bodies, g.bodies.data(), g.bodies.size() * sizeof(abi::Body));
  Bytes image = f.images;
  for (const Shining::Shine& x : g.shines)
    if (x.image >= 0) data.view->put_ray_image(x.draw, std::size_t(x.image), to + image), image += sizeof(view3d::abi::RayImage);
  if (g.codes.empty()) return;
  const materials::FrameData& m = *data.materials;
  for (const auto& look : m.looks()) {
    const scene::Draw3& w = g.description->scene3->draw(look.draw);
    materials::Look l;
    for (std::size_t k = 0; k < 3; ++k) l.own[k][3] = w.material.base_color[k];
    l.values = U((f.values - f.looks) / 4) + m.calls()[look.call].values, l.code = m.calls()[look.call].code;
    if (w.shader->point == schema::ShaderPoint::Matter) l.lamps = U(std::lround(std::clamp(w.material.metalness, 0.f, 1.f) * 65535)) | U(std::lround(std::clamp(w.material.roughness, 0.f, 1.f) * 65535)) << 16;
    std::memcpy(to + f.looks + std::size_t(&look - m.looks().data()) * sizeof l, &l, sizeof l);
  }
  for (const auto& call : m.calls()) materials::put_values(m, call, scene::scene3_steps(*g.description) / 2, to + f.values + 4ull * call.values);
}

/// What add_worn hands on: by the shader's place in the package the pipeline of its kernel, or -1.
struct Worn {
  std::shared_ptr<const package::Package> package;
  std::vector<std::int64_t> pipeline;
};

void record(RecordContext& c, const Worn* by) {
  const FrameData& data = data_of(c.frame, *c.nodes[0]);
  const Shining& g = *data.shining;
  const Parts parts = parts_of(*c.nodes[0]);
  const Scratch in = scratch_of(data);
  const Layout out = layout_of(g.room);
  const FrameLayout frame = frame_of(data);
  const cells::Shape shape{g.key_bits, sizeof(abi::Sum)};
  const auto address = [&](const gpu::PassEncoder& e, U use) { return e.address(c.uses[use].at(0)); };
  const auto tree_at = [&](const gpu::PassEncoder& e) {
    cells::At a;
    a.scratch = address(e, 0), a.args = address(e, 1), a.product = address(e, 2);
    a.items = a.scratch + in.starts + 4ull * g.triangles;
    a.things = a.product + out.pieces;
    return a;
  };
  if (parts.tree.record(c, g.room, 0, tree_at)) return;
  if (c.template_index >= parts.worn && c.template_index < parts.worn + g.codes.size()) {
    const U k = c.template_index - parts.worn;
    const materials::FrameData& m = *data.materials;
    if (const auto& held = m.shaders().residents(); held && held->size() && held->pin(c).size() != held->size()) return;  // refused
    const auto call = std::ranges::find_if(m.calls(), [&](const auto& x) { return x.of->of->program == g.codes[k].program; });
    const package::Shader& shader = m.shaders().package().shaders()[call->of->shader];
    const std::int64_t place = by->package->find(shader);
    if (place < 0 || by->pipeline[std::size_t(place)] < 0) throw std::logic_error("the shader \"" + shader.name + "\" gives light and has no kernel that says so; build the package again");
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    const Bytes work = address(*e, 0);
    const ShiningPush push{work + in.points, work + in.runs + k * kRunBytes, e->address(c.uses[2].at(0)) + frame.looks, work + in.pieces, work + in.tree.keys};
    e->dispatchIndirect(c.pipelines[std::size_t(by->pipeline[std::size_t(place)])], &push, sizeof push, c.uses[1].at(0), kWornArgs + 16 * k);
    return e->end();
  }
  const auto kernel = Kernel(std::ranges::find(parts.at, c.template_index) - parts.at.begin());
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  const cells::At a = tree_at(*e);
  gpu::Pipeline* pipeline = c.pipelines[cells::kKernels + kernel];
  const U blocks = (g.triangles + kTriangles - 1) / kTriangles;
  const auto indirect = [&](const auto& push, Bytes at) { e->dispatchIndirect(pipeline, &push, sizeof push, c.uses[1].at(0), at); };
  if (row.bytes.empty()) return e->end();  // the recording is refused
  const Bytes bodies = address(*e, 3) + frame.bodies;
  if (kernel <= Sorted) {
    Build b{};
    const bool geometry = c.tmpl.table == U(Shines);
    b.shines = row.address + sizeof b, b.bodies = bodies, b.tried = a.scratch + in.tried, b.starts = a.scratch + in.starts;
    b.args = a.args + kCutArgs, b.pieces = a.scratch + in.pieces, b.keys = a.scratch + in.tree.keys;
    b.sorted = a.product + out.pieces, b.order = a.scratch + cells::order_at(shape, in.tree);
    b.shine_count = U(g.shines.size()), b.triangles = g.triangles, b.room = g.room.items, b.bits = g.room.bits;
    if (!g.codes.empty()) {
      b.worn = b.shines + g.shines.size() * sizeof(ShineRecord), b.codes = b.worn + g.shines.size() * sizeof(WornRecord), b.code_count = U(g.codes.size());
      b.runs = a.scratch + in.runs, b.points = a.scratch + in.points, b.worn_args = a.args + kWornArgs;
      std::ranges::copy(g.eye.at, b.eye), std::ranges::copy(g.eye.ahead, b.ahead), b.tall = g.eye.tall, b.perspective = g.eye.perspective;
      for (std::size_t k = 0; k < 3; ++k) b.anchor[k] = float(g.anchor[k]);
    }
    std::memcpy(row.bytes.data(), &b, sizeof b);
    if (geometry && !g.codes.empty()) {
      const materials::FrameData& m = *data.materials;
      std::byte* to = row.bytes.data() + (b.worn - row.address);
      for (std::size_t k = 0; k < g.shines.size(); ++k, to += sizeof(WornRecord)) {
        const Shining::Shine& x = g.shines[k];
        if (x.code < 0) continue;
        const view3d::abi::ImageHead head = materials::corners_of(m, x.draw);
        WornRecord r{};
        std::memcpy(&r.skin, &head.skin, sizeof r.skin);
        r.uv[0] = head.uv[0], r.uv[1] = head.uv[1], r.color = head.color, r.value = head.value, r.across = head.across, r.down = head.down;
        r.reads = reads_of(data, g.codes[std::size_t(x.code)]), r.code = U(x.code);
        r.look = U(std::ranges::find(m.looks(), x.draw, &materials::FrameData::Look::draw) - m.looks().begin());
        std::memcpy(to, &r, sizeof r);
      }
      to = row.bytes.data() + (b.codes - row.address);
      for (const Shining::Code& k : g.codes) {
        const CodeRecord r{k.from, k.to, words_of(reads_of(data, k))};
        std::memcpy(to, &r, sizeof r), to += sizeof r;
      }
    }
    if (geometry) {
      const auto pins = data.view->residents() ? data.view->residents()->pin(c) : std::span<const Bytes>{};  // formulas alone have none
      if (data.view->residents() && pins.empty()) return e->end();
      std::byte* to = row.bytes.data() + sizeof b;
      Bytes image = address(*e, 3) + frame.images;
      const U first_work = 5 + U(g.surfaces.size());
      for (const Shining::Shine& x : g.shines) {
        ShineRecord r{};
        const scene::Draw3& w = g.description->scene3->draw(x.draw);
        const Bytes streams = x.surface >= 0 ? address(*e, 5 + U(x.surface)) : 0;
        if (w.kind == scene::Draw3::Kind::Mesh) {
          const auto mesh = data.view->mesh(x.draw);
          r.vertices = pins[mesh.place], r.indices = pins[mesh.place] + mesh.index_offset;
        } else {
          r.vertices = streams + x.vertices;
          r.indices = w.kind == scene::Draw3::Kind::Shape ? pins[data.view->residence->faces.at(w.shape->mesh)] : streams + x.indices;
        }
        if (x.image >= 0) r.image = image, image += sizeof(view3d::abi::RayImage);
        if (!g.takes.words.empty()) r.takes = address(*e, 3);
        if (x.places >= 0) {
          const Bytes work = address(*e, first_work + U(x.places));
          r.rows = work + 4 * x.matrices, r.which = work + 4 * x.which;
        }
        if (x.looks >= 0) r.light = address(*e, first_work + U(x.looks)) + 4 * x.own_light;
        if (x.fades >= 0) r.fade = address(*e, first_work + U(x.fades)) + 4 * x.own_fade;
        std::ranges::copy(x.own, r.own), std::ranges::copy(x.below, r.below), std::ranges::copy(x.light, r.glow);
        r.part = x.part, r.first = x.first, r.triangles = x.triangles, r.body = x.body, r.child = x.child, r.draw = x.draw, r.flags = x.flags, r.every = x.every;
        r.worn = x.code >= 0 ? 1 + U(&x - g.shines.data()) : 0;
        std::memcpy(to, &r, sizeof r), to += sizeof r;
      }
    }
    const BuildPush push{row.address};
    if (kernel == Choose || kernel == Runs) e->dispatch(pipeline, &push, sizeof push, 1);
    else if (kernel == Try || kernel == Starts) e->dispatch(pipeline, &push, sizeof push, blocks);
    else indirect(push, kCutArgs);
  } else if (kernel == Pack) {
    const Packed to{a.product + out.cells, a.product + out.walk};
    cells::At mine = a;
    mine.packed = row.address + cells::kRowBytes;
    parts.tree.put(row.bytes, g.room, mine);
    std::memcpy(row.bytes.data() + cells::kRowBytes, &to, sizeof to);
    indirect(BuildPush{row.address}, cells::args_at(cells::Args::All));
  } else {
    Maps m{};
    m.head = a.product + out.tree.head, m.leaves = a.product + out.tree.leaves, m.cells = a.product + out.tree.cells, m.pairs = a.product + out.tree.pairs;
    m.lit = a.product + out.cells, m.pieces = a.product + out.pieces, m.bodies = bodies, m.args = a.args + kMapArgs;
    m.rows = a.scratch + in.rows, m.parts = a.scratch + in.parts, m.sums = a.scratch + in.sums;
    m.kept = a.product + out.kept, m.running = a.product + out.running, m.texels = a.product + out.maps, m.owners = a.product + out.owners;
    m.room = g.room.cells;
    std::memcpy(row.bytes.data(), &m, sizeof m);
    MapsPush push{row.address};
    if (kernel == Send && c.uses.size() > 5) push.asks = 1, push.scene = e->handle(c.uses[5].at(0));
    if (kernel == MapArgs) e->dispatch(pipeline, &push, sizeof push, 1);
    else indirect(push, kMapArgs + (kernel == Send ? 0 : kernel == Texels ? 16 : 32));
  }
  e->end();
}

}  // namespace

void ensure_form(Registry& r) {
  if (r.form(kForm)) return;
  Component c;
  c.name = "cells", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4;
  std::string error;
  if (!r.add_form({kForm, {c}, ""}, &error)) throw std::logic_error("glow: " + error);
}

namespace {
NodeKind kind_of(bool worn) {
  NodeKind k;
  k.id = worn ? kWornKind : kKind, k.stage = Stage::Data;
  PortDecl data;
  data.domain = Domain::Data, data.structure = Structure::Records, data.list = true;
  k.inputs = {data, data, data};
  k.inputs[0].name = "surfaces", k.inputs[1].name = "rows", k.inputs[2].name = "scene";
  ParamDecl shines, bits, codes;
  shines.name = "shines", shines.type = ParamType::Hash;
  bits.name = "key_bits", bits.type = ParamType::U32, bits.shape = true;
  codes.name = "codes", codes.type = ParamType::U32, codes.shape = true;
  k.params = {shines, bits};
  if (worn) k.params.push_back(codes);
  k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  k.reuse = Reuse::Shared;
  return k;
}

Implementation implementation_of(std::shared_ptr<const package::Package> package) {
  const bool worn = package != nullptr;
  Implementation i;
  i.kind = worn ? kWornKind : kKind, i.id = kImplementation, i.group = kGroup;
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
  i.forms = {kForm, "", {{exprnodes::kForm, shapes::kForm}, {rows::kForm}, {rays::kSceneForm}}};
  const auto pieces = shaders::pieces(), sums = shaders::sums(), maps = shaders::maps();
  cells::declare(i.exec, sums);
  i.exec.modules.push_back(pieces), i.exec.modules.push_back(maps);
  constexpr const char* kEntries[] = {"csTry", "csChoose", "csStarts", "csRuns", "csPieces", "csSorted", "csPack", "csMapArgs", "csMaps", "csRunParts", "csRun", "csTexels"};
  static_assert(std::size(kEntries) == std::size(kNames));
  for (U j = 0; j < std::size(kEntries); ++j) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{j <= Sorted ? pieces : j == Pack ? sums : maps, kEntries[j], kNames[j]});
  auto by = std::make_shared<Worn>();
  for (std::size_t k = 0; worn && k < package->shaders().size(); ++k) {
    const package::Shader& s = package->shaders()[k];
    by->pipeline.push_back(s.shines ? std::int64_t(i.exec.pipelines.size()) : -1);
    if (!s.shines) continue;
    i.exec.modules.push_back(s.shines);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{s.shines, s.shines->entries[0].name, "glow.worn." + s.name});
  }
  by->package = std::move(package);
  i.exec.plan = [worn](std::span<const NodeShape> s, const PlanContext&) {
    const NodeShape& n = s[0];
    return parts_of(n.param("key_bits")->u, n.inputs[0].size(), n.inputs[1].size(), !n.inputs[2].empty(), worn ? n.param("codes")->u : 0).fragment;
  };
  i.exec.sizes = sizes;
  i.exec.outputs = [](const SizeContext& c) {
    // What `sizes` refuses is laid out at the least, so that its refusal is the one that is named.
    const auto& data = regions::FrameContext::from(c.frame).producers.glow;
    return std::vector<std::vector<Bytes>>{{data && data->shining ? layout_of(data->shining->room).bytes : 256}};
  };
  i.exec.cpu = cpu, i.exec.record = [by](RecordContext& c) { record(c, by.get()); };
  return i;
}

void add_to(Registry& r, std::shared_ptr<const package::Package> package) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("glow: " + error); };
  const char* const kind = package ? kWornKind : kKind;
  require(r.add_kind(kind_of(package != nullptr), &error));
  require(r.add_implementation(implementation_of(std::move(package)), &error));
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(kind, cls, {kGroup}, &error));
}
}  // namespace

void register_glow(Registry& r) {
  ensure_form(r), rows::ensure_form(r), shapes::ensure_form(r), exprnodes::ensure_streams_form(r);
  add_to(r, nullptr);
}

void add_worn(Registry& r, std::shared_ptr<const package::Package> package) {
  if (!package || !r.kind(kKind) || std::ranges::none_of(package->shaders(), [](const package::Shader& s) { return s.shines != nullptr; })) return;
  add_to(r, std::move(package));
}

}  // namespace palladion::render::glow
