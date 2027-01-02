#include "palladion/render/view3d/plain.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "images_step.h"
#include "lit_step.h"
#include "palladion/ir/light.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/loop/finish_step.h"
#include "palladion/render/loop/fused_pass.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/shaders/pld_view3d_plain_shaders.h"
#include "sun_step.h"
#include "tile_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;
using loop::FusedOutput;
namespace fused = loop::fused_pass;
namespace step = regions::composite_step;
using tile_step::BandCounters, tile_step::kNodeWords, tile_step::kMostBands, tile_step::kStripes;

struct Form {
  bool planes;  // else the picture
  bool layers;  // whether anything may be see-through
  bool kept;    // the targets have memory
  bool finished = false;  // with engine.finish before the planes
};

// The first five are raster_step's. Those past the map's are a form's with layers; the last, of planes, is their cells' (fused::tell_rows).
enum Slot : U { Step, Draws, Color, Depth, Meshes, Tables, Sun, Initial = Sun + U(sun_step::kSlots), Counters, Readback, First, Nodes };
constexpr U finish_slot(const Form& f) { return f.layers ? U(Nodes) + 1 : U(Initial); }
constexpr U slot_count(const Form& f) { return finish_slot(f) + (f.finished ? 1 : 0); }
constexpr U planes_link(const Form& f) { return f.finished ? 3 : 2; }  // of the chain: the view, the composite, any finish, and the two planes
enum Pass : U { Begin, Find, Fit, Map, Cells, Pools, Own, Told };
// The fifth is of planes alone, and of layers alone are the one after it and the last.
Pass pass_of(const Form& f, U at) {
  if (at >= Cells && !f.planes) ++at;
  if (at >= Pools && !f.layers) ++at;
  return Pass(at);
}
enum Pipeline : U { Solid, SolidCut, SolidFacing, SunWhole, SunSheer, SunReach, Layer, Pixels };
constexpr U end_of(const Form& f) { return f.layers ? U(Pixels) + 1 : U(Layer); }  // the kernel's; then the map's
constexpr U pipelines_of(const Form& f) { return end_of(f) + 2; }

struct Report {
  std::array<BandCounters, kMostBands> bands;  // all zero for one that the frame has not
  U truncated, pad[3];
};
// plain_draw.slang's, after the step.
struct PlainFrame {
  U look;
  float exposure;  // the finish's, by which the look sees its light
  float kept;      // what a sample keeps is times this (plain_end.slang, plainKept)
  U pad;
};
// plain_end.slang's.
struct alignas(16) End {
  Bytes tables, overlay, overlay_tiles, nodes, truncated, cells;
  union {
    loop::abi::FusedRows rows;
    Bytes finish[4];  // of a finished one: its row, which has those too, and what is fixed to the frame
  };
  U extent, band, flags;
  float dither;
  Bytes to[2];  // the planes; or the picture
};
static_assert(sizeof(End) == shaders::push::plain_end::g::size && offsetof(End, rows) == shaders::push::plain_end::g::offset::yRow && offsetof(End, to) == shaders::push::plain_end::g::offset::luma);

const regions::CompositeFrame& picture(const void* frame) { return *static_cast<const regions::CompositeFrame*>(frame); }
std::span<const float> tables_of(const void* frame) { return step::look_tables(picture(frame).view()); }
float exposure_of(const void* frame, const Node& composite) { return picture(frame).look() & 0x80 ? look_exposure(composite.params[2].u) : 1; }
// A sample holds 0 to 1. Under an exposure below 1 what is as bright as the picture shows is above that before it.
float kept_of(float exposure) { return std::min(exposure, 1.f); }

template <class Context>
Context without_view(Context c) {
  c.nodes = c.nodes.subspan(1);
  return c;
}

