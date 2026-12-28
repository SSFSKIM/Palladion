#include "palladion/render/view3d/kept_walks.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/render/regions/counters.h"
#include "palladion/render/view3d/bodies.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/hashes.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute;
constexpr U kPerRow = 64;  // kept_walks.slang's
constexpr float kThrown = .84087f;  // cloud.slang's
enum Param : U { View, Clouds, Step, Set, Divide, From, Margin, Shared = Margin, Wide };  // bodies.cpp's; From, Shared and Wide of a frame's alone

struct FarPush {
  Bytes places;
  float least, per;
  U across, tiles, size[2];
  Bytes whole, far;
};
static_assert(sizeof(FarPush) == shaders::push::kept_walks::f::size);
struct Moment {
  float to[3][4], back[3][4];
  float scale[2], first[2];
  U size[2], across, tiles;
  float least, per, on, gain;
};
static_assert(sizeof(Moment) == 144);
struct ReadHead {
  float scale[2], first[2];
  U size[2], cells[2];
  float least, per;
  U tiles_across, tiles, walked, perspective, moments, pad;
  float taken[4];
  Moment moment[2];
};
static_assert(sizeof(ReadHead) == 80 + 2 * sizeof(Moment));
struct ReadPush {
  Bytes head, cells, places, records[2];
  U first, which;
  Bytes whole, linear, far[2], seen[2];
};
static_assert(sizeof(ReadPush) == shaders::push::kept_walks::g::size);

const FrameData& data_of(const void* frame) {
  const auto* v = regions::FrameContext::from(frame).producers.view.get();
  if (!v) throw std::invalid_argument("bodies: the frame has no 3D view");
  return *v;
}
struct Area {
  std::shared_ptr<const std::vector<BodyArea>> all;
  const BodyArea* own;
  const BodyArea* operator->() const { return own; }
  const BodyArea& operator*() const { return *own; }
};
Area area_in(const scene::FrameDescription& d, const AirPicture& p, U step, U set) {
  auto all = body_areas(d, p, step);
  if (!all || set >= all->size()) throw std::invalid_argument("bodies: the frame has no such body");
  const BodyArea* own = &(*all)[set];
  return {std::move(all), own};
}
AirPicture seen_by(U width, U height, U margin) { return {width + 2 * margin, height + 2 * margin, margin}; }
constexpr Bytes listed(std::size_t tiles) { return (tiles + kPerRow - 1) / kPerRow * kPerRow * sizeof(U); }

// ---- engine.bodies.far ----
void far_record(RecordContext& c) {
  auto* e = c.open();
  if (!e) return;
  const FrameData& f = data_of(c.frame);
  const Node& n = *c.nodes.front();
  const Area a = area_in(*f.source, seen_by(f.width, f.height, n.params[Margin].u), 0, n.params[Set].u);
  const FarPush push{e->address(c.uses[1][0]), a->near, a->octaves(), a->across, a->tiles, {a->width, a->height}, e->handle(c.uses[0][0]), e->handle(c.uses[2][0])};
  e->dispatch(c.pipelines[0], &push, sizeof push, (a->width + 7) / 8, (a->height + 7) / 8);
  e->end();
}

// ---- engine.bodies.read ----
enum Slot : U { Head, Cells };
enum Pass : U { None, Carry, Read_, Lie };
Area read_area(const FrameData& f, const Node& n) { return area_in(*f.source, {f.width, f.height, 0}, n.params[Step].u, n.params[Set].u); }
std::array<U, 2> cells_of(const BodyArea& a) { return {(a.width + 1) / 2, (a.height + 1) / 2}; }

