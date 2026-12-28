#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/render/glow/glow.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/encoder.h"
#include "palladion/shaders/pld_glow_shaders.h"

namespace palladion::render::glow {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

constexpr U kRays = 8, kRaysOwn = 8;  // of a place, and of a surface that asks for itself
constexpr U kTile = 16;               // light.slang's
constexpr U kDots = 6 * (kWays + 1) * (kWays + 1);

struct View {
  view3d::SurfaceCamera camera;
  float shift[3], scale;
  Bytes head, lit, walk, pairs, leaves, cells, pieces, running, kept, maps, owners;
  Bytes dots, starts, others, rest, glints, tiles, listed, fields, blocks, list, own, sums, counts, textures;
  U room, listed_room, list_room, rest_room, glint_room, pad = 0, rays, rays_own;
};
static_assert(sizeof(View) == 312);
struct Push {
  Bytes view;
  U asks = 0, pad = 0;
  Bytes scene = 0;
};
static_assert(sizeof(Push) == shaders::push::light::g::size && offsetof(Push, scene) == shaders::push::light::g::offset::scene);

enum Ports : U { Seen, CellsOf, Scene };
enum Slot : U { Values, Table, Counts, Tiles, Listed, Fields, Blocks, List, Own, Sums, Report, Whole, Way, Asked, SeenBy, Spread, Bend, Wide, RowsAsked, RowsSeen, Share, Index, Squares, kSlots };
constexpr U kTextures = 16;  // light.slang's: K, S, More, then those from Whole on, and the light
constexpr Bytes kCounts = 64, kListedBytes = 12, kFieldBytes = 416, kGlintBytes = 40, kAskerBytes = 24;  // light.slang's Listed and Field, lamps_of.slang's Glint
constexpr U kListed = 8, kList = 9, kRest = 10, kGlinting = 11;  // words of it
constexpr const char* kNames[] = {"tiles", "fields", "places", "blocks", "bend", "wide", "across", "down", "read", "all", "own", "own_across", "own_down"};
constexpr const char* kEntries[] = {"csTiles", "csFields", "csPlaces", "csBlocks", "csBend", "csWide", "csAcross", "csDown", "csRead", "csAll", "csOwn", "csOwnAcross", "csOwnDown"};
enum Pass : U { PTiles, PFields, PPlaces, PBlocks, PBend, PWide, PAcross, PDown, PRead, PAll, POwn, POwnAcross, POwnDown, kPasses };

/// What a pass uses beside the values, its row, the surfaces and the cells: slots by their numbers, the light and its `rest` after them.
constexpr U kLight = kSlots, kOthers = kSlots + 1, kGlints = kSlots + 2;
struct Used {
  U what;
  gpu::Access access;
};
const std::vector<Used>& used_by(U pass) {
  static const std::vector<Used> all[kPasses] = {
      {{Counts, ReadWrite}, {Tiles, Write}, {Listed, Write}, {Fields, Write}, {kGlints, Write}},
      {{Tiles, Read}, {Listed, ReadWrite}, {Fields, ReadWrite}},
      {{Tiles, Read}, {Listed, Read}, {Fields, Read}, {Whole, Write}, {Way, Write}, {Asked, Write}, {SeenBy, Write}, {Spread, Write}, {Squares, Write}},
      {{Whole, Read}, {Way, Read}, {Asked, Read}, {SeenBy, Read}, {Squares, Read}, {Blocks, Write}},
      {{Blocks, Read}, {Bend, Write}},
      {{Blocks, Read}, {Bend, Read}, {Way, Read}, {Spread, Read}, {Wide, Write}},
      {{Whole, Read}, {Asked, Read}, {SeenBy, Read}, {Wide, Read}, {RowsAsked, Write}, {RowsSeen, Write}},
      {{Whole, Read}, {RowsAsked, Read}, {RowsSeen, Read}, {Wide, Read}, {Share, Write}},
      {{Tiles, Read}, {Fields, Read}, {Whole, Read}, {Way, Read}, {Wide, Read}, {Share, Read}, {Counts, ReadWrite}, {List, Write}, {Index, Write}, {kLight, Write}, {kOthers, Write}},
      {{Counts, ReadWrite}},
      {{Counts, Read}, {Tiles, Read}, {Listed, Read}, {Fields, Read}, {List, Read}, {Own, Write}, {kLight, ReadWrite}, {kOthers, ReadWrite}},
      {{Counts, Read}, {List, Read}, {Own, Read}, {Whole, Read}, {Wide, Read}, {Index, Read}, {Sums, Write}},
      {{Counts, Read}, {List, Read}, {Own, Read}, {Sums, Read}, {Whole, Read}, {Wide, Read}, {Index, Read}, {kLight, ReadWrite}}};
  return all[pass];
}
constexpr bool by_list(U pass) { return pass >= POwn; }
constexpr bool asks(U pass) { return pass == PPlaces || pass == POwn; }

SlotRef slot(U what) { return what == kLight ? SlotRef::output(Port::Main, view3d::GlowLightPart) : what == kOthers ? SlotRef::output(Port::Main, view3d::GlowLightRest) : what == kGlints ? SlotRef::output(Port::Main, view3d::GlowLightGlints) : SlotRef::own(what); }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  constexpr U on = gpu::kStageCompute;
  Fragment f;
  f.cpu = true;
  const auto texture = [](const char* name, gpu::Format format) {
    SlotTemplate s{name, gpu::SlotKind::Texture};
    s.format = format, s.usage = gpu::kTexSampled | gpu::kTexStorage;
    return s;
  };
  using enum gpu::Format;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"table", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"counts"}, {"tiles"}, {"listed"}, {"fields"}, {"blocks"}, {"list"}, {"own"}, {"sums"},
             {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}, texture("whole", RGBA16Float), texture("way", RGBA16Float), texture("asked", RGBA16Float), texture("seen", RGBA16Float),
             texture("spread", RG16Float), texture("bend", RG16Float), texture("wide", RGBA16Float), texture("rows_asked", RGBA16Float), texture("rows_seen", RGBA16Float), texture("share", RGBA16Float), texture("index", R32Uint), texture("squares", RGBA16Float)};
  PassTemplate clear;
  clear.name = "glow_light.clear", clear.kind = gpu::PassKind::Fill, clear.uses = {{SlotRef::own(Counts), Write, gpu::kStageCopy}};
  f.passes.push_back(std::move(clear));
  for (U k = 0; k < kPasses; ++k) {
    PassTemplate p;
    p.name = std::string("glow_light.") + kNames[k];
    p.uses = {{SlotRef::own(Values), Read, on}, {SlotRef::own(Table), Read, on}, {SlotRef::input(CellsOf), Read, on}};
    for (const U part : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) p.uses.push_back({SlotRef::input(Seen, 0, part), Read, on});
    for (const Used& u : used_by(k)) p.uses.push_back({slot(u.what), u.access, on | (by_list(k) && u.what == Counts ? U(gpu::kStageIndirect) : 0u)});
    if (asks(k) && !nodes[0].inputs[Scene].empty()) p.uses.push_back({SlotRef::input(Scene), Read, on});
    p.table = Table;
    p.cost = Cost{Cost::Fs::fs(3'000'000'000'000), {}, {}};  // provisional: three milliseconds at 1080p on an L4 are the most
    f.passes.push_back(std::move(p));
  }
  PassTemplate report;
  report.name = "glow_light.report", report.kind = gpu::PassKind::Copy;
  report.uses = {{SlotRef::own(Counts), Read, gpu::kStageCopy}, {SlotRef::own(Report), Write, gpu::kStageCopy}};
  f.passes.push_back(std::move(report));
  f.judged = {{"glow_light", {Report}}};
  f.capacities = {"cells", "own", "rest", "glints"};
  return f;
}

