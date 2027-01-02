#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/bodies.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/pictures/map.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/lines.h"
#include "palladion/render/view3d/lines_halo.h"
#include "palladion/render/shapes/form.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
constexpr U kFold = 32768, kBlock = 256, kRows = 64;  // copies.slang's
static_assert(kMostCopyUnits == kBlock * kBlock);
static_assert(sizeof(abi::CopiesPush) == shaders::push::copies::gPush::size);

const Copies& copies_of(const void* frame) {
  const auto& c = regions::FrameContext::from(frame).producers.copies;
  if (!c) throw std::invalid_argument("the frame context holds no copies (view3d::Copies)");
  return *c;
}

enum Slot : U { Input, Draws, Scratch };
enum Pass : U { Test, Blocks, Starts, Before, Write, Arguments };

Bytes scratch_bytes(const Copies& c) { return 4 * (4 * Bytes(c.head.units) + 2 * kBlock + 2 * (Bytes(c.head.units) + 1)); }

Fragment plan(const NodeShape& node) {
  using enum gpu::Access;
  constexpr U cs = gpu::kStageCompute;
  Fragment f;
  f.cpu = true;
  f.slots = {{"steps", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"draws", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"counts"}};
  const auto in = [](U slot) { return UseTemplate{SlotRef::own(slot), Read, cs}; };
  const auto pass = [&](std::string name, std::vector<UseTemplate> uses, const char* axis, Bytes unit) {
    PassTemplate p;
    p.name = std::move(name), p.uses = std::move(uses);
    // Provisional: the fixed term is engine.rows'; a unit is 64 rows at every step.
    p.cost = Cost{Cost::Fs::fs(25'000'000'000), Cost::Fs::fs(unit), {}};
    if (axis) p.cut = CutAxis{axis, 1, std::nullopt};
    f.passes.push_back(std::move(p));
  };
  const auto with_boxes = [&](std::vector<UseTemplate> uses) {
    for (U k = 0; k < node.inputs[1].size(); ++k) uses.push_back({SlotRef::input(1, std::int32_t(k)), Read, cs});
    return uses;
  };
  const auto with_forms = [&](std::vector<UseTemplate> uses) {
    if (!node.inputs[2].empty()) uses.push_back({SlotRef::input(2, 0), Read, cs});
    return uses;
  };
  const auto with_rows = [&](std::vector<UseTemplate> uses) {  // last, each work once: there are no two alike (rows::copies_works_of)
    for (U k = 0; k < node.inputs[0].size(); ++k) uses.push_back({SlotRef::input(0, std::int32_t(k)), Read, cs});
    return uses;
  };
  pass("copies.test", with_rows(with_forms(with_boxes({in(Input), in(Draws), {SlotRef::own(Scratch), Write, cs}}))), "units", 48'000'000);
  pass("copies.blocks", {in(Input), {SlotRef::own(Scratch), ReadWrite, cs}}, "blocks", 24'000'000);
  pass("copies.starts", {in(Input), {SlotRef::own(Scratch), ReadWrite, cs}, {SlotRef::output(Port::Main), Write, cs}}, nullptr, 0);
  pass("copies.before", {in(Input), {SlotRef::own(Scratch), ReadWrite, cs}}, "blocks", 24'000'000);
  pass("copies.write", with_rows(with_forms({in(Input), in(Scratch), in(Draws), {SlotRef::output(Port::Main), ReadWrite, cs}})), "units", 48'000'000);
  pass("copies.arguments", {in(Input), in(Scratch), {SlotRef::output(Port::Main), ReadWrite, cs}}, nullptr, 0);
  f.passes[Pass::Test].table = f.passes[Pass::Write].table = Draws;
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const Copies& all = copies_of(c.frame);
    if (const Bytes most = std::max(all.bytes(), scratch_bytes(all)); c.slot_bytes_limit && most > c.slot_bytes_limit)
      s.error = "engine.copies: the copies need " + std::to_string(most) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit);
    if (c.nodes.front()->inputs[0].size() != all.works.size()) s.error = "engine.copies: the frame's rows are not the node's inputs";
    if (c.nodes.front()->inputs[1].size() != all.boxes) s.error = "engine.copies: the frame's posed meshes are not the node's inputs";
    if (c.nodes.front()->inputs[2].size() != all.formed) s.error = "engine.copies: the frame's table of forms is not the node's input";
    if (!s.error.empty()) return s;
    const U units = std::max(all.head.units, 1u);  // where what is copied has no triangle there are none
    s.counts = {{"units", units, std::nullopt}, {"blocks", (units + kBlock - 1) / kBlock, std::nullopt}};
    s.slots = {sizeof(abi::CopyHead) + all.places.size() * sizeof(abi::CopyStep) + all.params.size() * sizeof(abi::CopyParam), std::max<std::size_t>(all.draws.size(), 1) * sizeof(abi::CopyDraw), scratch_bytes(all)};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void upload(const CpuContext& c) {
  const Copies& all = copies_of(c.frame);
  std::memcpy(c.stream[Input].data(), &all.head, sizeof all.head);
  std::memcpy(c.stream[Input].data() + sizeof all.head, all.places.data(), all.places.size() * sizeof(abi::CopyStep));
  std::memcpy(c.stream[Input].data() + 4 * Bytes(all.head.params_at), all.params.data(), all.params.size() * sizeof(abi::CopyParam));
}

void record(RecordContext& c) {
  const Copies& all = copies_of(c.frame);
  const U pass = c.template_index;
  auto* e = c.open();
  if (!e) return;
  const auto address = [&](SlotRef slot) {
    const auto it = std::ranges::find(c.tmpl.uses, slot, &UseTemplate::slot);
    return it == c.tmpl.uses.end() ? Bytes(0) : e->address(c.uses[std::size_t(it - c.tmpl.uses.begin())][0]);
  };
  abi::CopiesPush push{0, address(SlotRef::own(Input)), address(SlotRef::own(Scratch)), address(SlotRef::output(Port::Main)), U(c.chunk.begin), U(c.chunk.end)};
  if (pass == Test || pass == Write) {
    const TableRow row = c.table(*e);
    if (row.bytes.empty()) return;  // the recording is refused
    const Bytes forms = address(SlotRef::input(2, 0));
    const auto rows_at = [&](U work) { return e->address(c.uses[c.uses.size() - all.works.size() + work][0]); };
    for (std::size_t i = 0; i < all.draws.size(); ++i) {
      const auto& d = all.draws[i];
      abi::CopyDraw to = d.draw;
      const rows::Layout l = rows::layout_of(*all.works[d.work]);
      const Bytes at = rows_at(d.work);
      to.which = at + 4 * l.which, to.matrices = at + 4 * l.matrices;
      if (d.values != UINT32_MAX) {
        const rows::Layout of = rows::layout_of(*all.works[d.values]);
        to.values = rows_at(d.values);
        for (U& own : to.own)
          if (own != UINT32_MAX) own = U(of.kept.at(own));
      }
      if (d.worded) to.forms = forms + sizeof(U) * d.forms_from;
      if (pass == Test && d.boxes != UINT32_MAX) to.boxes = e->address(c.uses[3 + d.boxes][0]) + d.box * Bytes(shapes::kBoxBytes);
      to.which_stride = U(l.which_of(1) - l.which), to.matrix_stride = U(l.matrices_of(1) - l.matrices);
      std::memcpy(row.bytes.data() + i * sizeof to, &to, sizeof to);
    }
    push.draws = row.address;
  }
  const bool whole = pass == Starts || pass == Arguments;
  if (!all.head.units) push.end = push.base;
  const U count = whole ? 1 : push.end - push.base;
  if (count) e->dispatch(c.pipelines[pass], &push, sizeof push, std::min(count, kFold), (count + kFold - 1) / kFold);
  e->end();
}

}  // namespace

const Copies& Copies::of_frame(const void* frame, const FrameData& view) {
  const Copies& c = copies_of(frame);
  if (c.view.get() != &view) throw std::invalid_argument("copies: the frame's are of another view");
  return c;
}

abi::CopiedPlaces Copies::seen_at(U now, std::span<const U> then, bool between) const {
  abi::CopiedPlaces out{view->chunk_count(), head.bits, head.chunks_at, U(places_of(now) / 4), {}, {}, {}, between, 0};
  if (then.size() > std::size(out.then)) throw std::invalid_argument("copies: more steps than are told apart");
  for (std::size_t k = 0; k < then.size(); ++k) out.then[k] = U(places_of(then[k]) / 4);
  const scene::Vec3d& origin = view->source->scene3->origin;
  for (std::size_t k = 0; k < 3; ++k) out.origin_high[k] = float(origin[k]), out.origin_low[k] = float(origin[k] - double(out.origin_high[k]));
  return out;
}

std::shared_ptr<const Copies> Copies::of(std::shared_ptr<const FrameData> view, U margin) {
  auto out = std::make_shared<Copies>();
  const FrameData& f = *view;
  const scene::Scene3& s = *f.source->scene3;
  const DrawList& list = *f.set->list;
  out->view = view, out->margin = margin, out->steps = f.view3d.steps3d;
  out->works = rows::copies_works_of(s);
  const U bits = f.triangle_ids().bits;
  abi::CopyHead& h = out->head;
  h = {};
  h.steps = out->steps, h.bits = bits, h.size[0] = f.width, h.size[1] = f.height;
  h.reach[0] = 1 + 2 * float(margin) / f.width, h.reach[1] = 1 + 2 * float(margin) / f.height;
  if (margin == kEverywhere) h.reach[0] = h.reach[1] = INFINITY;
  std::vector<std::pair<U, regions::Box>> boxes;
  std::unordered_map<U, std::pair<U, shapes::Member>> posed;  // of the copied draws whose points are worked out for the frame: which input has their boxes
  for (const shapes::Group& g : shapes::groups_of(s))
    if (g.copied) {
      for (const shapes::Member& m : g.members) posed.emplace(m.draw, std::pair(out->boxes, m));
      ++out->boxes;
    }
  const std::vector<shapes::FormWords> table = shapes::copy_words(*f.source);
  out->formed = !table.empty();
  Bytes units = 0, chunks = 0, places = 0;
  U kind = 0;
  for (const DrawList::Copied& c : list.copied) {
    const scene::Draw3& draw = s.draw(c.draw);
    if (draw.kind == scene::Draw3::Kind::Kernel)
      throw std::invalid_argument("copies: a surface given as a formula is not drawn as copies yet; a mesh is (entity " + std::to_string(draw.entity) + ")");
    const U triangles = f.index_count(c.draw) / 3;
    if (!triangles) continue;
    for (; kind < U(c.kind); ++kind) h.first_unit[kind + 1] = U(units), h.first_chunk[kind + 1] = U(chunks);
    Draw d{};
    d.work = U(std::ranges::find(out->works, draw.copied->places->hash, [](const auto& w) { return w->hash; }) - out->works.begin());
    d.draw.rows = c.rows, d.draw.child = draw.copied->child;
    d.draw.first_unit = U(units), d.draw.units = (c.rows + kRows - 1) / kRows, d.draw.kind = U(c.kind);
    d.draw.first_step = U(boxes.size()) * out->steps;
    const U run = U(std::ranges::upper_bound(list.runs, c.draw) - list.runs.begin()) - 1, flags = list.flags[c.draw];
    // The places are one more run, after the scene's (view.cpp, put_table).
    d.draw.chunk = {c.draw, 0, run << abi::kRunFrom | flags, U(list.runs.size()) << abi::kRunFrom | flags, f.set->mesh_of[c.draw], 0, triangles, 0};
    d.draw.look = f.view3d.look(s, c.draw);
    const auto& own = draw.copied->own;
    std::ranges::copy(own, d.draw.own);
    if (draw.color_by && own[0] != UINT32_MAX)
      throw std::invalid_argument("copies: a surface is coloured by value and has a colour for each copy (entity " + std::to_string(draw.entity) + "); it can have one of the two");
    if (draw.copied->looks)
      d.values = U(std::ranges::find(out->works, draw.copied->looks->hash, [](const auto& w) { return w->hash; }) - out->works.begin());
    if (std::ranges::any_of(own, [](U k) { return k != UINT32_MAX; }))
      d.draw.chunk.looks = d.draw.chunk.places, out->looks = true;  // of the run of the places: numbered as they are
    d.draw.params = U(out->params.size()), d.draw.param_count = U(draw.copied->params.size());
    if (d.draw.param_count) {
      const eval::RowPlan& plan = out->works[d.values]->ask->plan;
      const rows::Layout l = rows::layout_of(*out->works[d.values]);
      for (const scene::Copied::Param& p : draw.copied->params)
        out->params.push_back({U(l.kept.at(p.value) + p.component), plan.values[plan.wanted.at(p.value)].width | (p.bare ? abi::kBareParam : 0)});
    }
    // Larger is along the axes of the copied thing, which would draw out a bend with it: what has a part whose points are worked out stays as it is.
    d.draw.thins = draw.copied->thins && std::ranges::none_of(list.copied, [&](const DrawList::Copied& o) {
      const scene::Draw3& other = s.draw(o.draw);
      return other.kind == scene::Draw3::Kind::Shape && other.copied->child == draw.copied->child && other.copied->places->hash == draw.copied->places->hash;
    });
    if (draw.shader) h.own_stride = std::max(h.own_stride, 1 + d.draw.param_count);
    d.draw.chunks = U((Bytes(triangles) + (Bytes(1) << bits) - 1) >> bits);
    units += d.draw.units, chunks += Bytes(c.rows) * d.draw.chunks, places += c.rows;
    if (units > kMostCopyUnits || ((chunks + f.chunk_count()) << bits) > UINT32_MAX / 3)  // an indirect draw counts corners
      throw std::invalid_argument("copies: " + std::to_string(places) + " copies of parts with " + std::to_string(triangles) + " triangles and more in one frame are over what it numbers");
    if (draw.kind == scene::Draw3::Kind::Shape) {
      if (scene::shape_changes(draw)) d.draw.bends = abi::kBends;
      const shapes::Member& m = posed.at(c.draw).second;
      d.boxes = posed.at(c.draw).first, d.box = m.box;
      d.draw.chunk.mesh = U(f.set->meshes.size() + (list.surface(c.draw) - list.surfaces.data()));
      if (shapes::words_of(table, c.draw)) d.draw.form_words = U(m.layout.bytes() / 4);
    }
    if (const shapes::FormWords* words = shapes::words_of(table, c.draw)) {
      d.worded = true, d.forms_from = words->first;
      if (draw.kind == scene::Draw3::Kind::Mesh)
        for (std::size_t k = 0; k < shapes::kRungs; ++k) {
          const shapes::Rung r = f.mesh(c.draw).rungs[k];
          d.draw.rungs[k][0] = r.first, d.draw.rungs[k][1] = r.count / 3;
        }
    }
    boxes.emplace_back(c.draw, draw.kind == scene::Draw3::Kind::Mesh ? f.mesh(c.draw).bounds : regions::Box{});
    out->draws.push_back(d);
  }
  for (; kind < 4; ++kind) h.first_unit[kind + 1] = U(units), h.first_chunk[kind + 1] = U(chunks);
  h.draws = U(out->draws.size()), h.units = U(units), h.places = U(places);
  h.chunks_at = abi::kCopiesChunks;
  const Bytes at = (h.chunks_at + chunks * (sizeof(abi::Chunk) / 4) + 3) & ~Bytes(3);
  if (at > UINT32_MAX) throw std::invalid_argument("copies: too many triangles to list");
  h.places_at = U(at);
  if (const Bytes looks = at + Bytes(out->steps) * places * (sizeof(abi::Place) / 4); out->looks && looks > UINT32_MAX) throw std::invalid_argument("copies: too many places to list");
  else if (const Bytes own = looks + (out->looks ? places * (sizeof(abi::Look) / 4) : 0); h.own_stride && own > UINT32_MAX) throw std::invalid_argument("copies: too many places to list");
  else h.looks_at = U(looks), h.own_at = U(own);
  h.params_at = U((sizeof(abi::CopyHead) + boxes.size() * out->steps * sizeof(abi::CopyStep)) / 4);
  out->places = prepare_copies(*f.source, f.width, f.height, out->steps, boxes);
  return out;
}

NodeRef add_copies(GraphBuilder& b, const scene::FrameDescription& d, U width, U height, U margin) {
  std::vector<graph::Input> rows;
  for (const auto& w : rows::copies_works_of(*d.scene3)) rows.push_back(graph::Input::of(rows::add(b, *w)));
  std::vector<graph::Input> boxes;
  for (const shapes::Group& g : shapes::groups_of(*d.scene3))
    if (g.copied) boxes.push_back(graph::Input::of(boxes_node(b, *d.scene3, g)));
  // The list says of each copy which run its material is in, and the scene's hash doesn't tell where a run ends.
  std::vector<U> runs;
  for (const auto& placed : d.scene3->runs) runs.push_back(U(placed.first));
  return b.add(kCopies, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::of(ir::blake3({reinterpret_cast<const std::uint8_t*>(runs.data()), runs.size() * sizeof(U)})),
                         Value::u32(width), Value::u32(height), Value::u32(margin)}, {rows, boxes, graph::copy_words(b, d)});
}

