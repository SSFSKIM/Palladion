#include "palladion/render/view3d/bodies.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/ir/light_colour.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/hashes.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;
using scene::Density;
constexpr U cs = gpu::kStageCompute;

const FrameData& data_of(const void* frame) {
  const auto* v = regions::FrameContext::from(frame).producers.view.get();
  if (!v) throw std::invalid_argument("bodies: the frame has no 3D view");
  return *v;
}

// ---- engine.clouds.shape ----
constexpr U kGroup = 8;
struct BallRecord {  // cloud_shape.slang's
  float at[3], radius;
};
struct ShapePush {
  Bytes balls;
  U cells[3], per_row, at[2], count, pad;
  Bytes grids;
};
static_assert(sizeof(ShapePush) == shaders::push::cloud_shape::g::size);

Sizes shape_sizes(const SizeContext& c) {
  Sizes s;
  const scene::Scene3& scene = *data_of(c.frame).source->scene3;
  if (c.nodes.front()->params[0].hash != scene::cloud_shapes_hash(scene)) {
    s.error = "the clouds' shapes are not the frame's";
    return s;
  }
  const CloudAtlas atlas = cloud_atlas(scene);
  Bytes balls = 0, asked = 0;
  for (const auto& g : atlas.grids) balls += g.cloud->balls.size(), asked += g.cloud->balls.size() * Bytes(g.cells[0]) * g.cells[1] * g.cells[2];
  s.slots = {balls * sizeof(BallRecord)};
  s.counts = {{"balls", asked, std::nullopt}};
  return s;
}
void shape_cpu(const CpuContext& c) {
  const CloudAtlas atlas = cloud_atlas(*data_of(c.frame).source->scene3);
  std::byte* to = c.stream[0].data();
  for (const auto& g : atlas.grids)
    for (const auto& b : g.cloud->balls) {
      const auto in = [&](std::size_t k) { return float((double(b.at[k]) - g.low[k]) / g.cell); };
      const BallRecord r{{in(0), in(1), in(2)}, float(b.radius / g.cell)};
      std::memcpy(to, &r, sizeof r), to += sizeof r;
    }
}
void shape_record(RecordContext& c) {
  const CloudAtlas atlas = cloud_atlas(*data_of(c.frame).source->scene3);
  auto* e = c.open();
  if (!e) return;
  Bytes at = e->address(c.uses[0][0]);
  for (const auto& g : atlas.grids) {
    const ShapePush push{at, {g.cells[0], g.cells[1], g.cells[2]}, g.per_row, {g.x, g.y}, U(g.cloud->balls.size()), 0, e->handle(c.uses[1][0])};
    const U down = (g.cells[2] + g.per_row - 1) / g.per_row;
    e->dispatch(c.pipelines[0], &push, sizeof push, (g.per_row * g.cells[0] + kGroup - 1) / kGroup, (down * g.cells[1] + kGroup - 1) / kGroup);
    at += g.cloud->balls.size() * sizeof(BallRecord);
  }
  e->end();
}

// ---- engine.bodies ----
constexpr U kPerRow = 64;  // bodies.slang's
struct WalkHead {
  float eye[3];
  U perspective;
  float across[3];
  U clouds;
  float up[3];
  U tiles_across;
  float ahead[3];
  U tiles;
  float scale[2], first[2];
  float least, per;
  U size[2];
  U walked, clouds_at, pad[2];
};
static_assert(sizeof(WalkHead) == 112);
struct CloudRecord {  // cloud.slang's
  float own[3][4];
  float colour[3], thick;
  U cells[3], per_row, at[2];
  float pad[2];
};
static_assert(sizeof(CloudRecord) == 96);
struct WalkPush {
  Bytes head, places;
  U first, pad;
  float one[2];
  Bytes grids, linear, whole;
};
static_assert(sizeof(WalkPush) == shaders::push::bodies::g::size);

enum Param : U { View, Clouds, Step, Set, Divide };
AirPicture picture_of(const FrameData& f) { return {f.width, f.height, 0}; }
template <class Context>
BodyArea area_of(const Context& c) {
  const Node& n = *c.nodes.front();
  auto all = body_areas(*data_of(c.frame).source, picture_of(data_of(c.frame)), n.params[Step].u);
  return std::move(all.at(n.params[Set].u));
}
std::vector<const Density*> clouds_of(const scene::Scene3& s, schema::RadiometricDomain domain) {
  std::vector<const Density*> out;
  for (const Density& d : s.densities)
    if (d.kind == Density::Kind::Cloud && d.domain == domain) out.push_back(&d);
  return out;
}
constexpr Bytes listed(std::size_t tiles) { return (tiles + kPerRow - 1) / kPerRow * kPerRow * sizeof(U); }