Bytes tiles_of(U width, U height) { return Bytes((width + kTile - 1) / kTile) * ((height + kTile - 1) / kTile); }
struct Rooms {
  Bytes listed, list, rest, glints;
};
Rooms rooms(const SizeContext& c) {
  const Bytes pixels = Bytes(c.width) * c.height, tiles = Bytes((c.width + kTile - 1) / kTile) * ((c.height + kTile - 1) / kTile);
  return {c.learned[0].value_or(128 * tiles), (std::min(4 * pixels, c.learned[1].value_or(view3d::first_room(pixels, 4, 360))) + 63) / 64 * 64, std::max<Bytes>(1, std::min(3 * pixels, c.learned[2].value_or(view3d::first_rest(pixels)))), c.learned[3].value_or(16 * tiles)};
}
const FrameData& data_of(const void* frame) {
  const auto& data = regions::FrameContext::from(frame).producers.glow;
  if (!data || !data->shining || !data->view) throw std::invalid_argument("the frame context holds nothing that glows (glow::FrameData)");
  return *data;
}
std::vector<U> starts_of(const FrameData& data, const view3d::SurfaceCamera& camera, U step) { return view3d::chunk_starts(*data.view, camera, step); }

Sizes sizes(const SizeContext& c) {
  Sizes s;
  const Rooms r = rooms(c);
  const Bytes tiles = 2ull * ((c.width + kTile - 1) / kTile) * ((c.height + kTile - 1) / kTile), quarter = Bytes((c.width + 3) / 4) * ((c.height + 3) / 4);
  s.slots = {4ull * kDots + 4 * view3d::chunk_draws(*data_of(c.frame).view).size(), sizeof(View) + 8 * kTextures, kCounts, 16 * tiles, kListedBytes * r.listed, kFieldBytes * tiles, 80 * quarter, kAskerBytes * r.list, 28 * r.list, 16 * r.list, kCounts};
  s.slots.resize(kSlots);
  s.extents.resize(kSlots);
  const std::array<U, 2> half{(c.width + 1) / 2, (c.height + 1) / 2};
  for (const U k : {Whole, Way, Asked, SeenBy, Spread, Wide, RowsAsked, RowsSeen, Share, Squares}) s.extents[k] = half;
  s.extents[Bend] = {(c.width + 3) / 4, (c.height + 3) / 4};
  if (r.listed > UINT32_MAX || r.list > UINT32_MAX || r.rest > UINT32_MAX || r.glints >= 1u << 25) s.error = "engine.glow_light: more than 32 bits count";
  return s;
}