void register_copies_kind(Registry& r) {
  NodeKind k;
  k.id = kCopies;
  k.stage = Stage::Data;
  k.conversion = Conversion::None;
  k.scene_form = SceneForm::None;
  PortDecl rows;
  rows.name = "rows";
  rows.domain = Domain::Data;
  rows.structure = Structure::Records;
  rows.list = true;
  PortDecl boxes = rows;
  boxes.name = "boxes";
  PortDecl forms = rows;
  forms.name = "forms";
  k.inputs = {rows, boxes, forms};
  const auto param = [](std::string name, ParamType type) {
    ParamDecl p;
    p.name = std::move(name), p.type = type;
    return p;
  };
  k.params = {param("view", ParamType::Hash), param("scene3", ParamType::Hash), param("runs", ParamType::Hash), param("width", ParamType::U32), param("height", ParamType::U32),
              param("margin", ParamType::U32)};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.ids = false;
  k.reuse = Reuse::Shared;
  k.stochastic = false;
  k.frame_cache = false;
  ensure_surface_forms(r);
  std::string error;
  if (!r.add_kind(std::move(k), &error)) throw std::logic_error("copies: " + error);
}

std::vector<std::string> surface_forms() { return {exprnodes::kForm, shapes::kForm, kLinesForm, pictures::kMapForm, kCopiesForm}; }
void ensure_surface_forms(Registry& r) {
  exprnodes::ensure_streams_form(r), shapes::ensure_form(r), shapes::ensure_boxes_form(r), shapes::ensure_table_form(r), ensure_lines_form(r), ensure_bodies_form(r), ensure_halo_form(r), pictures::ensure_map_form(r);
  if (r.form(kCopiesForm)) return;
  Component bytes;
  bytes.name = "copies";
  bytes.kind = gpu::SlotKind::Bytes;
  bytes.record_bytes = 16;
  std::string error;
  if (!r.add_form({kCopiesForm, {bytes}, ""}, &error)) throw std::logic_error("copies: " + error);
}

void register_copies(Registry& r) {
  const auto module = shaders::copies();
  Implementation i;
  i.kind = kCopies;
  i.id = "copies";
  i.group = "copies";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kCopiesForm, "", {{rows::kForm}, {shapes::kBoxesForm}, {shapes::kTableForm}}};
  i.exec.modules = {module};
  for (const char* entry : {"copiesTest", "copiesBlocks", "copiesStarts", "copiesBefore", "copiesWrite", "copiesArguments"})
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, entry});
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front()); };
  i.exec.sizes = sizes;
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<Bytes>>{{copies_of(c.frame).bytes()}}; };
  i.exec.cpu = upload;
  i.exec.record = record;
  std::string error;
  if (!r.add_implementation(std::move(i), &error)) throw std::logic_error("copies: " + error);
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (!r.prefer(kCopies, cls, {"copies"}, &error)) throw std::logic_error("copies: " + error);
}

}  // namespace palladion::render::view3d
