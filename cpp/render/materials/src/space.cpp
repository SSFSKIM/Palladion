#include "palladion/render/materials/space.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/shaders.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "palladion/render/package/node.h"
#include "palladion/render/pictures/map.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/view3d/bodies.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/hashes.h"

namespace palladion::render::materials {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;
namespace S = schema;
constexpr U cs = gpu::kStageCompute;

enum Param : U { Of = 1, CallHash, Step, Set, Divide };
constexpr U kPerRow = 64;  // space_rays.slang's
constexpr char kTiles[] = "tiles";

struct Head {  // SpaceHead
  float eye[3];
  U perspective;
  float across[3];
  U tiles_across;
  float up[3];
  U tiles;
  float ahead[3];
  U walked;
  float scale[2], first[2];
  float own[3][4];
  float low[3], least;
  float high[3], per;
  U size[2];
  float light, cover;
  float side, opening, sharp;
  U seed, turns;
};
static_assert(sizeof(Head) == 196);
// cpp/shaderc/src/wrapper.cpp's, for along_ray.v1. After it the handles of the textures that other shaders make or the package
// holds, in the order of the fields, and the picture's.
struct Push {
  Bytes head, places, values;
  U first, pad;
};
constexpr std::size_t kMostTextures = (gpu::kPushBytes - sizeof(Push)) / sizeof(Bytes) - 1;

const view3d::FrameData& view_of(const void* frame) {
  const auto* v = regions::FrameContext::from(frame).producers.view.get();
  if (!v) throw std::invalid_argument("what a shader draws in space: the frame has no 3D view");
  return *v;
}
const package::FrameData& shaders_of(const void* frame) {
  const auto* d = regions::FrameContext::from(frame).producers.shaders.get();
  if (!d) throw std::invalid_argument("what a shader draws in space: the frame context holds none of its package's shaders");
  return *d;
}
const package::FrameData::Call& call_of(const void* frame, const Node& n) {
  const auto* c = shaders_of(frame).find(n.params[CallHash].hash);
  if (!c) throw std::invalid_argument("what a shader draws in space: the frame's data holds no such call");
  return *c;
}
view3d::AirPicture picture_of(const view3d::FrameData& f) { return {f.width, f.height, 0}; }
template <class Context>
view3d::BodyArea area_of(const Context& c) {
  const view3d::FrameData& f = view_of(c.frame);
  const Node& n = *c.nodes.front();
  const auto areas = view3d::body_areas(*f.source, picture_of(f), n.params[Step].u);
  const auto& all = *areas;
  if (n.params[Set].u >= all.size() || !all[n.params[Set].u].drawn() || n.params[Of].hash != scene::density_hash(*f.source->scene3, f.source->scene3->densities[all[n.params[Set].u].shader]))
    throw std::invalid_argument("what a shader draws in space is not the frame's");
  return all[n.params[Set].u];
}
constexpr Bytes listed(std::size_t tiles) { return (tiles + kPerRow - 1) / kPerRow * kPerRow * sizeof(U); }
constexpr Bytes aligned(Bytes v) { return (v + 15) & ~Bytes(15); }

Bytes operations_of(const S::BakedShader& row) { return std::min<Bytes>(row.operations(), Bytes(1) << 44) + 1500; }  // and the engine's round it

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const view3d::FrameData& f = view_of(c.frame);
    const Node& n = *c.nodes.front();
    if (n.params[0].hash != f.source->view->hash) throw std::invalid_argument("what a shader draws in space is seen from elsewhere than the frame");
    const view3d::BodyArea a = area_of(c);
    if (a.width != c.width || a.height != c.height)
      throw std::invalid_argument("the picture of what a shader draws in space is " + std::to_string(c.width) + " by " + std::to_string(c.height) + ", and the view asks for " + std::to_string(a.width) + " by " + std::to_string(a.height));
    const auto& call = call_of(c.frame, n);
    const auto& shader = shaders_of(c.frame).package().shaders()[call.shader];
    if (std::size_t textures = std::size_t(std::ranges::count(call.images, -1)); textures > kMostTextures)
      throw std::invalid_argument("\"" + shader.name + "\" reads " + std::to_string(textures) + " textures that shaders make; what draws in space reads " + std::to_string(kMostTextures) + " at the most");
    if (n.inputs[0].size() != std::size_t(std::ranges::count(call.images, -1))) throw std::invalid_argument("the graph has other textures for what a shader draws in space than its frame");
    s.slots = {aligned(sizeof(Head) + listed(a.list.size())) + call.words.size() * sizeof(U) + (call.images.size() + call.samplers.size()) * sizeof(Bytes) + 16};
    const Bytes rows = (a.list.size() + kPerRow - 1) / kPerRow, rays = 64 * kPerRow;
    s.counts = {{"rows", rows, 1}, {"operations", operations_of(*shader.row) * rays * rows, operations_of(*shader.row) * rays},
                {"reads", shader.row->texture_reads() * rays * rows, shader.row->texture_reads() * rays}};
    const Bytes tiles = a.list.size();  // what a Mac cuts it by
    s.counts.insert(s.counts.end(), {{kTiles, std::max<Bytes>(tiles, 1), 1}, {"tiles' operations", operations_of(*shader.row) * 64 * tiles, operations_of(*shader.row) * 64},
                                     {"tiles' reads", shader.row->texture_reads() * 64 * tiles, shader.row->texture_reads() * 64}});
  } catch (const std::invalid_argument& e) {
    s.error = e.what();
  }
  return s;
}

