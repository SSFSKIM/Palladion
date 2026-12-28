#include "palladion/render/sheets/sheets.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/images_step.h"
#include "../../view3d/src/lit_step.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/render/view3d/takes.h"
#include "palladion/shaders/pld_sheets_shaders.h"

namespace palladion::render::sheets {
namespace {

using namespace graph;
using enum gpu::Access;
using U = std::uint32_t;
using A = std::uint64_t;
namespace id_step = view3d::id_step;

enum Param : U { kView, kScene, kStep, kLight, kSeen };  // the first three are engine.view3d's, which id_step reads
enum Port : U { Formulas, Opaque, Thrown, Scene, Rows };
enum Slot : U { StepRecord, Records, Addresses, Meshes, Values, Table, Boxes, Places_, Sums, Count, Report };
constexpr U kCount = 2, kMostSheets = 64;
constexpr A kBox = 24, kPlace = 16, kSum = 16;  // bytes: passed.slang's six words, its At, and two of its sums

// passed.slang's.
struct SheetFrame {
  U lit, lamps, lights, things, takes, begins, open, sheets, count, rays;
  U casting[2];
  U moment, turn, room, before, shares;
  float least;
  U pad[2];
};
static_assert(sizeof(SheetFrame) == 80);
struct Sheet {
  float low[3];
  U draw;
  float high[3];
  float wide;
  U corners, pad[3];
};
static_assert(sizeof(Sheet) == 48);
struct TableOf {
  A seen_rest, rest, before_rest, rows, k, s, more, before, light, near, scene;
};
struct Push {
  A frame, shaded, table, boxes, at, sums, count;
  U pass, pad;
};
static_assert(sizeof(Push) == shaders::push::passed::g::size && sizeof(Push) <= gpu::kPushBytes);

const regions::FrameContext& context(const void* frame) { return regions::FrameContext::from(frame); }
const view3d::FrameData& view_of(const void* frame) { return *context(frame).producers.view; }
const Sheets& sheets_of(const void* frame) {
  const auto& s = context(frame).producers.sheets;
  if (!s) throw std::invalid_argument("thin sheets: the frame context holds none");
  return *s;
}
bool keeps_way(const scene::Draw3& d) { return scene::lets_straight(d) && d.casts_shadows; }

enum class Does : U { Addresses, ClearBoxes, ClearCount, Measure, Pass, Share, Keep, Report };
struct Step {
  Does does;
  U pass = 0;
};
std::vector<Step> steps_of(const PassedQuality& q) {
  std::vector<Step> out{{Does::Addresses}, {Does::ClearBoxes}, {Does::ClearCount}, {Does::Measure}, {Does::Pass}};
  for (U k = 0; k < q.shares; ++k) out.push_back({Does::Share, k});
  out.push_back({Does::Keep}), out.push_back({Does::Report});
  return out;
}
constexpr const char* kEntries[] = {"csMeasure", "csPass", "csShare", "csKeep"};  // Does' from Measure on

Fragment plan(std::span<const NodeShape> nodes, const PassedQuality& q) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const NodeShape& n = nodes.front();
  Fragment f;
  f.cpu = true;
  const auto view = id_step::slots();
  f.slots = {view[0], view[1], view[id_step::kAddresses], {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"table", gpu::SlotKind::Bytes, gpu::Memory::Stream},
             {"boxes"}, {"places"}, {"sums"}, {"count"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  constexpr const char* kNames[] = {"passed.addresses", "passed.boxes", "passed.count", "passed.measure", "passed.rays", "passed.share", "passed.keep", "passed.report"};
  for (const Step s : steps_of(q)) {
    const char* name = kNames[U(s.does)];
    if (s.does == Does::Addresses) { f.passes.push_back(id_step::addresses_pass(n, {StepRecord, Records, Addresses, Meshes})); continue; }
    if (s.does == Does::ClearBoxes || s.does == Does::ClearCount) { f.passes.push_back({name, gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(s.does == Does::ClearBoxes ? Boxes : Count), Write, copy}}, {}, {}}); continue; }
    if (s.does == Does::Report) { f.passes.push_back({name, gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Count), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}}); continue; }
    PassTemplate p{name, gpu::PassKind::Compute};
    auto uses = id_step::uses(n);
    uses.front().slot = SlotRef::own(Addresses);
    p.uses = std::move(uses);
    const auto of = [&](U slot, gpu::Access how) { p.uses.push_back({SlotRef::own(slot), how, cs}); };
    const auto reads = [&](U port, std::initializer_list<U> parts) {
      for (U e = 0; e < n.inputs[port].size(); ++e)
        for (const U part : parts) p.uses.push_back({SlotRef::input(port, std::int32_t(e), part), Read, cs});
    };
    of(Values, Read);
    reads(Opaque, {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}), reads(Thrown, {view3d::MirrorLight, view3d::MirrorRest}), reads(Scene, {0}), reads(Rows, {0});
    of(Table, Read), p.table = U(Table);
    switch (s.does) {
      case Does::Measure: of(Boxes, ReadWrite); break;
      case Does::Pass: of(Boxes, Read), of(Places_, Write), of(Sums, Write), of(Count, ReadWrite); break;
      case Does::Share: of(Places_, Read), of(Sums, ReadWrite); break;
      default:
        of(Places_, Read), of(Sums, Read);
        for (const U part : {view3d::MirrorLight, view3d::MirrorRest, view3d::MirrorNear}) p.uses.push_back({SlotRef::output(graph::Port::Main, part), Write, cs});
        break;
    }
    f.passes.push_back(std::move(p));
  }
  f.judged = {{"light through sheets", {Report}}};
  f.capacities = {"rest"};
  return f;
}

