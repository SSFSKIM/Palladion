// engine.inside_shares: a body's structure for rays, then the walks, so many rows of places at a time, each told by its places and groups
// before the next begin (shaders/inside/shares.slang).
#include "palladion/render/inside/shares.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/render/regions/context.h"
#include "palladion/shaders/pld_inside_shaders.h"

namespace palladion::render::inside {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

constexpr U kRows = 128, kBatches = Places::kMost / kRows, kThreads = 64;
constexpr Bytes kWalks = 384'000'000;     // of a body, shared among its places
constexpr U kFew = 64, kMany = 1024;      // walks of a thread of a row at least and at most
constexpr Bytes kGroup = 32;              // shares.slang's GroupSum

struct Push {
  Bytes body = 0, skin = 0, came = 0, groups = 0, rows = 0;
  U first = 0, count = 0, walks = 0, pad = 0;
};
static_assert(sizeof(Push) == shaders::push::shares::g::size);
static_assert(sizeof(Body::Head) % 16 == 0 && sizeof(Places::Node) == 32 && sizeof(Spot) == 12);

enum Slot : U { Told, Bottom, Top, Records, Scratch, Came, Groups };
enum Pass : U { Tell, Skin_, Scene, Walk };  // Walk and on: one a batch

const Body& body_of(const void* frame, const Node& n) {
  const auto& data = regions::FrameContext::from(frame).producers.inside;
  if (!data) throw std::invalid_argument("engine.inside_shares: the frame context holds no bodies (inside::FrameData)");
  return data->body(n.params[0].hash);
}
Bytes up(Bytes v) { return (v + 255) / 256 * 256; }
gpu::StructureDesc skin_of(const Body& b) {
  gpu::StructureDesc d;
  d.triangles = {{.vertices = b.vertices, .triangles = b.head().triangles}};
  return d;
}
gpu::StructureDesc scene_of() { return {.instances = 1, .top = true}; }
gpu::StructureSizes measured(const gpu::Device* device, const gpu::StructureDesc& d) {
  if (!device) throw std::invalid_argument("engine.inside_shares: a structure's size is the device's to say, and the instance has none");
  const gpu::StructureSizes z = device->structureSizes(d);
  if (!z.refusal.empty()) throw std::invalid_argument("engine.inside_shares: " + z.refusal);
  return z;
}
U walks_of(U places) { return std::clamp(U(kWalks / kThreads / places), kFew, kMany); }

Fragment plan(const PlanContext& pc) {
  constexpr U build = gpu::kStageStructure, kernel = gpu::kStageCompute, copy = gpu::kStageCopy;
  Fragment f;
  f.cpu = true;
  f.slots = {{"body", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"skin", gpu::SlotKind::Structure}, {"scene", gpu::SlotKind::Structure},
             {"records", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"scratch"}, {"came"}, {"groups"}};
  f.slots[Records].recorded = true;
  const auto pass = [&](std::string name, gpu::PassKind kind, std::vector<UseTemplate> uses) {
    PassTemplate p;
    p.name = "inside_shares." + std::move(name), p.kind = kind, p.uses = std::move(uses);
    f.passes.push_back(std::move(p));
  };
  pass("tell", gpu::PassKind::Copy, {{SlotRef::own(Told), Read, copy}, {SlotRef::output(), Write, copy}});
  pass("skin", gpu::PassKind::BuildStructures, {{SlotRef::own(Told), Read, build}, {SlotRef::own(Scratch), Write, build}, {SlotRef::own(Bottom), Write, build}});
  pass("scene", gpu::PassKind::BuildStructures, {{SlotRef::own(Records), Read, build}, {SlotRef::own(Bottom), Read, build}, {SlotRef::own(Scratch), Write, build}, {SlotRef::own(Top), Write, build}});
  for (U k = 0; k < kBatches; ++k) {
    pass("walk", gpu::PassKind::Compute, {{SlotRef::output(), ReadWrite, kernel}, {SlotRef::own(Top), Read, kernel}, {SlotRef::own(Came), k ? ReadWrite : Write, kernel}, {SlotRef::own(Groups), k ? ReadWrite : Write, kernel}});
    if (pc.device_class != gpu::DeviceClass::AppleTile) continue;
    PassTemplate& p = f.passes.back();  // a Mac draws its screen between dispatches: a walk there takes some 40 ns, one beside another
    p.cost = Cost{Cost::Fs::fs(20'000'000'000), {}, {{"walks " + std::to_string(k), Cost::Fs::fs(40'000'000)}}};
    p.cut = CutAxis{"rows " + std::to_string(k), 1, std::nullopt};
  }
  return f;
}
std::pair<U, U> batch(const Body& b, U k) {
  const U places = b.head().places;
  return {std::min(k * kRows, places), std::min((k + 1) * kRows, places)};
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const Body& b = body_of(c.frame, *c.nodes[0]);
    const Body::Head& h = b.head();
    const gpu::StructureSizes skin = measured(c.device, skin_of(b)), scene = measured(c.device, scene_of());
    const Bytes rows = std::min(kRows, h.places);
    s.slots = {b.bytes.size(), up(skin.structure), up(scene.structure), c.device->facts().rays.instanceBytes, std::max(skin.build, scene.build), rows * h.places * 12, rows * (h.level[Places::kLevels] - h.places) * kGroup};
    if (c.fragment.passes[Walk].cut)
      for (U k = 0; k < kBatches; ++k) {
        const auto [from, to] = batch(b, k);
        const Bytes each = Bytes(walks_of(h.places)) * kThreads, many = std::max(to - from, 1u);  // an empty one is drawn as nothing
        s.counts.push_back({"rows " + std::to_string(k), many, 1}), s.counts.push_back({"walks " + std::to_string(k), many * each, each});
      }
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void record(RecordContext& c) {
  const Body& b = body_of(c.frame, *c.nodes[0]);
  const Body::Head& h = b.head();
  if (c.template_index == Tell) return void(c.list.copy(c.pass, 0, 0, b.bytes.size()));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto at = [&](U use) { return c.uses[use].at(0); };
  if (c.template_index == Skin_) {
    const gpu::StructureDesc desc = skin_of(b);
    gpu::TriangleData t;
    t.vertices = gpu::BuildSource::slot(at(0), Bytes(h.points) * 4), t.indices = gpu::BuildSource::slot(at(0), Bytes(h.corners) * 4);
    gpu::BottomBuild build;
    build.desc = &desc, build.triangles = {&t, 1}, build.into = {at(2), 0, up(c.device.structureSizes(desc).structure)}, build.scratch = at(1);
    e->buildBottom({&build, 1});
  } else if (c.template_index == Scene) {
    const gpu::StructureDesc desc = scene_of();
    gpu::Instance one;
    one.structure = {at(1), 0, up(c.device.structureSizes(skin_of(b)).structure)};
    gpu::TopBuild build;
    build.desc = &desc, build.into = at(3), build.scratch = at(2), build.records = at(0), build.instances = {&one, 1};
    e->buildTop(build);
  } else {
    const auto [from, to] = batch(b, c.template_index - Walk);
    const U first = from + U(c.chunk.begin), count = c.tmpl.cut ? std::min(U(c.chunk.end - c.chunk.begin), to - std::min(to, first)) : to - from;
    Push p;
    p.body = e->address(at(0)), p.skin = e->handle(at(1)), p.came = e->address(at(2)), p.groups = e->address(at(3));
    p.rows = p.body + Bytes(h.rows) * 4;
    p.first = first, p.count = count, p.walks = walks_of(h.places);
    if (count) e->dispatch(c.pipelines[0], &p, sizeof p, count);
  }
  e->end();
}

}  // namespace

NodeRef add_shares(GraphBuilder& b, const Body& body) { return b.add(kShares, {Value::of(body.hash)}, {}); }

void register_shares(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("engine.inside_shares: " + error);
  };
  NodeKind k;
  k.id = kShares;
  k.stage = Stage::Data, k.reuse = Reuse::Shared;
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  ParamDecl body;
  body.name = "body", body.type = ParamType::Hash;
  k.params = {body};
  require(r.add_kind(std::move(k), &error));
  Component rows;
  rows.name = "rows", rows.kind = gpu::SlotKind::Bytes, rows.record_bytes = 4;
  require(r.add_form({kSharesForm, {rows}, ""}, &error));
  Implementation i;
  i.kind = kShares, i.id = "inside_shares";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
  i.forms = {kSharesForm, "", {}};
  const auto module = shaders::shares();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csShares", "inside.shares"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext& c) { return plan(c); };
  i.exec.sizes = sizes;
  i.exec.outputs = [](const SizeContext& c) -> std::vector<std::vector<Bytes>> {
    try {
      return {{body_of(c.frame, *c.nodes[0]).whole()}};
    } catch (const std::exception&) {
      return {{256}};  // `sizes` says why
    }
  };
  i.exec.cpu = [](const CpuContext& c) {
    const Body& b = body_of(c.frame, *c.nodes[0]);
    std::memcpy(c.stream[Told].data(), b.bytes.data(), b.bytes.size());
  };
  i.exec.record = record;
  require(r.add_implementation(i, &error));
  for (const auto cls : i.classes) require(r.prefer(kShares, cls, {i.id}, &error));
}

}  // namespace palladion::render::inside