Sizes read_sizes(const SizeContext& c) {
  Sizes s;
  const FrameData& f = data_of(c.frame);
  const Node& n = *c.nodes.front();
  if (n.params[View].hash != f.source->view->hash || n.params[Clouds].hash != scene::clouds_hash(*f.source->scene3) || !f.source->walked || n.params[From].hash != f.source->walked->hash ||
      n.inputs[0].size() != f.source->walked->at.size()) {
    s.error = "the clouds are read from moments that are not the frame's";
    return s;
  }
  const Area a = read_area(f, n);
  if (n.params[Shared].u != U(a->shared) || n.params[Wide].u != widened_by(*a)) {
    s.error = "other steps read the clouds than the frame's";
    return s;
  }
  if (a->width != c.width || a->height != c.height) {
    s.error = "the bodies' picture is " + std::to_string(c.width) + " by " + std::to_string(c.height) + ", and the view's asks for " + std::to_string(a->width) + " by " + std::to_string(a->height);
    return s;
  }
  const auto cells = cells_of(*a);
  s.slots = {sizeof(ReadHead) + listed(a->list.size()), Bytes(cells[0]) * cells[1] * sizeof(U)};
  s.counts = {{"tiles", a->list.size(), std::nullopt}};
  return s;
}
void read_cpu(const CpuContext& c) {
  const FrameData& f = data_of(c.frame);
  const Node& n = *c.nodes.front();
  const scene::FrameDescription& d = *f.source;
  const U step = n.params[Step].u, set = n.params[Set].u, more = walk_margin(f.height);
  const AirPicture p{f.width, f.height, 0}, wide = seen_by(f.width, f.height, more);
  const Area a = read_area(f, n);
  const auto grid = [](const AirPicture& of, U divide, const AirSight& e, float (&scale)[2], float (&first)[2]) {  // as a walk's texels lie (bodies.cpp)
    scale[0] = 2.f * float(divide) / float(of.width), scale[1] = -2.f * float(divide) / float(of.height);
    first[0] = float(-1 + scale[0] / 2 - e.moved[0]), first[1] = float(1 + scale[1] / 2 - e.moved[1]);
  };
  ReadHead h{};
  const AirSight e = walk_sight(d, p, *a);
  grid(p, a->divide, e, h.scale, h.first);
  const auto cells = cells_of(*a);
  h.size[0] = a->width, h.size[1] = a->height, h.cells[0] = cells[0], h.cells[1] = cells[1];
  h.least = a->near, h.per = a->octaves(), h.tiles_across = a->across, h.tiles = a->tiles, h.walked = a->nothing ? 0 : a->walked, h.perspective = e.perspective;
  h.moments = U(d.walked->at.size());
  const scene::Density& cloud = d.scene3->densities[a->clouds.front()];
  // By the walk's own two depths (bodies.slang, `gone` and `deep`) this power is off by .06 at most, for white.
  for (std::size_t k = 0; k < 4; ++k) h.taken[k] = cloud.lit && k < 3 ? std::pow(std::max(1 - kThrown * cloud.color[k], 1e-3f), .43f) : 1;
  const float on = d.walked->on.at(d.walked->on.size() == 1 ? 0 : step);
  for (U k = 0; k < h.moments; ++k) {
    const scene::FrameDescription& at = *d.walked->at[k];
    const Area of = area_in(at, wide, 0, set);
    const WalkedWay way = walked_way(d, p, set, *a, at, wide);
    Moment& m = h.moment[k];
    for (std::size_t i = 0; i < 3; ++i)
      for (std::size_t j = 0; j < 4; ++j) m.to[i][j] = float(way.to[i][j]), m.back[i][j] = float(way.back[i][j]);
    grid(wide, of->divide, air_sight(at, wide, 0), m.scale, m.first);
    m.size[0] = of->width, m.size[1] = of->height, m.across = of->across, m.tiles = of->tiles, m.least = of->near, m.per = of->octaves();
    m.on = h.moments < 2 ? 1 : k ? on : 1 - on;
    // A walk's light is exposed as at its moment, and what is shown as it is isn't.
    m.gain = a->domain == schema::RadiometricDomain::DisplayReferred ? 1 : float(std::exp2(double(at.view->exposure_ev100) - double(d.view->exposure_ev100)));
  }
  std::byte* to = c.stream[Head].data();
  std::memcpy(to, &h, sizeof h), to += sizeof h;
  std::memset(to, 0xff, listed(a->list.size()));
  std::memcpy(to, a->list.data(), a->list.size() * sizeof(U));
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += c.stream[Head].size();
}
void read_record(RecordContext& c) {
  if (c.template_index == Lie) return record_lie(c, *read_area(data_of(c.frame), *c.nodes.front()), c.pipelines[Lie]);
  auto* e = c.open();
  if (!e) return;
  const FrameData& f = data_of(c.frame);
  const Node& n = *c.nodes.front();
  const Area a = read_area(f, n);
  ReadPush push{e->address(c.uses[0][0]), e->address(c.uses[1][0]), 0, {}, 0, 0, 0, f.smooth(), {}, {}};
  const auto cells = cells_of(*a);
  if (c.template_index == None) {
    const U groups = (cells[0] * cells[1] + 255) / 256;
    e->dispatch(c.pipelines[None], &push, sizeof push, std::min(groups, kPerRow), (groups + kPerRow - 1) / kPerRow);
    return e->end();
  }
  const auto& d = *f.source;
  const U moments = U(d.walked->at.size());
  // A product that both moments share is named once.
  const auto of_port = [&](U port, U k, U component = SlotRef::kAll) {
    const auto& in = n.inputs[port];
    const auto first = std::ranges::find(in, in[k].node.index, [](const Input& i) { return i.node.index; }) - in.begin();
    const auto use = std::ranges::find(c.tmpl.uses, SlotRef::input(port, std::int32_t(first), component), &UseTemplate::slot);
    if (use == c.tmpl.uses.end()) throw std::logic_error("bodies: a walk that this pass doesn't read");
    return c.uses[std::size_t(use - c.tmpl.uses.begin())].at(0);
  };
  for (U k = 0; k < moments; ++k) push.far[k] = e->handle(of_port(1, k));
  if (c.template_index == Carry) {
    const AirPicture wide = seen_by(f.width, f.height, walk_margin(f.height));
    for (U k = 0; k < moments; ++k) {
      const Area of = area_in(*d.walked->at[k], wide, 0, n.params[Set].u);
      push.which = k;
      e->dispatch(c.pipelines[Carry], &push, sizeof push, (of->width + 15) / 16, (of->height + 15) / 16);
    }
    return e->end();
  }
  for (U k = 0; k < moments; ++k) push.seen[k] = e->handle(of_port(0, k, BodiesWhole)), push.records[k] = e->address(of_port(0, k, BodiesPlaces));
  const auto& out = c.uses.back();
  push.whole = e->handle(out[BodiesWhole]), push.places = e->address(out[BodiesPlaces]);
  const U rows = U((a->list.size() + kPerRow - 1) / kPerRow);
  e->dispatch(c.pipelines[Read_], &push, sizeof push, kPerRow, rows);
  e->end();
}