A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return (std::min(3 * pixels, c.learned[0] ? *c.learned[0] + *c.learned[0] / 4 : view3d::first_rest(pixels)) + 63) / 64 * 64;
}

view3d::Takes taken_by(const scene::Scene3& s) { return view3d::takes_of(s, [](const scene::Draw3&) { return true; }); }
// Where what follows a SheetFrame begins, in bytes.
struct Places {
  std::size_t takes = 0, open = 0, begins = 0, sheets = 0, things = 0, bytes = 0;
};
Places places(const view3d::FrameData& view, const Sheets& sheets) {
  const auto even = [](std::size_t b) { return (b + 15) & ~std::size_t(15); };
  const auto& s = *view.source->scene3;
  Places p;
  p.takes = even(sizeof(SheetFrame) + view3d::lit_step::bytes(view));
  p.open = even(p.takes + taken_by(s).bytes());
  p.begins = p.open + 12 * std::size_t(s.draw_count);
  p.sheets = even(p.begins + 4 * std::size_t(s.draw_count));
  p.things = p.sheets + sizeof(Sheet) * std::min<std::size_t>(sheets.all.size(), kMostSheets);
  p.bytes = p.things + rays::met::bytes(view);
  return p;
}

// The sheets' boxes, of a formula's and of what comes from a rig or data by the kernel. More of them than a pixel may ask share boxes with those beside them.
std::vector<Sheet> boxes_of(const view3d::FrameData& view, const Sheets& sheets, U step) {
  constexpr float kFar = 1e30f;
  const scene::Scene3& s = *view.source->scene3;
  const auto& ids = view.triangle_ids();
  std::vector<Sheet> all;
  for (const U draw : sheets.all) {
    const scene::Draw3& w = s.draw(draw);
    Sheet o{{kFar, kFar, kFar}, draw, {-kFar, -kFar, -kFar}, 0, 0, {}};
    o.wide = lobe_width(w);
    if (w.copied || w.model.size() == 0) std::ranges::fill(o.low, -kFar), std::ranges::fill(o.high, kFar);
    else if (w.kind != scene::Draw3::Kind::Mesh) {
      if (draw >= ids.first.size() || !ids.first[draw]) continue;  // no triangle
      o.corners = view.index_count(draw);
    } else {
      const scene::Mat4 m = scene::seen_from(w.model[w.model.size() == 1 ? 0 : step], s.origin);
      const regions::Box own = view.mesh(draw).bounds;
      for (U corner = 0; corner < 8; ++corner)
        for (std::size_t c = 0; c < 3; ++c) {
          float x = m[12 + c];
          for (std::size_t k = 0; k < 3; ++k) x += m[4 * k + c] * (corner >> k & 1 ? own.hi : own.lo)[k];
          o.low[c] = std::min(o.low[c], x), o.high[c] = std::max(o.high[c], x);
        }
      if (!(o.low[0] <= o.high[0])) continue;
    }
    all.push_back(o);
  }
  if (all.size() <= kMostSheets) return all;
  std::vector<Sheet> few(kMostSheets, all.front());
  for (std::size_t k = 0; k < kMostSheets; ++k) {
    const std::size_t from = k * all.size() / kMostSheets, to = (k + 1) * all.size() / kMostSheets;
    Sheet& o = few[k] = all[from];
    for (std::size_t j = from; j < to; ++j) {
      const Sheet& b = all[j];
      if (to - from > 1 && b.corners) std::ranges::fill(o.low, -kFar), std::ranges::fill(o.high, kFar), o.corners = 0;
      for (int c = 0; c < 3; ++c) o.low[c] = std::min(o.low[c], b.low[c]), o.high[c] = std::max(o.high[c], b.high[c]);
      o.wide = std::max(o.wide, b.wide);
    }
  }
  return few;
}