Fragment plan(const Form& form, const std::string& id, std::span<const NodeShape> nodes, const PlanContext& pc) {
  constexpr U v = gpu::kStageVertex, fr = gpu::kStageFragment, tile = gpu::kStageTile, copy = gpu::kStageCopy;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  const NodeShape& view = nodes.front();
  const auto own = [](U s, gpu::Access access, U stages) { return UseTemplate{SlotRef::own(s), access, stages}; };
  const U memory = form.kept ? 0u : U(gpu::kTexTransient);
  Fragment g;
  g.cpu = true;
  g.slots = raster_step::slots();
  g.slots[Color].format = form.layers ? gpu::Format::RGBA32Uint : gpu::Format::RGBA8UnormSrgb;
  g.slots[Color].usage = gpu::kTexColorTarget | memory, g.slots[Depth].usage = gpu::kTexDepthTarget | memory;
  g.slots.push_back(step::tables());
  std::ranges::move(sun_step::slots(), std::back_inserter(g.slots));
  if (form.layers) {
    g.slots.push_back({"initial", Bytes, Stream}), g.slots.push_back({"pools"}), g.slots.push_back({"report", Bytes, gpu::Memory::Readback});
    g.slots.push_back({"first layer", Texture, Scratch, gpu::Format::RGBA32Uint, gpu::kTexColorTarget | memory, 4});
    g.slots.push_back({"nodes"}), g.slots.back().lifetime_local = true;
  }
  if (form.finished) g.slots.push_back({"finish", Bytes, Stream});
  PassTemplate p = raster_step::pass(pc.device_class, view);
  p.name = id;
  p.uses[1].stages |= tile;
  for (const UseTemplate& u : sun_step::uses(Sun)) p.uses.push_back(u);
  if (form.layers) {
    p.repeat = Axis::Band;
    for (const UseTemplate& u : {own(Counters, ReadWrite, fr | tile), own(Nodes, Write, fr | tile), own(First, Write, gpu::kStageColorTarget)}) p.uses.push_back(u);
    p.cost = parts::raster_cost(true, "triangles");
  }
  auto composed = step::raster_uses(Tables, SlotRef::own(Color), nodes[1], 1);
  composed.erase(composed.begin() + 1);  // the raster is the pass's own
  for (UseTemplate& u : composed) u.stages = tile, p.uses.push_back(u);
  if (form.finished) {
    p.uses.push_back(own(finish_slot(form), Read, tile));
    std::ranges::move(loop::finish_step::fixed_uses(nodes[2], 2, tile), std::back_inserter(p.uses));
  }
  const auto write = [&](U component, U link) { p.uses.push_back({.slot = SlotRef::output(Port::Main, component, link), .access = Write, .stages = tile, .accumulate = form.layers}); };
  if (form.planes) write(0, planes_link(form)), write(1, planes_link(form));
  else write(SlotRef::kAll, 1);
  p.tile_width = tile_step::kTileWidth, p.tile_height = tile_step::kTileHeight;

  g.passes = {{"begin", gpu::PassKind::Fill, 0, Axis::None, {own(U(Sun) + sun_step::Reach, Write, copy)}, {}, {}}};
  std::ranges::move(sun_step::passes(view, Sun), std::back_inserter(g.passes));
  if (form.planes) g.passes.push_back({"begin sums", gpu::PassKind::Fill, 0, Axis::None, {own(slot_count(form), Write, copy)}, {}, {}});
  if (form.layers) g.passes.push_back({"initialize pools", gpu::PassKind::Copy, 0, Axis::None, {own(Initial, Read, copy), own(Counters, Write, copy)}, {}, {}});
  g.passes.push_back(std::move(p));
  if (form.planes) {
    fused::tell_rows(FusedOutput::Planes, g);
    UseTemplate& cells = g.passes.back().uses[g.passes.back().uses.size() - 3];
    cells.access = ReadWrite, cells.stages = tile, cells.accumulate = form.layers;
  }
  if (form.layers) {
    g.passes.push_back({"report", gpu::PassKind::Copy, 0, Axis::None, {own(Counters, Read, copy), own(Slot::Readback, Write, copy)}, {}, {}});
    g.judged.insert(g.judged.begin(), {"plain pools", {Slot::Readback}});
    g.capacities = {"nodes"};
  }
  return g;
}