/// Of each square between four of a map's directions, with those past its edges as the octahedron folds: what the six pairs' products are.
std::array<float, kDots> dots() {
  std::array<float, kDots> out;
  const auto way = [](int x, int y) {
    constexpr int w = kWays;
    if (x < 0 || x >= w) x = std::clamp(x, 0, w - 1), y = w - 1 - y;
    if (y < 0 || y >= w) y = std::clamp(y, 0, w - 1), x = w - 1 - x;
    double a = (2 * x + 1.) / w - 1, b = (2 * y + 1.) / w - 1;
    const double c = 1 - std::abs(a) - std::abs(b);
    if (c < 0) {
      const double t = a;
      a = (1 - std::abs(b)) * (a < 0 ? -1 : 1), b = (1 - std::abs(t)) * (b < 0 ? -1 : 1);
    }
    const double n = std::sqrt(a * a + b * b + c * c);
    return std::array{a / n, b / n, c / n};
  };
  std::size_t at = 0;
  for (int y = 0; y <= int(kWays); ++y)
    for (int x = 0; x <= int(kWays); ++x) {
      const std::array four{way(x - 1, y - 1), way(x, y - 1), way(x - 1, y), way(x, y)};
      for (const auto& [i, j] : {std::pair{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}}) out[at++] = float(four[i][0] * four[j][0] + four[i][1] * four[j][1] + four[i][2] * four[j][2]);
    }
  return out;
}

view3d::SurfaceCamera camera_of(const view3d::FrameData& view, U step, U width) {
  const auto& views = view.source->view->steps;
  return view3d::surface_camera(views[std::min<std::size_t>(step, views.size() - 1)], view.width, view.height, (width - view.width) / 2);
}