Sizes sizes(const SizeContext& c) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (!s.error.empty()) return s;
  const auto& f = view_of(c.frame);
  const Sheets& sheets = sheets_of(c.frame);
  const A pixels = A(c.width) * c.height;
  s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses], view.slots[view3d::raster_step::kMeshes], places(f, sheets).bytes, sizeof(TableOf) + sizeof(A) * c.nodes[0]->inputs[Rows].size(),
             kBox * kMostSheets, kPlace * pixels, kSum * pixels, 4 * kCount, 4 * kCount};
  if (c.dispatch_limit && (std::max(c.width, c.height) + 7) / 8 > c.dispatch_limit) s.error = "light through sheets: more tiles in a row than one dispatch covers";
  else if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "light through sheets: a slot exceeds the contiguous byte limit";
  return s;
}

void put(const CpuContext& c, const PassedQuality& q) {
  id_step::upload(c);
  const Node& n = *c.nodes[0];
  const U step = n.params[kStep].u;
  const auto& view = view_of(c.frame);
  const auto& d = *view.source;
  const auto& s = *d.scene3;
  const U steps = U(scene::scene3_steps(d));
  const Places at = places(view, sheets_of(c.frame));
  std::byte* to = c.stream[Values].data();
  SheetFrame f{};
  f.lit = sizeof f / 4, f.lamps = view.view3d.lights;
  f.lights = view3d::lit_step::reach_at(view) ? U((sizeof f + view3d::lit_step::reach_at(view)) / 4) : 0;
  f.rays = q.rays, f.shares = q.shares, f.least = .002f, f.turn = step;
  for (const U lamp : view3d::casting_lamps(s))
    if (lamp < 64) f.casting[lamp / 32] |= 1u << lamp % 32;
  // The moment that shows the view's step, or the one next to it of a shutter of more steps than moments.
  U shown = 0;
  const auto off = [&](U k) { return std::abs(int(rays::moment_step(k, steps)) - int(step)); };
  for (U k = 1; k < rays::kMoments; ++k)
    if (off(k) < off(shown)) shown = k;
  f.moment = 1u << shown;
  f.room = U(c.sizes.output_bytes[0][view3d::MirrorRest] / view3d::kMirrorBytes);
  f.before = n.inputs[Thrown].empty() ? 0 : f.room;
  view3d::lit_step::put(view, step, n.params[kLight].u, c.width, to + sizeof f);
  const view3d::Takes takes = taken_by(s);
  std::vector<U> none;
  if (takes.words.empty()) none.resize(at.open > at.takes ? (at.open - at.takes) / 4 : 0);
  if (takes.words.empty()) std::memcpy(to + at.takes, none.data(), none.size() * 4);
  else takes.put(&view, step, to, at.takes);
  f.takes = U(at.takes / 4);
  const std::vector<U> open = let_by(s);
  std::memcpy(to + at.open, open.data(), open.size() * 4), f.open = U(at.open / 4);
  const auto camera = view3d::surface_camera(d.view->steps[std::min<std::size_t>(step, d.view->steps.size() - 1)], c.width, c.height);
  if (const std::vector<float> starts = view3d::draw_starts(view, camera, step); !starts.empty()) {
    f.begins = U(at.begins / 4);
    std::memcpy(to + at.begins, starts.data(), starts.size() * sizeof(float));
  }
  const std::vector<Sheet> sheets = boxes_of(view, sheets_of(c.frame), step);
  std::memcpy(to + at.sheets, sheets.data(), sheets.size() * sizeof(Sheet)), f.sheets = U(at.sheets / 4), f.count = U(sheets.size());
  const std::vector<U> things = rays::met::things(c.frame, view, *sheets_of(c.frame).seen);
  std::memcpy(to + at.things, things.data(), things.size() * 4), f.things = U(at.things / 4);
  std::memcpy(to, &f, sizeof f);
}