bool fits(const Form& form, const FitContext& c) {
  try {
    const FrameData& f = parts::frame(c.frame);
    const scene::Scene3& s = *f.source->scene3;
    if (!s.densities.empty() || !s.lines.empty() || parts::has_air(c)) return c.within("light and mist in the air, or lines in space", 1, 0);
    if (!s.cards.empty()) return c.within("drawings that lie in the world", s.cards.size(), 0);
    if (picture(c.frame).view() == 1) return c.within("a look of the tests", 1, 0);
    if (form.planes && !fused::fits(FusedOutput::Planes, c)) return false;
    if (form.finished && !loop::finish_step::own_light(*c.nodes[2])) return c.within("a finish of more than a pixel's own light", 1, 0);
    if (!form.layers && !raster_step::fits(c)) return false;
    return form.kept || c.within("bytes of geometry in one pass over tile memory",
                                 tile_step::mesh_triangles(f) * tile_step::kMeshTriangle, tile_step::kMostGeometry);
  } catch (const std::invalid_argument&) {
    return c.within("missing or mismatched view", 1, 0);
  }
}

Sizes sizes(const Form& form, const SizeContext& c) {
  Sizes s = raster_step::sizes(c, true);
  if (!s.error.empty()) return s;
  const Sizes composite = step::sizes(without_view(c));
  s.error = composite.error.empty() && form.planes ? fused::refusal(FusedOutput::Planes, c, form.finished) : composite.error;
  if (!s.error.empty()) return s;
  const FrameData& f = parts::frame(c.frame);
  s.slots[Step] += sizeof(PlainFrame) + tables_of(c.frame).size_bytes();
  s.slots.push_back(composite.slots.at(0));
  sun_step::sizes(f, c, Sun, s);
  const Bytes pixels = Bytes(c.width) * c.height;
  if (form.layers) {
    const Bytes wanted = std::max(c.learned[0].value_or(pixels), tile_step::kFewestNodes);
    const auto [bands, nodes] = tile_step::bands_of(wanted, c.slot_bytes_limit);
    if (wanted == kUnmeetableDemand) s.error = "a view's layers in tile memory are more than its bands or a sample's list hold";
    else if (!parts::addressable(nodes, 1)) s.error = "view exceeds guarded pool addressing";
    if (!s.error.empty()) return s;
    for (const Bytes b : {Bytes(sizeof(Report)), Bytes(sizeof(Report)), Bytes(sizeof(Report)), Bytes(0), nodes * kNodeWords * sizeof(U)}) s.slots.push_back(b);
    s.bands = bands;
  }
  if (form.finished) s.slots.push_back(loop::finish_step::row_bytes());
  if (form.planes) s.slots.push_back(loop::row_cells_bytes(loop::kPlaneCells, c.width, c.height));
  const Bytes triangles = tile_step::mesh_triangles(f);
  s.counts = {{"pixels", pixels, c.width}, {"triangles", triangles, std::nullopt}, {"opaque", triangles, std::nullopt}};
  return s;
}

void upload(const Form& form, const CpuContext& c) {
  const FrameData& f = parts::frame(c.frame);
  raster_step::upload(c, true);
  step::upload(without_view(c), Tables);
  const U look = picture(c.frame).look();
  const float exposure = exposure_of(c.frame, *c.nodes[1]);
  const PlainFrame own{look & 0x3f, exposure, kept_of(exposure), {}};
  const auto tables = tables_of(c.frame);
  std::byte* to = c.stream[Step].data() + sizeof(StepUniforms);
  std::memcpy(to, &own, sizeof own);
  if (!tables.empty()) std::memcpy(to + sizeof own, tables.data(), tables.size_bytes());
  sun_step::upload(c, f, c.nodes.front()->params[2].u, Sun);
  if (form.finished && !c.stream[finish_slot(form)].empty()) loop::finish_step::put_row(*c.nodes[2], c.width, c.height, c.stream[finish_slot(form)]);
  if (!form.layers) return;
  const auto report = std::make_unique<Report>();
  const tile_step::Split split(c.sizes.slots[Nodes] / (kNodeWords * sizeof(U)));
  for (BandCounters& band : std::span(report->bands).first(c.sizes.bands)) {
    for (tile_step::Stripe& s : band.stripes) s.nodes.capacity = U(split.stripe);
    band.shared.nodes.capacity = U(split.shared);
  }
  if (!c.stream[Initial].empty()) std::memcpy(c.stream[Initial].data(), report.get(), sizeof(Report));
}