Sizes walk_sizes(const SizeContext& c) {
  Sizes s;
  const FrameData& f = data_of(c.frame);
  const Node& n = *c.nodes.front();
  if (n.params[View].hash != f.source->view->hash || n.params[Clouds].hash != scene::clouds_hash(*f.source->scene3) || n.params[Set].u >= body_count(*f.source->scene3)) {
    s.error = "the bodies are not the frame's";
    return s;
  }
  const BodyArea a = area_of(c);
  if (a.width != c.width || a.height != c.height) {
    s.error = "the bodies' picture is " + std::to_string(c.width) + " by " + std::to_string(c.height) + ", and the view's asks for " + std::to_string(a.width) + " by " + std::to_string(a.height);
    return s;
  }
  const auto clouds = clouds_of(*f.source->scene3, a.domain);
  if (clouds.size() > 32) s.error = "more than 32 clouds in one frame";  // a bit each in the walk
  s.slots = {sizeof(WalkHead) + listed(a.list.size()) + clouds.size() * sizeof(CloudRecord)};
  s.counts = {{"tiles", (a.list.size() + kPerRow - 1) / kPerRow, 1}};
  return s;
}
void walk_cpu(const CpuContext& c) {
  const FrameData& f = data_of(c.frame);
  const scene::Scene3& scene = *f.source->scene3;
  const BodyArea a = area_of(c);
  const U step = c.nodes.front()->params[Step].u;
  const AirSight e = walk_sight(*f.source, picture_of(f), a);
  WalkHead h{};
  const auto put3 = [](float (&to)[3], const std::array<double, 3>& v) { std::ranges::transform(v, to, [](double x) { return float(x); }); };
  put3(h.eye, e.eye), put3(h.across, e.across), put3(h.up, e.up), put3(h.ahead, e.ahead);
  h.perspective = e.perspective;
  h.tiles_across = a.across, h.tiles = a.tiles;
  h.scale[0] = 2.f * float(a.divide) / float(f.width), h.scale[1] = -2.f * float(a.divide) / float(f.height);
  h.first[0] = float(-1 + h.scale[0] / 2 - e.moved[0]), h.first[1] = float(1 + h.scale[1] / 2 - e.moved[1]);
  h.least = a.near, h.per = a.octaves();
  h.size[0] = a.width, h.size[1] = a.height, h.walked = a.walked;
  const auto clouds = clouds_of(scene, a.domain);
  h.clouds = U(clouds.size()), h.clouds_at = U((sizeof h + listed(a.list.size())) / sizeof(U));
  std::byte* to = c.stream[0].data();
  std::memcpy(to, &h, sizeof h), to += sizeof h;
  std::memset(to, 0xff, listed(a.list.size()));
  std::memcpy(to, a.list.data(), a.list.size() * sizeof(U)), to += listed(a.list.size());
  const CloudAtlas atlas = cloud_atlas(scene);
  const double exposure = 1 / (1.2 * std::exp2(double(f.source->view->exposure_ev100)));  // prepare.cpp's
  std::size_t at = 0;
  for (const Density& d : scene.densities) {
    if (d.kind != Density::Kind::Cloud) continue;
    const auto& g = atlas.grids[atlas.of[at++]];
    if (d.domain != a.domain) continue;
    CloudRecord r{};
    const auto in = air_inverse(*f.source, d, step);  // the view's world to the cloud's own space, by rows
    for (std::size_t k = 0; k < 3; ++k)
      for (std::size_t j = 0; j < 4; ++j) r.own[k][j] = float((in[k][j] - (j == 3 ? g.low[k] : 0)) / g.cell);
    const bool shown = d.domain == schema::RadiometricDomain::DisplayReferred;
    auto colour = d.color;
    if (!shown) ir::turn_to_light(colour);
    for (std::size_t k = 0; k < 3; ++k) r.colour[k] = float(colour[k] * (shown ? 1. : exposure)), r.cells[k] = g.cells[k];
    r.thick = d.amount, r.per_row = g.per_row, r.at[0] = g.x, r.at[1] = g.y;
    std::memcpy(to, &r, sizeof r), to += sizeof r;
  }
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += c.stream[0].size();
}
void walk_record(RecordContext& c) {
  const FrameData& f = data_of(c.frame);
  auto* e = c.open();
  if (!e) return;
  const CloudAtlas atlas = cloud_atlas(*f.source->scene3);
  const auto& out = c.uses[1];
  const WalkPush push{e->address(c.uses[0][0]), e->address(out[BodiesPlaces]), U(c.chunk.begin) * kPerRow, 0,
                      {1.f / float(atlas.width), 1.f / float(atlas.height)}, e->handle(c.uses[2][0]), f.smooth(), e->handle(out[BodiesWhole])};
  if (c.chunk.end > c.chunk.begin) e->dispatch(c.pipelines[0], &push, sizeof push, kPerRow, U(c.chunk.end - c.chunk.begin));
  e->end();
}