void cpu(const CpuContext& c) {
  const view3d::FrameData& f = view_of(c.frame);
  const Node& n = *c.nodes.front();
  const view3d::BodyArea a = area_of(c);
  const scene::Density& of = f.source->scene3->densities[a.shader];
  const U step = n.params[Step].u;
  const view3d::AirSight e = view3d::walk_sight(*f.source, picture_of(f), a);
  Head h{};
  const auto put3 = [](float (&to)[3], const std::array<double, 3>& v) { std::ranges::transform(v, to, [](double x) { return float(x); }); };
  put3(h.eye, e.eye), put3(h.across, e.across), put3(h.up, e.up), put3(h.ahead, e.ahead);
  h.perspective = e.perspective, h.tiles_across = a.across, h.tiles = a.tiles, h.walked = a.walked;
  h.scale[0] = 2.f * float(a.divide) / float(f.width), h.scale[1] = -2.f * float(a.divide) / float(f.height);
  h.first[0] = float(-1 + h.scale[0] / 2 - e.moved[0]), h.first[1] = float(1 + h.scale[1] / 2 - e.moved[1]);
  const auto in = view3d::air_inverse(*f.source, of, step);
  for (std::size_t k = 0; k < 3; ++k)
    for (std::size_t j = 0; j < 4; ++j) h.own[k][j] = float(in[k][j]);
  for (std::size_t k = 0; k < 3; ++k) h.low[k] = of.boxed ? of.low[k] : -INFINITY, h.high[k] = of.boxed ? of.high[k] : INFINITY;
  h.least = a.near, h.per = a.octaves(), h.size[0] = a.width, h.size[1] = a.height;
  const bool shown = of.domain == S::RadiometricDomain::DisplayReferred;
  h.light = shown ? 1.f : float(1 / (1.2 * std::exp2(double(f.source->view->exposure_ev100)))), h.cover = of.amount;  // prepare.cpp's
  h.side = float(std::sqrt(e.across[0] * e.across[0] + e.across[1] * e.across[1] + e.across[2] * e.across[2])) * h.scale[0];
  h.opening = 0, h.sharp = 1;
  const auto& call = call_of(c.frame, n);
  h.seed = call.of->seed, h.turns = !shown;

  std::byte* to = c.stream[0].data();
  std::memset(to, 0, c.stream[0].size());
  std::memcpy(to, &h, sizeof h);
  std::memset(to + sizeof h, 0xff, listed(a.list.size()));
  std::memcpy(to + sizeof h, a.list.data(), a.list.size() * sizeof(U));
  to += aligned(sizeof h + listed(a.list.size()));
  const auto& words = call.words_at(step);
  std::memcpy(to, words.data(), words.size() * sizeof(U)), to += words.size() * sizeof(U);
  const auto put = [&](Bytes handle) { std::memcpy(to, &handle, sizeof handle), to += sizeof handle; };
  std::size_t texture = 0, sampler = 0;
  if (const auto* fields = shaders_of(c.frame).package().shaders()[call.shader].row->fields())
    for (const S::ShaderField* field : *fields) {  // the textures are pushed, but for a grid's
      if (field->type() == S::ShaderFieldType::Sampler) put(call.samplers[sampler++]);
      else if (eval::grid_axes(field->type()))
        for (U k = 0; k < scene::kFieldTextures; ++k) put(shaders_of(c.frame).residents()->handle(U(call.images[texture++])));
      else if (!eval::holds_numbers(field->type())) ++texture;
    }
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += c.stream[0].size();
}

struct Impl {
  std::shared_ptr<const package::Package> package;
  std::vector<std::int64_t> pipeline;  // by the shader's place in the package, or -1
};