void cpu(const CpuContext& c) {
  const FrameData& data = data_of(c.frame);
  static const std::array<float, kDots> all = dots();
  std::memcpy(c.stream[Values].data(), all.data(), sizeof all);
  const std::vector<U> starts = starts_of(data, camera_of(*data.view, c.nodes[0]->params[1].u, c.width), c.nodes[0]->params[1].u);
  std::memcpy(c.stream[Values].data() + sizeof all, starts.data(), 4 * starts.size());
}

void record(RecordContext& c) {
  if (c.template_index == 0) return void(c.list.fill(c.pass, 0, kCounts, 0));
  if (c.template_index == kPasses + 1) return void(c.list.copy(c.pass, 0, 0, kCounts));
  const U pass = c.template_index - 1;
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return e->end();  // the recording is refused
  const FrameData& data = data_of(c.frame);
  const Shining& g = *data.shining;
  const Node& n = *c.nodes[0];
  View v{};
  v.camera = camera_of(*data.view, n.params[1].u, c.width);
  const scene::Vec3d& origin = g.description->scene3->origin;
  for (int k = 0; k < 3; ++k) v.shift[k] = float(origin[k] - g.anchor[k]);
  v.scale = view3d::glow_scale(*g.description->view);
  const Layout at = layout_of(g.room);
  const Bytes cells = e->address(c.uses[2][0]);
  v.head = cells + at.tree.head, v.lit = cells + at.cells, v.walk = cells + at.walk, v.pairs = cells + at.tree.pairs, v.leaves = cells + at.tree.leaves, v.cells = cells + at.tree.cells;
  v.pieces = cells + at.pieces, v.running = cells + at.running, v.kept = cells + at.kept, v.maps = cells + at.maps, v.owners = cells + at.owners;
  v.dots = e->address(c.uses[0][0]);
  v.starts = starts_of(data, v.camera, n.params[1].u).empty() ? 0 : v.dots + 4 * kDots;
  std::array<Bytes, kTextures> textures{};
  for (U k = 0; k < 3; ++k) textures[k] = e->handle(c.uses[3 + k][0]);
  v.others = e->address(c.uses[6][0]);
  U use = 7, counts = 0;
  for (const Used& u : used_by(pass)) {
    const U its = c.uses[use++][0];
    switch (u.what) {
      case Counts: v.counts = e->address(its), counts = its; break;
      case Tiles: v.tiles = e->address(its); break;
      case Listed: v.listed = e->address(its); break;
      case Fields: v.fields = e->address(its); break;
      case Blocks: v.blocks = e->address(its); break;
      case List: v.list = e->address(its); break;
      case Own: v.own = e->address(its); break;
      case Sums: v.sums = e->address(its); break;
      case kGlints: v.glints = e->address(its); break;
      case kOthers: v.rest = e->address(its); break;
      default: textures[u.what == kLight ? kTextures - 1 : 3 + u.what - Whole] = e->handle(its);
    }
  }
  v.textures = row.address + sizeof v;
  v.room = g.room.cells, v.listed_room = U(c.sizes.slots[Listed] / kListedBytes), v.list_room = U(c.sizes.slots[List] / kAskerBytes);
  v.rest_room = U(c.sizes.output_bytes[0][view3d::GlowLightRest] / view3d::kGlowLightBytes);
  v.glint_room = U((c.sizes.output_bytes[0][view3d::GlowLightGlints] - 16ull * tiles_of(c.width, c.height)) / kGlintBytes);
  v.rays = kRays, v.rays_own = kRaysOwn;
  std::memcpy(row.bytes.data(), &v, sizeof v);
  std::memcpy(row.bytes.data() + sizeof v, textures.data(), sizeof textures);
  Push push{row.address};
  if (use < c.uses.size()) push.asks = 1, push.scene = e->handle(c.uses[use][0]);
  gpu::Pipeline* pipeline = c.pipelines[pass];
  const auto over = [&](U pixels) { e->dispatch(pipeline, &push, sizeof push, (c.width + pixels - 1) / pixels, (c.height + pixels - 1) / pixels); };
  switch (pass) {
    case PTiles: case PFields: e->dispatch(pipeline, &push, sizeof push, 2 * ((c.width + kTile - 1) / kTile), (c.height + kTile - 1) / kTile); break;
    case PRead: over(8); break;
    case PBlocks: case PBend: over(32); break;
    case PAll: e->dispatch(pipeline, &push, sizeof push, 1); break;
    default:
      if (by_list(pass)) e->dispatchIndirect(pipeline, &push, sizeof push, counts, 0);
      else over(16);
  }
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  std::array<U, kCounts / 4> w;
  std::memcpy(w.data(), words[0].data(), sizeof w);
  Judgement j;
  // What there was room for stands beside it.
  const auto hold = [&](U capacity, U demand, U given) {
    if (demand > given) j.overflowed(capacity, demand);
    else j.needed(capacity, demand);
  };
  hold(0, w[kListed], w[12]), hold(1, w[kList], w[13]), hold(2, w[kRest], w[14]), hold(3, w[kGlinting], w[15]);
  return j;
}

}  // namespace