Judgement judge(std::span<const std::span<const std::byte>> words) {
  Judgement j;
  const auto r = std::make_unique<Report>();
  if (!words.empty() && words[0].size() >= sizeof(Report)) std::memcpy(r.get(), words[0].data(), sizeof(Report));
  if (r->truncated || !r->bands[0].shared.nodes.capacity) {
    j.overflowed(0, kUnmeetableDemand);
    return j;
  }
  const auto [most, bands, over] = tile_step::needed(r->bands);
  if (over) j.overflowed(0, bands == kMostBands ? kUnmeetableDemand : most * bands);
  else j.needed(0, most * bands);
  return j;
}

void record_own(const Form& form, RecordContext& c) {
  const FrameData& f = parts::frame(c.frame);
  const auto own = [](U s) { return SlotRef::own(s); };
  const U step_of = c.nodes.front()->params[2].u;
  gpu::Attachment targets[] = {{.use = c.use(own(Color)), .store = false}, {.use = c.use(own(Depth)), .store = false}, {}};
  if (form.layers) targets[2] = targets[1], targets[1] = {.use = c.use(own(First)), .discard = true, .store = false};
  else std::ranges::transform(std::span(f.view3d.steps[step_of].background).first(3), targets[0].clear, [kept = kept_of(exposure_of(c.frame, *c.nodes[1]))](float x) { return x * kept; });
  // A band's rows, whole tiles of them.
  const U rows = (c.height + c.count * tile_step::kTileHeight - 1) / (c.count * tile_step::kTileHeight) * tile_step::kTileHeight, band = form.layers ? c.repetition : 0;
  const U top = std::min(c.height, form.layers ? band * rows : 0), end = form.layers ? std::min(c.height, top + rows) : c.height;
  auto* e = c.list.render(c.pass, std::span(targets).first(form.layers ? 3 : 2), top == 0 && end == c.height ? gpu::RenderArea{} : gpu::RenderArea{0, top, c.width, std::max(end, top + 1) - top});
  if (!e) return;
  abi::Raster push{};
  push.step = c.address(*e, own(Step)), push.draws = c.address(*e, own(Draws));
  sun_step::push(c, *e, f, Sun, push);
  Bytes report = 0;
  if (form.layers) {
    report = c.address(*e, own(Counters));
    push.counter = report + band * sizeof(BandCounters), push.nodes = c.address(*e, own(Nodes));
    const tile_step::Split split(c.sizes.slots[Nodes] / (kNodeWords * sizeof(U)));
    const U pools = c.use(own(Counters));
    for (U s = 0; s <= kStripes; ++s)
      e->bump({pools, band * sizeof(BandCounters) + s * sizeof(tile_step::Stripe), U(s < kStripes ? split.stripe : split.shared), 1, 0, gpu::BumpForm::Guarded});
    if (top >= end) return e->end();
  }
  const bool lamps = lit_step::whole(f);
  const U surfaces = U(std::ranges::find(c.tmpl.uses, SlotRef::Space::Input, [](const UseTemplate& u) { return u.slot.space; }) - c.tmpl.uses.begin());
  if (tile_step::mesh_triangles(f)) {
    if (!parts::push_table(c, *e, push, f, surfaces, step_of)) return;
    const auto solid = images_step::of_draws(c.pipelines, lamps, Solid, SolidCut, SolidFacing);
    parts::draw_ranges(*e, solid, push, f, f.opaque());
    parts::draw_copies(c, *e, solid, push, f, true, surfaces);
    if (form.layers) {
      const auto layer = images_step::of_draws(c.pipelines, lamps, Layer, Layer, Layer);
      parts::draw_ranges(*e, layer, push, f, f.translucent());
      parts::draw_copies(c, *e, layer, push, f, false, surfaces);
    }
  }
  const auto in = step::inputs_from(c, *e, U(std::ranges::find(c.tmpl.uses, own(Tables), &UseTemplate::slot) - c.tmpl.uses.begin()));
  End p{};
  p.tables = in.tables, p.overlay = in.overlay, p.overlay_tiles = in.overlay_tiles, p.flags = in.flags;
  if (form.layers) p.nodes = push.nodes, p.truncated = report + offsetof(Report, truncated);
  if (form.finished) {
    const U row = U(std::ranges::find(c.tmpl.uses, own(finish_slot(form)), &UseTemplate::slot) - c.tmpl.uses.begin());
    const auto fixed = [&](U k) { return c.tmpl.uses[row + k].slot.space == SlotRef::Space::Input && !c.uses[row + k].empty() ? e->address(c.uses[row + k][0]) : 0; };
    p.finish[0] = e->address(c.uses[row][0]), p.finish[1] = fixed(1), p.finish[2] = p.finish[1] ? fixed(2) : 0, p.finish[3] = 0;
    p.dither = loop::finish_step::dither_of(*c.nodes[2]);
  } else {
    p.rows = loop::abi::fused_rows();
  }
  p.extent = loop::abi::halves(c.width, c.height), p.band = loop::abi::halves(top, end);
  if (form.planes) {
    p.cells = c.address(*e, own(slot_count(form)));
    for (U k = 0; k < 2; ++k) p.to[k] = c.handle(*e, SlotRef::output(Port::Main, k, planes_link(form)));
  } else {
    p.to[0] = c.handle(*e, SlotRef::output(Port::Main, SlotRef::kAll, 1));
  }
  if (form.layers) e->tile(c.pipelines[Pixels], &p, sizeof p);
  e->tile(c.pipelines[end_of(form)], &p, sizeof p);
  e->end();
}