void record(RecordContext& c, const Impl& im) {
  if (c.template_index) return view3d::record_lie(c, area_of(c), c.pipelines.back());
  if (c.chunk.end <= c.chunk.begin) return;
  const auto& shaders = shaders_of(c.frame);
  const auto& call = call_of(c.frame, *c.nodes.front());
  const package::Shader& shader = shaders.package().shaders()[call.shader];
  const std::int64_t place = im.package->find(shader);
  if (place < 0 || im.pipeline[std::size_t(place)] < 0) throw std::logic_error("the shader \"" + shader.name + "\" is not among those its registry was made for");
  if (const auto* held = shaders.residents(); held && held->size() && held->pin(c).size() != held->size()) return;  // refused
  auto* e = c.open();
  if (!e) return;
  const Bytes listed_tiles = std::ranges::find(c.sizes.counts, "rows", &Count::name)->total * kPerRow;  // as sizes() had them: a frame may have thousands of parts
  const Bytes stream = e->address(c.uses[0][0]);
  const bool tiles = c.tmpl.cut->extent == kTiles;  // and else rows of them
  std::array<std::byte, gpu::kPushBytes> push{};
  const Push fixed{stream, e->address(c.uses[1][view3d::BodiesPlaces]), stream + aligned(sizeof(Head) + listed(listed_tiles)), U(c.chunk.begin) * (tiles ? 1 : kPerRow), 0};
  std::memcpy(push.data(), &fixed, sizeof fixed);
  std::size_t at = sizeof fixed, texture = 0, made = 0;
  const auto put = [&](Bytes handle) {
    if (at + sizeof handle > push.size()) throw std::logic_error("too many textures for what a shader draws in space");
    std::memcpy(push.data() + at, &handle, sizeof handle), at += sizeof handle;
  };
  if (const auto* fields = shader.row->fields())
    for (const S::ShaderField* field : *fields) {
      if (eval::grid_axes(field->type())) texture += scene::kFieldTextures;
      else if (field->type() != S::ShaderFieldType::Sampler && !eval::holds_numbers(field->type())) {
        const std::int64_t held = call.images[texture++];
        put(held >= 0 ? shaders.residents()->handle(U(held)) : e->handle(c.uses[2 + made++].at(0)));
      }
    }
  put(e->handle(c.uses[1][view3d::BodiesWhole]));
  const U many = U(c.chunk.end - c.chunk.begin);
  e->dispatch(c.pipelines[std::size_t(im.pipeline[std::size_t(place)])], push.data(), at, tiles ? many : kPerRow, tiles ? 1 : many);
  e->end();
}

}  // namespace

void add_space(Registry& r, std::shared_ptr<const package::Package> package) {
  if (!package || !r.kind(view3d::kSpace) || std::ranges::none_of(package->shaders(), [](const auto& s) { return s.point == S::ShaderPoint::AlongRay; })) return;
  Impl im{package, std::vector<std::int64_t>(package->shaders().size(), -1)};
  Implementation i;
  i.kind = view3d::kSpace, i.id = "space.rays", i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  std::vector<std::string> texels{pictures::kMapForm};
  for (int f = int(S::TexelFormat::MIN); f <= int(S::TexelFormat::MAX); ++f) texels.push_back(std::string(graph::package_texel_kind(S::TexelFormat(f))) + ".v1");
  i.forms = {view3d::kBodiesForm, "", {texels}};
  for (std::size_t k = 0; k < package->shaders().size(); ++k) {
    const package::Shader& s = package->shaders()[k];
    if (s.point != S::ShaderPoint::AlongRay) continue;
    im.pipeline[k] = std::int64_t(i.exec.pipelines.size());
    i.exec.modules.push_back(s.module);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{s.module, s.module->entries[0].name, "space." + s.name});
  }
  i.exec.pipelines.push_back(view3d::lie_pipeline());
  i.exec.modules.push_back(view3d::lie_pipeline().module);
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"space", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate walk{"what a shader draws in space", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(0), Read, cs}, {SlotRef::output(), Write, cs}}, {}, {}};
    for (std::size_t k = 0; k < nodes.front().inputs[0].size(); ++k) walk.uses.push_back({SlotRef::input(0, std::int32_t(k)), Read, cs});
    // A row of tiles whose rays all go their longest way outlasts what a Mac gives a dispatch.
    const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
    walk.cut = CutAxis{apple ? kTiles : "rows", 1, std::nullopt};
    walk.cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {{apple ? "tiles' operations" : "operations", package::operation_price(pc.device_class)}, {apple ? "tiles' reads" : "reads", package::read_price()}}};
    f.passes = {std::move(walk), view3d::lie_pass()};
    return f;
  };
  i.exec.sizes = sizes, i.exec.cpu = cpu;
  i.exec.record = [shared = std::make_shared<const Impl>(std::move(im))](RecordContext& c) { record(c, *shared); };
  i.exec.outputs = [](const SizeContext& c) {
    return std::vector<std::vector<Bytes>>{{0, area_of(c).bytes()}};
  };
  std::string error;
  bool added = r.add_implementation(std::move(i), &error);
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) added = added && r.prefer(view3d::kSpace, cls, {"space.rays"}, &error);
  if (!added) throw std::logic_error("add_space: " + error);
}

}  // namespace palladion::render::materials