void record(RecordContext& c, const PassedQuality& q) {
  const Node& n = *c.nodes[0];
  const Step step = steps_of(q).at(c.template_index);
  const auto pipelines = view3d::images_step::of_frame(c, !view_of(c.frame).view3d.images.empty());
  switch (step.does) {
    case Does::Addresses: return id_step::record_addresses(c, pipelines[0]);
    case Does::ClearBoxes: c.list.fill(c.pass, 0, kBox * kMostSheets, 0); return;
    case Does::ClearCount: c.list.fill(c.pass, 0, 4 * kCount, 0); return;
    case Does::Report: c.list.copy(c.pass, 0, 0, 4 * kCount); return;
    default: break;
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
  const auto in = [](U port, U part = 0, U element = 0) { return SlotRef::input(port, std::int32_t(element), part); };
  const auto out = [](U part) { return SlotRef::output(graph::Port::Main, part); };
  TableOf to{address(in(Opaque, view3d::SurfacesRest)), address(out(view3d::MirrorRest)), address(in(Thrown, view3d::MirrorRest)), 0, handle(in(Opaque, view3d::SurfacesK)), handle(in(Opaque, view3d::SurfacesS)),
             handle(in(Opaque, view3d::SurfacesMore)), handle(in(Thrown, view3d::MirrorLight)), handle(out(view3d::MirrorLight)), handle(out(view3d::MirrorNear)), handle(in(Scene))};
  const TableRow row = c.table(*e);
  if (!row.bytes.empty()) {
    to.rows = row.address + sizeof to;  // they follow
    std::memcpy(row.bytes.data(), &to, sizeof to);
    for (U k = 0; k < n.inputs[Rows].size(); ++k) {
      const A at = address(in(Rows, 0, k));
      std::memcpy(row.bytes.data() + sizeof to + k * sizeof at, &at, sizeof at);
    }
  }
  const auto own = [&](U slot) { return address(SlotRef::own(slot)); };
  const Push p{own(Values), own(Addresses), row.address, own(Boxes), own(Places_), own(Sums), own(Count), step.pass, 0};
  gpu::Pipeline* pipeline = pipelines[1 + U(step.does) - U(Does::Measure)];
  if (step.does == Does::Measure) {
    const std::vector<Sheet> sheets = boxes_of(view_of(c.frame), sheets_of(c.frame), n.params[kStep].u);
    U most = 0;
    for (const Sheet& s : sheets) most = std::max(most, s.corners);
    if (most) e->dispatch(pipeline, &p, sizeof p, (most + 63) / 64, U(sheets.size()));
  } else {
    e->dispatch(pipeline, &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  }
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, kCount> w{};
  if (!words.empty() && words[0].size() >= sizeof w) std::memcpy(w.data(), words[0].data(), sizeof w);
  if (w[0] > w[1]) j.overflowed(0, w[0]);
  else j.needed(0, w[0]);
  return j;
}

}  // namespace

std::vector<U> let_by(const scene::Scene3& s) {
  std::vector<U> open(3 * std::size_t(s.draw_count));
  s.each_draw([&](U i, const scene::Draw3& w) {
    A lets = w.casts_shadows ? 0 : ~A(0);
    if (w.casts_shadows && !s.lamps_of.empty()) lets = ~A(s.lamps_at(i).casts);
    for (std::size_t k = 0; k < std::min<std::size_t>(s.lamps.size(), 64); ++k)
      if (std::ranges::binary_search(s.lamps[k].stands_in, i)) lets |= A(1) << k;
    open[3 * i] = U(lets), open[3 * i + 1] = U(lets >> 32), open[3 * i + 2] = keeps_way(w);
  });
  return open;
}
float lobe_width(const scene::Draw3& w) {
  const float r = std::clamp(w.material.straight_roughness, 0.f, 1.f);
  return std::max(r * r, kTurnsNone);
}

std::string passed_group(const PassedQuality& q) { return std::to_string(q.rays) + "." + std::to_string(q.shares); }

std::shared_ptr<const rays::Casters> Sheets::shown(const std::shared_ptr<const scene::FrameDescription>& d, const std::function<std::size_t(const ir::Hash&)>& bytes) {
  rays::Casters::Choice choice;  // not `between`: a way begins at what a view's own step shows
  choice.seen = true, choice.bytes = bytes;
  std::vector<std::uint8_t> met;
  if (d->scene3->picture) d->scene3->each_draw([&](U, const scene::Draw3& w) { met.push_back(!scene::shows_sky(w)); }), choice.only = met;
  return rays::Casters::of(d, U(scene::scene3_steps(*d)), rays::kMoments, choice);
}
std::shared_ptr<const Sheets> Sheets::of(const std::shared_ptr<const scene::FrameDescription>& d, const std::function<std::size_t(const ir::Hash&)>& bytes, std::shared_ptr<const rays::Casters> seen) {
  if (!d->scene3 || view3d::casting_lamps(*d->scene3).empty()) return nullptr;
  auto out = std::make_shared<Sheets>();
  d->scene3->each_draw([&](U i, const scene::Draw3& w) { if (keeps_way(w)) out->all.push_back(i); });
  if (out->all.empty()) return nullptr;
  out->seen = seen ? std::move(seen) : shown(d, bytes);
  return out->seen ? out : nullptr;  // null: all that there is has been scaled to a point
}

NodeRef Sheets::add(GraphBuilder& b, const scene::FrameDescription& d, const std::vector<Input>& formulas, NodeRef drawn, const std::vector<Input>& thrown, U step, U light) const {
  return b.add(kPassed, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(step), Value::u32(light), Value::of(seen->key)},
               {formulas, {Input::of(drawn)}, thrown, {Input::of(rays::add_scene(b, *seen))}, rays::met::add_looks(b, *d.scene3)});
}

