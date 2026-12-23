#include "palladion/render/loop/mix.h"

#include <cstddef>
#include <numeric>
#include <stdexcept>
#include <string>

#include "palladion/graph/today.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_loop_mix_shaders.h"

namespace palladion::render::loop {
namespace {

using namespace graph;
using U = std::uint32_t;
namespace push = shaders::push::mix;

static_assert(sizeof(abi::Mix) == push::gMix::size && sizeof(abi::Mix) <= gpu::kPushBytes);
static_assert(offsetof(abi::Mix, width) == push::gMix::offset::width);
static_assert(offsetof(abi::Mix, row0) == push::gMix::offset::row0);
static_assert(offsetof(abi::Mix, rows) == push::gMix::offset::rows);
static_assert(offsetof(abi::Mix, reads) == push::gMix::offset::reads);
static_assert(offsetof(abi::Mix, first) == push::gMix::offset::first);
static_assert(offsetof(abi::Mix, second) == push::gMix::offset::second);
static_assert(offsetof(abi::Mix, picture) == push::gMix::offset::picture);

enum Param : U { Weight, Of, Colour };
enum Use : U { First, Second, Picture };

Fragment plan(std::span<const NodeShape>, const PlanContext& pc) {
  PassTemplate p;
  p.name = "mix";
  for (U port : {0u, 1u}) p.uses.push_back({SlotRef::input(port), gpu::Access::Read, gpu::kStageCompute});
  p.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
  p.cost = mix_cost(pc.device_class);
  p.cut = CutAxis{kRowsAxis, 1, std::nullopt};
  Fragment f;
  f.passes.push_back(std::move(p));
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  if (!c.width || !c.height) s.error = "a mix of empty pictures";
  else s.counts = {{kRowsAxis, c.height, 1}, {kPixelsCount, std::uint64_t(c.width) * c.height, c.width}};
  return s;
}

void record(RecordContext& c) {
  auto* e = c.open();
  if (!e) return;
  const U rows = U(c.chunk.end - c.chunk.begin);
  if (rows) {
    const Params& given = c.nodes.front()->params;
    abi::Mix p{};
    for (U k = 0; k < 3; ++k) p.colour[k] = given[Colour].f[k];
    p.colour[3] = float(double(given[Weight].u) / given[Of].u);
    p.width = c.width, p.height = c.height, p.row0 = U(c.chunk.begin), p.rows = rows;
    if (!c.uses[First].empty()) p.reads |= 1, p.first = e->handle(c.uses[First][0]);
    if (!c.uses[Second].empty()) p.reads |= 2, p.second = e->handle(c.uses[Second][0]);
    p.picture = e->handle(c.uses[Picture][0]);
    const auto groups = [](U n, U size) { return (n + size - 1) / size; };
    e->dispatch(c.pipelines[0], &p, sizeof p, groups(c.width, abi::kMixGroup[0]), groups(rows, abi::kMixGroup[1]));
  }
  e->end();
}

}  // namespace

Params mix_params(U weight, U of, const std::array<float, 3>& colour) {
  if (!weight || weight > of) throw std::invalid_argument("a mix weighs its second picture by more than 0 and at most 1");
  const U by = std::gcd(weight, of);
  return {Value::u32(weight / by), Value::u32(of / by), Value::f32s(colour)};
}

Cost mix_cost(gpu::DeviceClass c) {
  // Provisional: each pow and each of its 48 bytes a texel at the rates that outputs.cpp and the composite declare.
  const bool apple = c == gpu::DeviceClass::AppleTile;
  Cost cost;
  cost.fixed = Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull);
  cost.counts = {{kPixelsCount, Cost::Fs::fs(apple ? 900'000 : 500'000)}};
  cost.dispatches = 1;
  cost.provenance = Cost::Provenance::Provisional;
  return cost;
}

void register_mix(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("register_mix: " + error);
  };
  const NodeKind* output = r.kind(output_kind_id(OutputKind::Rgba8));
  if (!output) throw std::logic_error("register_mix: after register_today_kinds");
  regions::add_package_picture(r);
  NodeKind k;
  k.id = kMix;
  k.stage = Stage::Frame;
  PortDecl picture = output->inputs.front();  // what an output kind reads
  picture.optional = picture.other_contexts = true;
  for (const char* name : {"first", "second"}) picture.name = name, k.inputs.push_back(picture);
  k.params = {{"weight", ParamType::U32}, {"of", ParamType::U32}, {"colour", ParamType::F32, 3}};
  k.output = r.kind("engine.composite")->output;
  require(r.add_kind(std::move(k), &error));

  Implementation i;
  i.kind = kMix;
  i.id = kMixImplementation;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  const std::vector<std::string> read{regions::kPicture, regions::kPackagePicture};  // the latter after an author's shader
  i.forms = {regions::kPicture, "", {read, read}};
  const auto module = shaders::mix();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csMix", i.id}};
  i.exec.plan = plan;
  i.exec.sizes = sizes;
  i.exec.record = record;
  require(r.add_implementation(i, &error));
  for (auto cls : i.classes) require(r.prefer(i.kind, cls, {i.id}, &error));
}

}  // namespace palladion::render::loop