void add(Registry& r, NodeKind kind, Implementation i) {
  std::string error;
  const std::string id = kind.id;
  i.kind = id, i.classes = {gpu::DeviceClass::VulkanCore};
  if (!r.add_kind(std::move(kind), &error) || !r.add_implementation(i, &error) || !r.prefer(id, gpu::DeviceClass::VulkanCore, {i.id}, &error))
    throw std::logic_error("register_bodies: " + error);
}
ParamDecl param(const char* name, ParamType type, bool shape = false) {
  ParamDecl p;
  p.name = name, p.type = type, p.shape = shape;
  return p;
}
}  // namespace

CloudAtlas cloud_atlas(const scene::Scene3& s) {
  constexpr U kWide = 4096, kMostSide = 16384, kMostAlong = 160;
  CloudAtlas out;
  for (const Density& d : s.densities) {
    if (d.kind != Density::Kind::Cloud) continue;
    const auto same = std::ranges::find_if(out.grids, [&](const auto& g) { return g.cloud->hash == d.cloud->hash; });
    out.of.push_back(U(same - out.grids.begin()));
    if (same != out.grids.end()) continue;
    std::array<double, 3> lo{INFINITY, INFINITY, INFINITY}, hi{-INFINITY, -INFINITY, -INFINITY};
    double least = INFINITY;
    for (const auto& b : d.cloud->balls) {
      least = std::min(least, double(b.radius));
      for (std::size_t k = 0; k < 3; ++k) lo[k] = std::min(lo[k], double(b.at[k]) - b.radius), hi[k] = std::max(hi[k], double(b.at[k]) + b.radius);
    }
    CloudAtlas::Grid g{};
    g.cloud = d.cloud.get();
    const double longest = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]});
    g.cell = std::clamp(least / 8, longest / kMostAlong, longest / 32);
    for (std::size_t k = 0; k < 3; ++k) {  // a cell around it that is empty
      g.cells[k] = U(std::ceil((hi[k] - lo[k]) / g.cell - 1e-6)) + 2;
      g.low[k] = .5 * (lo[k] + hi[k]) - .5 * g.cells[k] * g.cell;
    }
    g.per_row = std::clamp(kWide / g.cells[0], 1u, g.cells[2]);
    g.x = 0, g.y = out.height;
    out.width = std::max(out.width, g.per_row * g.cells[0]);
    out.height += (g.cells[2] + g.per_row - 1) / g.per_row * g.cells[1];
    out.grids.push_back(g);
  }
  if (out.height > kMostSide) throw std::invalid_argument("the clouds of one frame have more different shapes than there is room for");
  return out;
}

std::vector<NodeRef> add_bodies(GraphBuilder& b, const scene::FrameDescription& d, U step) {
  const scene::Scene3& s = *d.scene3;
  std::vector<NodeRef> out;
  const auto areas = body_areas(d, {16, 16, 0}, step);  // whose size no kind asks
  if (areas.empty() || areas[0].shader) return out;  // clouds come first
  const CloudAtlas atlas = cloud_atlas(s);
  const Input shapes = Input::of(b.add(kCloudShapes, {Value::of(scene::cloud_shapes_hash(s)), Value::u32(atlas.width), Value::u32(atlas.height)}));
  for (U k = 0; k < areas.size() && !areas[k].shader; ++k)
    out.push_back(b.add(kBodies, {Value::of(d.view->hash), Value::of(scene::clouds_hash(s)), Value::u32(areas[k].step), Value::u32(k), Value::u32(areas[k].divide)}, {{shapes}}));
  return out;
}