void record(const Form& form, RecordContext& c) {
  const Pass at = pass_of(form, c.template_index);
  if (at == Begin) return void(c.list.fill(c.pass, 0, sun_step::kReachBytes, 0));
  if (at == Cells) return void(c.list.fill(c.pass, 0, c.sizes.slots[slot_count(form)], 0));
  const FrameData& f = parts::frame(c.frame);
  if (at < Cells) {
    const auto of = [&](U whole, U holes) {
      auto p = images_step::of_draws(c.pipelines, false, whole, holes, whole);
      p.leaves_out = false;  // a lamp sees both faces
      return p;
    };
    return sun_step::record(c, f, at - Find, Sun, {of(SunReach, SunReach), of(SunWhole, SunSheer), of(SunSheer, SunSheer), c.pipelines[end_of(form) + 1]});
  }
  if (at == Own) return record_own(form, c);
  c.list.copy(c.pass, 0, 0, sizeof(Report));
}

FusedForm form_of(const Form& form) {
  const gpu::DeviceClass cls = gpu::DeviceClass::AppleTile;
  FusedForm out;
  out.id = std::string("engine.plain.") + (form.planes ? "planes" : "picture") + (form.finished ? ".finished" : "") + (form.layers ? ".layers" : "") + (form.kept ? ".kept" : "");
  out.chain = loop::fused_output(FusedOutput::Planes).chain;
  if (!form.planes) out.chain.resize(1);
  if (form.finished) out.chain.insert(out.chain.begin() + 1, ChainLink{loop::kFinish, "loop.finish", 0, 0});
  out.chain.insert(out.chain.begin(), ChainLink{kPlain, view_implementation(cls, CountLinks::Granted), 0, 0, {1, 2}});
  out.classes = {cls};
  out.without_ids = true;
  Executable& x = out.exec;
  const auto drawn = shaders::view_plain(), end = form.finished ? shaders::plain_finished() : form.planes ? shaders::plain_end() : shaders::plain_picture(), fit = shaders::sun_fit();
  x.modules = {drawn, end, fit};
  const auto raster = [&](const char* vertex, const char* fragment, bool solid) {
    auto p = raster_step::pipeline("view3d.plain." + std::string(fragment));
    p.module = drawn, p.vertex = vertex, p.fragment = fragment, p.depthWrite = solid;
    p.colors = {{form.layers ? gpu::Format::RGBA32Uint : gpu::Format::RGBA8UnormSrgb}};
    if (form.layers) p.colors.push_back({.format = gpu::Format::RGBA32Uint, .writeMask = solid ? 0u : 0xFu});
    return p;
  };
  const auto map = [&](const char* vertex, const char* fragment) {
    gpu::RenderPipelineDesc p;
    p.module = drawn, p.vertex = vertex, p.fragment = fragment, p.label = std::string("view3d.plain.") + (*fragment ? fragment : vertex);
    p.depth = gpu::Format::Depth32Float, p.depthCompare = gpu::CompareOp::GreaterEqual, p.depthWrite = true;
    return p;
  };
  if (form.layers) x.pipelines = {raster("vsMesh", "fsPlainUnder", true), raster("vsMesh", "fsPlainUnderCut", true), raster("vsMesh", "fsPlainUnderFacing", true)};
  else x.pipelines = {raster("vsMesh", "fsPlain", true), raster("vsMesh", "fsPlainCut", true), raster("vsMesh", "fsPlainFacing", true)};
  x.pipelines.push_back(map("vsSun", "")), x.pipelines.push_back(map("vsSun", "fsSunSheer")), x.pipelines.push_back(map("vsSunReach", ""));
  if (form.layers) x.pipelines.push_back(raster("vsMesh", "fsTileLayer", false));
  std::vector<gpu::Format> colours{form.layers ? gpu::Format::RGBA32Uint : gpu::Format::RGBA8UnormSrgb};
  if (form.layers) colours.push_back(gpu::Format::RGBA32Uint);
  if (form.layers) x.pipelines.push_back(gpu::TilePipelineDesc{end, "tkPlainPixels", colours, 4, out.id + ".pixels"});
  x.pipelines.push_back(gpu::TilePipelineDesc{end, form.layers ? "tkPlainBlocks" : "tkPlainSolid", colours, 4, out.id, {}, 2});
  x.pipelines.push_back(gpu::ComputePipelineDesc{fit, "csSunFit", "view3d.plain.fit"});
  using Twins = std::array<std::shared_ptr<const gpu::ShaderModule>, 2>;
  const Twins lamps[]{{drawn, shaders::view_plain_lamps()}};
  const Twins images[]{{drawn, shaders::view_plain_images()}, {shaders::view_plain_lamps(), shaders::view_plain_lamps_images()}};
  images_step::with_lamps(x, lamps);
  images_step::with_images(x, images);
  x.plan = [form, id = out.id](std::span<const NodeShape> nodes, const PlanContext& pc) { return plan(form, id, nodes, pc); };
  x.fits = [form](const FitContext& c) { return fits(form, c); };
  x.sizes = [form](const SizeContext& c) { return sizes(form, c); };
  x.cpu = [form](const CpuContext& c) { upload(form, c); };
  x.record = [form](RecordContext& c) { record(form, c); };
  if (form.layers) x.judge = [](U point, std::span<const std::span<const std::byte>> words) { return point == 0 ? judge(words) : loop::judge_row_cells(point, words); };
  else if (form.planes) x.judge = loop::judge_row_cells;
  return out;
}

