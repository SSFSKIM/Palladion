#include "palladion/render/view3d/sent_grid.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/view.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;

constexpr U kSide = 4;  // sent_grid.slang's: knots of a group
// Its SentPlaces, then its two lists.
struct Head {
  float finer[4], first[4], knots[4];
};
struct Push {
  Bytes places = 0, at = 0, light = 0;
  U count = 0, below = 0;
  Bytes grid = 0;
};
static_assert(sizeof(Push) == shaders::push::sent_grid::g::size);

const SentPlaces& places_of(const void* frame, const Node& n) {
  const auto& view = regions::FrameContext::from(frame).producers.view;
  if (!view) throw std::invalid_argument("engine.sent_grid: the frame context holds no view");
  const auto& all = view->view3d.sent;
  const auto it = std::ranges::find(all, n.params[0].hash, &SentPlaces::hash);
  if (it == all.end()) throw std::invalid_argument("engine.sent_grid: the frame's scene has no such places");
  return *it;
}
Bytes bytes_of(const SentPlaces& s) { return sizeof(Head) + s.at.size() * sizeof s.at[0] + s.light.size() * sizeof s.light[0]; }

}  // namespace

NodeRef add_sent_grid(GraphBuilder& b, const scene::Scene3& s, U light) {
  const SentPlaces of = SentPlaces::of(s, light);
  return b.add(kSentGrid, {Value::of(of.hash), Value::u32(of.apart)}, {});
}

void register_sent_grid(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_sent_grid: " + error); };
  Component sums;
  sums.name = "sums", sums.format = gpu::Format::RGBA16Float, sums.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  require(r.add_form({.id = kSentGridForm, .components = {sums}, .rounding = ""}, &error));
  NodeKind k;
  k.id = kSentGrid;
  k.stage = Stage::Data, k.reuse = Reuse::Shared;
  ParamDecl places;
  places.name = "places", places.type = ParamType::Hash;
  ParamDecl apart;
  apart.name = "apart", apart.type = ParamType::U32, apart.shape = true;
  k.params = {places, apart};
  k.output = [](const TypeArgs& a) {
    ProductType out{Domain::Data, Structure::PerPixel, graph::Coverage::None, {}};
    out.raster.grid = Grid::extent(kSentSide, a.params[1].u ? 2 * kSentSide : kSentSide);
    return out;
  };
  require(r.add_kind(std::move(k), &error));

  Implementation i;
  i.kind = kSentGrid, i.id = "sent_grid";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kSentGridForm, "", {}};
  const auto module = shaders::sent_grid();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csSentGrid", i.id}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"places", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p{"sent light", gpu::PassKind::Compute, 0, Axis::None,
                   {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}}, {}, {}};
    p.cost = Cost{Cost::Fs::fs(8'000'000'000), {}, {{"sent.pairs", Cost::Fs::fs(12'000)}}};  // provisional: a knot and a place; an L4 takes .18 ms for 64 places and 2.75 for 1,024
    p.cut = CutAxis{"sent.layers", 1, std::nullopt};
    f.passes = {std::move(p)};
    return f;
  };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes z;
    const SentPlaces& s = places_of(c.frame, *c.nodes[0]);
    const std::size_t places = s.at.size();
    const U grids = s.apart ? 2 : 1;
    constexpr Bytes flat = Bytes(kSentKnots) * kSentKnots;
    z.slots = {bytes_of(s)};
    z.counts = {{"sent.layers", grids * kSentKnots / kSide, 1}, {"sent.pairs", flat * kSentKnots * grids * places, flat * kSide * places}};
    return z;
  };
  i.exec.cpu = [](const CpuContext& c) {
    const SentPlaces& s = places_of(c.frame, *c.nodes[0]);
    Head head{};
    std::ranges::copy(s.finer, head.finer), std::ranges::copy(s.first, head.first), std::ranges::copy(s.knots, head.knots);
    std::byte* to = c.stream[0].data();
    std::memcpy(to, &head, sizeof head), to += sizeof head;
    std::memcpy(to, s.at.data(), s.at.size() * sizeof s.at[0]), to += s.at.size() * sizeof s.at[0];
    std::memcpy(to, s.light.data(), s.light.size() * sizeof s.light[0]);
  };
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const std::size_t count = places_of(c.frame, *c.nodes[0]).at.size();
    const Bytes from = e->address(c.uses[0][0]);
    const Push p{from, from + sizeof(Head), from + sizeof(Head) + count * sizeof(std::array<float, 4>), U(count), U(c.chunk.begin), e->handle(c.uses[1][0])};
    e->dispatch(c.pipelines[0], &p, sizeof p, kSentKnots / kSide, kSentKnots / kSide, U(c.chunk.end - c.chunk.begin));
    e->end();
  };
  require(r.add_implementation(i, &error));
  for (const auto cls : i.classes) require(r.prefer(kSentGrid, cls, {i.id}, &error));
}

}  // namespace palladion::render::view3d