ParamDecl param(const char* name, ParamType type, bool shape = false) {
  ParamDecl p;
  p.name = name, p.type = type, p.shape = shape;
  return p;
}
void add(Registry& r, NodeKind kind, Implementation i) {
  std::string error;
  const std::string id = kind.id;
  i.kind = id, i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  if (!r.add_kind(std::move(kind), &error) || !r.add_implementation(i, &error) || !std::ranges::all_of(i.classes, [&](auto cls) { return r.prefer(id, cls, {i.id}, &error); }))
    throw std::logic_error("register_kept_walks: " + error);
}
}  // namespace

std::shared_ptr<const regions::FrameContext> moment_context(std::shared_ptr<const scene::FrameDescription> at, const schema::PresetSettingsT& settings, const regions::ResourceFn& resources, const FrameData& view) {
  schema::PresetSettingsT sharp = settings;
  sharp.shutter_steps = 1;
  regions::Producers data;
  data.view = std::make_shared<const FrameData>(at, sharp, resources, view);
  return std::make_shared<const regions::FrameContext>(std::move(at), sharp, resources, std::move(data));
}

void register_kept_walks(Registry& r) {
  std::string error;
  Component distance;
  distance.name = "far", distance.format = gpu::Format::RG32Float, distance.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  if (!r.add_form({.id = kBodiesFarForm, .components = {distance}, .rounding = ""}, &error)) throw std::logic_error("register_kept_walks: " + error);
  const auto data = [](Grid grid) {
    Raster raster;
    raster.grid = grid;
    return ProductType{Domain::Data, Structure::PerPixel, graph::Coverage::None, raster};
  };
  NodeKind k;
  k.stage = Stage::Data, k.reuse = Reuse::Shared;
  PortDecl walk;
  walk.name = "walk";

  NodeKind far = k;
  far.id = kBodiesFar, far.inputs = {walk};
  far.params = {param("view", ParamType::Hash), param("clouds", ParamType::Hash), param("step", ParamType::U32), param("set", ParamType::U32), param("divide", ParamType::U32),
                param("light", ParamType::Hash), param("margin", ParamType::U32), param("width", ParamType::U32, true), param("height", ParamType::U32, true)};
  far.output = [data](const TypeArgs& a) { return data(Grid::extent(a.params[Margin + 1].u, a.params[Margin + 2].u)); };
  Implementation i;
  i.id = "clouds.far";
  i.forms = {kBodiesFarForm, "", {std::vector<std::string>{kBodiesForm}}};
  i.exec.modules = {shaders::kept_walks()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{shaders::kept_walks(), "csFar", "clouds.far"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.passes = {{"how far the clouds are", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::input(0, 0, BodiesWhole), Read, cs}, {SlotRef::input(0, 0, BodiesPlaces), Read, cs}, {SlotRef::output(), Write, cs}}, {}, {}}};
    f.passes[0].cost = Cost{Cost::Fs::fs(200'000'000'000), {}, {}, 1};  // provisional
    return f;
  };
  i.exec.record = far_record;
  add(r, std::move(far), std::move(i));

  NodeKind read = k;
  read.id = kBodiesRead;
  PortDecl walks = walk, fars;
  walks.name = "walks", walks.list = true, fars.name = "fars", fars.list = true;
  read.inputs = {walks, fars};
  read.params = {param("view", ParamType::Hash), param("clouds", ParamType::Hash), param("step", ParamType::U32), param("set", ParamType::U32), param("divide", ParamType::U32, true), param("from", ParamType::Hash), param("shared", ParamType::U32), param("wide", ParamType::U32)};
  read.output = [data](const TypeArgs& a) { return data(Grid::frame(1, a.params[Divide].u)); };
  Implementation w;
  w.id = "clouds.read";
  w.forms = {kBodiesForm, "", {std::vector<std::string>{kBodiesForm}, std::vector<std::string>{kBodiesFarForm}}};
  w.exec.modules = {shaders::kept_walks(), shaders::bodies_lie()};
  for (const char* entry : {"csNone", "csCarry", "csRead"}) w.exec.pipelines.push_back(gpu::ComputePipelineDesc{shaders::kept_walks(), entry, std::string("clouds.") + entry});
  w.exec.pipelines.push_back(lie_pipeline());
  w.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) {
    const NodeShape& n = nodes.front();
    Fragment f;
    f.cpu = true;
    f.slots = {{"head", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"cells"}};
    PassTemplate none, carry, all;
    none.name = "no cloud yet", carry.name = "clouds go where they are now", all.name = "clouds read";
    none.uses = {{SlotRef::own(Head), Read, cs}, {SlotRef::own(Cells), Write, cs}};
    carry.uses = {{SlotRef::own(Head), Read, cs}, {SlotRef::own(Cells), ReadWrite, cs}};
    all.uses = {{SlotRef::own(Head), Read, cs}, {SlotRef::own(Cells), Read, cs}};
    for (PassTemplate* p : {&carry, &all})
      for (U k = 0; k < n.inputs[1].size(); ++k)
        if (n.inputs[1][k].first_same == k) p->uses.push_back({SlotRef::input(1, std::int32_t(k)), Read, cs});
    for (U k = 0; k < n.inputs[0].size(); ++k)
      if (n.inputs[0][k].first_same == k)
        for (const U part : {BodiesWhole, BodiesPlaces}) all.uses.push_back({SlotRef::input(0, std::int32_t(k), part), Read, cs});
    all.uses.push_back({SlotRef::output(), Write, cs});
    for (PassTemplate* p : {&none, &carry, &all}) p->kind = gpu::PassKind::Compute, p->cost = Cost{Cost::Fs::fs(200'000'000'000), {}, {}, 2}, f.passes.push_back(std::move(*p));  // provisional
    f.passes.push_back(lie_pass());
    return f;
  };
  w.exec.sizes = read_sizes, w.exec.cpu = read_cpu, w.exec.record = read_record;
  w.exec.outputs = [](const SizeContext& c) {
    const Area a = read_area(data_of(c.frame), *c.nodes.front());
    return std::vector<std::vector<Bytes>>{{0, a->bytes()}};
  };
  add(r, std::move(read), std::move(w));
}

}  // namespace palladion::render::view3d