std::string named(const schema::ScenePackage& package, const std::function<std::string(U, const schema::Node&)>& what) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  for (U i = 0; nodes && i < nodes->size(); ++i) {
    const schema::Node& n = *nodes->Get(i);
    if (const std::string is = what(i, n); !is.empty()) return "node " + std::to_string(i) + (n.key() ? " ('" + n.key()->str().substr(0, 60) + "')" : "") + is;
  }
  return {};
}

}  // namespace

bool draws_plain(const RegistrySnapshot& r) {
  return r.kind(kPlain);
}

// What an amount of it that isn't 0 gives a surface, or what is painted onto one; "": plain light has it.
static std::string over_it(schema::PropertyId p) {
  using enum schema::PropertyId;
  return p == Coat ? " has a coat" : p == Sheen ? " has a sheen" : p == Anisotropy ? " has a gloss drawn out one way" : "";
}
std::string beyond_plain(const schema::ScenePackage& package) {
  std::map<U, std::string> moved;  // what a track gives a node of that
  if (const auto* tracks = package.composition() ? package.composition()->tracks() : nullptr)
    for (const schema::Track* t : *tracks)
      if (std::string is = over_it(t->property()); !is.empty()) moved.try_emplace(t->node(), std::move(is));
  return named(package, [&](U i, const schema::Node& n) -> std::string {
    if (n.kind_as_Density()) return " is light or mist in the air";
    if (n.kind_as_Lines()) return " is lines in space";
    if (n.embedding() == schema::Embedding::PlanarInWorld) return " is a drawing that lies in the world";
    const schema::Surface* s = n.kind_as_Surface();
    if (s && s->clear()) return " is a clear solid";
    if (const auto at = moved.find(i); at != moved.end()) return at->second;
    if (n.properties())
      for (const schema::Property* p : *n.properties()) {
        const schema::Constant* c = p->value_as_Constant();
        const bool none = c && c->values() && std::ranges::all_of(*c->values(), [](double v) { return v <= 0; });
        if (std::string is = over_it(p->id()); !none && !is.empty()) return is;
      }
    return "";
  });
}