namespace {
Component texture(const char* name, gpu::Format format) {
  Component c;
  c.name = name, c.format = format, c.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  return c;
}
}  // namespace
void ensure_bodies_form(Registry& r) {
  if (r.form(kBodiesForm)) return;
  std::string error;
  Component places;
  places.name = "places", places.kind = gpu::SlotKind::Bytes, places.record_bytes = 32, places.defined_by = "whole";
  if (!r.add_form({.id = kBodiesForm, .components = {texture("whole", gpu::Format::RGBA16Float), places}, .rounding = ""}, &error)) throw std::logic_error("ensure_bodies_form: " + error);
}

void register_bodies(Registry& r) {
  ensure_bodies_form(r);
  std::string error;
  if (!r.add_form({.id = kCloudShapesForm, .components = {texture("grids", gpu::Format::RG16Float)}, .rounding = ""}, &error)) throw std::logic_error("register_bodies: " + error);
  const auto data = [](Grid grid) {
    Raster raster;
    raster.grid = grid;
    return ProductType{Domain::Data, Structure::PerPixel, graph::Coverage::None, raster};
  };
  NodeKind k;
  k.stage = Stage::Data, k.reuse = Reuse::Shared;
  NodeKind shape = k;
  shape.id = kCloudShapes;
  shape.params = {param("shapes", ParamType::Hash), param("width", ParamType::U32, true), param("height", ParamType::U32, true)};
  shape.output = [data](const TypeArgs& a) { return data(Grid::extent(a.params[1].u, a.params[2].u)); };
  Implementation i;
  i.id = "clouds.shape";
  i.forms = {kCloudShapesForm, "", {}};
  i.exec.modules = {shaders::cloud_shape()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{shaders::cloud_shape(), "csCloudShape", "clouds.shape"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"balls", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    f.passes = {{"clouds' shapes", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(0), Read, cs}, {SlotRef::output(), Write, cs}}, {}, {}}};
    f.passes[0].cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {{"balls", Cost::Fs::fs(2'000)}}, 32};  // provisional
    return f;
  };
  i.exec.sizes = shape_sizes, i.exec.cpu = shape_cpu, i.exec.record = shape_record;
  add(r, std::move(shape), std::move(i));

  NodeKind walk = k;
  walk.id = kBodies;
  PortDecl shapes;
  shapes.name = "shapes";
  walk.inputs = {shapes};
  walk.params = {param("view", ParamType::Hash), param("clouds", ParamType::Hash), param("step", ParamType::U32), param("set", ParamType::U32), param("divide", ParamType::U32, true)};
  walk.output = [data](const TypeArgs& a) { return data(Grid::frame(1, a.params[Divide].u)); };
  Implementation w;
  w.id = "clouds.walk";
  w.forms = {kBodiesForm, "", {std::vector<std::string>{kCloudShapesForm}}};
  w.exec.modules = {shaders::bodies()};
  w.exec.pipelines = {gpu::ComputePipelineDesc{shaders::bodies(), "csWalkBodies", "clouds.walk"}};
  w.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"walk", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    f.passes = {{"walk through clouds", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(0), Read, cs}, {SlotRef::output(), Write, cs}, {SlotRef::input(0), Read, cs}}, {}, {}}};
    f.passes[0].cut = CutAxis{"tiles", 1, std::nullopt};
    f.passes[0].cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {{"tiles", Cost::Fs::fs(20'000'000'000)}}};  // provisional: 64 tiles of 64 lines
    return f;
  };
  w.exec.sizes = walk_sizes, w.exec.cpu = walk_cpu, w.exec.record = walk_record;
  w.exec.outputs = [](const SizeContext& c) {
    const BodyArea a = area_of(c);
    return std::vector<std::vector<Bytes>>{{0, a.places() + a.walked * kBodyTileBytes}};
  };
  add(r, std::move(walk), std::move(w));

  // What a shader draws: a package brings its code, and with it the implementation.
  NodeKind space = k;
  space.id = kSpace;
  PortDecl textures;
  textures.name = "textures", textures.list = true;
  space.inputs = {textures};
  space.params = {param("view", ParamType::Hash), param("of", ParamType::Hash), param("call", ParamType::Hash), param("step", ParamType::U32), param("set", ParamType::U32), param("divide", ParamType::U32, true)};
  space.output = [data](const TypeArgs& a) { return data(Grid::frame(1, a.params[5].u)); };
  if (!r.add_kind(std::move(space), &error)) throw std::logic_error("register_bodies: " + error);
}

}  // namespace palladion::render::view3d