void register_sheets(Registry& r, bool quick) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_sheets: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  if (!view || !r.kind(view3d::kLit) || !r.kind(rays::kSceneRays)) throw std::logic_error("register_sheets: after the lit view's kinds and the rays'");
  PortDecl opaque, thrown, scene, rows;
  opaque.name = "seen", thrown.name = "thrown", scene.name = "scene", rows.name = "rows";
  for (PortDecl* p : {&thrown, &rows}) p->list = true;
  scene.structure = rows.structure = Structure::Records;
  NodeKind k;
  k.id = kPassed;
  k.stage = Stage::Data;
  k.inputs = {view->inputs.at(0), opaque, thrown, scene, rows};
  k.params = view->params;
  const auto param = [&](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  };
  param("light", ParamType::U32), param("seen", ParamType::Hash);
  k.output = as_port(Opaque);
  k.reuse = Reuse::Frame;
  require(r.add_kind(k, &error));
  view3d::ensure_surface_forms(r);
  const auto addresses = id_step::addresses_pipeline();
  for (const PassedQuality& quality : kPassedQualities) {
    Implementation i;
    i.kind = kPassed;
    i.group = i.id = passed_group(quality);
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.forms = {view3d::kMirrorForm, "", {view3d::surface_forms(), {view3d::kSurfacesForm, view3d::kDrawnForm}, {view3d::kMirrorForm}, {rays::kSceneForm}, {rows::kForm}}};
    auto& x = i.exec;
    x.modules = {addresses.module, shaders::passed()};
    x.pipelines = {addresses};
    for (const char* entry : kEntries) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[1], entry, std::string("passed.") + entry});
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{shaders::passed(), shaders::passed_images()}};
    view3d::images_step::with_images(x, pairs);
    x.plan = [quality](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, quality); };
    x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rest_room(c) * view3d::kMirrorBytes, 0}}; };
    x.sizes = sizes, x.judge = judge;
    x.record = [quality](RecordContext& c) { record(c, quality); };
    x.cpu = [quality](const CpuContext& c) { put(c, quality); };
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(kPassed, gpu::DeviceClass::VulkanCore, {passed_group(kPassedQualities[quick])}, &error));
}

}  // namespace palladion::render::sheets