std::string beyond_plain_lamp(const schema::ScenePackage& package) {
  // The lamps of a scene that states none (python/palladion/core/lighting.py, KEY): the shadow of the first is theirs, and one of the others is no loss to tell of.
  constexpr std::string_view unsaid = "palladion.default_light.";
  bool first = true, sun = false;  // plain_lamp's
  const auto left_out = [&](bool all) {
    first = true;
    return named(package, [&](U, const schema::Node& n) -> std::string {
      const schema::Light* l = n.kind_as_Light();
      if (!l || !ir::is_lamp(l->kind()) || !l->casts_shadows()) return "";
      if (l->kind() == schema::LightKind::Directional && std::exchange(first, false)) return sun = true, "";
      return all || !n.key() || !n.key()->string_view().starts_with(unsaid) ? " is a lamp that casts shadows" : "";
    });
  };
  const std::string stated = left_out(false);
  return stated.empty() && !sun ? left_out(true) : stated;
}

namespace {
void add(Registry& r, const Form& form) {
  std::string error;
  if (!r.add_fused(form_of(form), &error)) throw std::logic_error("register_plain: " + error);
}
}  // namespace

void register_plain(Registry& r) {
  constexpr gpu::DeviceClass cls = gpu::DeviceClass::AppleTile;
  const NodeKind* view = r.kind("engine.view3d");
  const Implementation* drawn = r.implementation("engine.view3d", view_implementation(cls, CountLinks::Granted));
  if (!view || !drawn) throw std::logic_error("register_plain: after engine.view3d and its members");
  NodeKind kind = *view;
  kind.id = kPlain, kind.ids = false;
  kind.params.push_back({.name = "frame", .type = ParamType::Hash});  // whose it is (graph/today.cpp)
  kind.reuse = Reuse::Frame;  // it is never by itself, for anyone to keep
  Implementation alone = *drawn;
  alone.kind = kPlain, alone.group.clear(), alone.forms.ids.clear();
  alone.exec.pipelines.clear(), alone.exec.modules.clear();
  alone.exec.fits = [](const FitContext& c) { return c.within("plain light without the composite that it is drawn with", 1, 0); };
  std::string error;
  if (!r.add_kind(std::move(kind), &error) || !r.add_implementation(std::move(alone), &error) || !r.prefer(kPlain, cls, {view_implementation(cls, CountLinks::Granted)}, &error))
    throw std::logic_error("register_plain: " + error);
  for (const bool planes : {true, false})
    for (const bool layers : {false, true})
      for (const bool kept : {false, true}) add(r, {planes, layers, kept});
}

void register_plain_finish(Registry& r) {
  for (const bool layers : {false, true})
    for (const bool kept : {false, true}) add(r, {true, layers, kept, true});
}

}  // namespace palladion::render::view3d