NodeRef add_light(GraphBuilder& b, const Shining& g, NodeRef cells, std::optional<NodeRef> scene, NodeRef surfaces, U step) {
  const scene::FrameDescription& d = *g.description;
  scene::Encoder e("palladion.glow_light.v1");
  const auto& views = d.view->steps;
  const scene::CameraStep& camera = views[std::min<std::size_t>(step, views.size() - 1)];
  e.f32s(camera.view_from_world).u32(U(camera.projection)).f32(camera.vertical_fov).f32(camera.ortho_height).f32(camera.near).f32(camera.far);
  e.f32(view3d::glow_scale(*d.view)).raw(d.scene3->origin.data(), sizeof d.scene3->origin).raw(g.anchor.data(), sizeof g.anchor);
  std::vector<Input> asked;
  if (scene) asked.push_back(Input::of(*scene));
  return b.add(kGlowLight, {Value::of(e.done()), Value::u32(step)}, {{Input::of(surfaces)}, {Input::of(cells)}, std::move(asked)});
}

void register_glow_light(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("glow light: " + error); };
  ensure_form(r);
  NodeKind k;
  k.id = kGlowLight, k.stage = Stage::Data;
  PortDecl surfaces, cells, scene;
  surfaces.name = "surfaces";
  cells.name = "cells", cells.domain = Domain::Data, cells.structure = Structure::Records;
  scene = cells, scene.name = "scene", scene.list = true;
  k.inputs = {surfaces, cells, scene};
  ParamDecl view, step;
  view.name = "view", view.type = ParamType::Hash;
  step.name = "step", step.type = ParamType::U32;
  k.params = {view, step};
  k.output = as_port(0);
  k.reuse = Reuse::Frame;  // as the lamps' shares are: its records lie where the surfaces' do
  require(r.add_kind(std::move(k), &error));
  Implementation i;
  i.kind = kGlowLight, i.id = "glow_light", i.group = "glow_light";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
  i.forms = {view3d::kGlowLightForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {kForm}, {rays::kSceneForm}}};
  const auto module = shaders::light();
  i.exec.modules = {module};
  for (U j = 0; j < kPasses; ++j) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, kEntries[j], std::string("glow_light.") + kNames[j]});
  i.exec.plan = plan, i.exec.sizes = sizes, i.exec.cpu = cpu, i.exec.record = record, i.exec.judge = judge;
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<Bytes>>{{0, rooms(c).rest * view3d::kGlowLightBytes, 16 * tiles_of(c.width, c.height) + rooms(c).glints * kGlintBytes}}; };
  require(r.add_implementation(std::move(i), &error));
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(kGlowLight, cls, {"glow_light"}, &error));
}

}  // namespace palladion::render::glow
