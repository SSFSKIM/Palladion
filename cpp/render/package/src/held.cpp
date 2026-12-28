#include "held.h"

#include <cstddef>
#include <stdexcept>

#include "palladion/eval/tables.h"
#include "palladion/graph/exec.h"
#include "palladion/graph/today.h"
#include "palladion/shaders/pld_fields_shaders.h"

namespace palladion::render::package {
namespace {

using namespace graph;
using U = std::uint32_t;

struct Push {
  float least[4], greatest[4];
  U count[2], kind, levels, from[2], none[2];  // the block is whole vectors
  std::uint64_t texels, sums, sums_out, held;
};
namespace push = shaders::push::held;
static_assert(sizeof(Push) == push::gHeld::size && sizeof(Push) <= gpu::kPushBytes);
static_assert(offsetof(Push, count) == push::gHeld::offset::count && offsetof(Push, kind) == push::gHeld::offset::kind && offsetof(Push, levels) == push::gHeld::offset::levels &&
              offsetof(Push, from) == push::gHeld::offset::from && offsetof(Push, texels) == push::gHeld::offset::texels && offsetof(Push, sums) == push::gHeld::offset::sums &&
              offsetof(Push, sums_out) == push::gHeld::offset::sumsOut && offsetof(Push, held) == push::gHeld::offset::held);

constexpr U kCoarse = 5, kTile = 32, kGroup = 8;  // held.slang's
constexpr char kReads[] = "reads";
enum Param : U { Least, Greatest, Kind, Width, Height };

U number(const NodeShape& s, const char* name) {
  const Value* v = s.param(name);
  return v ? v->u : 1;
}
eval::GridCopies copies(U width, U height) { return eval::GridCopies::of(eval::GridTexture::of({width, height, 1})); }
constexpr U coarse(U n) { return ((n - 1) >> kCoarse) + 1; }

Fragment plan(std::span<const NodeShape> shapes, const PlanContext& pc) {
  using enum gpu::Access;
  const U levels = copies(number(shapes[0], "width"), number(shapes[0], "height")).levels;
  const bool beyond = levels > kCoarse;
  Fragment f;
  if (beyond) {
    SlotTemplate t;
    t.role = "sums", t.kind = gpu::SlotKind::Texture, t.format = gpu::Format::RGBA32Float, t.usage = gpu::kTexStorage | gpu::kTexSampled;
    f.slots.push_back(std::move(t));
  }
  for (U k = 0; k < (levels ? 2u : 1u); ++k) {
    PassTemplate p;
    p.name = k ? "field copies" : "field";
    p.uses = {{SlotRef::input(0), Read, gpu::kStageCompute}, {SlotRef::output(), k ? ReadWrite : Write, gpu::kStageCompute}};
    if (beyond) p.uses.push_back({SlotRef::own(0), k ? Read : Write, gpu::kStageCompute});
    p.flags = gpu::kPassNoAddress;
    Cost c;  // guesses, above what an L4 takes of texels beside one another
    c.fixed = Cost::Fs::fs(5'000'000'000);
    c.counts = {{std::string(kReads) + (k ? ".copies" : ""), Cost::Fs::fs(pc.device_class == gpu::DeviceClass::AppleTile ? 40'000 : 20'000)}};
    p.cost = c;
    f.passes.push_back(std::move(p));
  }
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  const auto& p = c.nodes.front()->params;
  const U width = p[Width].u, height = p[Height].u;
  const std::uint64_t places = std::uint64_t(width) * height;
  s.slots.assign(c.fragment.slots.size(), 0);
  s.extents.assign(c.fragment.slots.size(), {coarse(width), coarse(height)});
  s.counts = {{kReads, 3 * places, 1}, {std::string(kReads) + ".copies", std::uint64_t(c.width) * c.height + places / 256, 1}};
  return s;
}

void record(RecordContext& c) {
  auto* e = c.open();
  if (!e) return;
  const Params& given = c.nodes.front()->params;
  Push p{};
  for (U k = 0; k < 4; ++k) p.least[k] = given[Least].f[k], p.greatest[k] = given[Greatest].f[k];
  const U width = p.count[0] = given[Width].u, height = p.count[1] = given[Height].u;
  p.kind = given[Kind].u, p.levels = copies(width, height).levels;
  const bool above = c.template_index == 1;
  p.texels = e->handle(c.uses[0][0]), p.held = e->handle(c.uses[1][0]);
  if (c.uses.size() > 2) (above ? p.sums : p.sums_out) = e->handle(c.uses[2][0]);
  if (above) {  // what is beside the numbers: nothing right of them, or below them, where the texture is just as wide or high
    if (width == c.width) p.from[1] = height;
    if (height == c.height) p.from[0] = width;
    e->dispatch(c.pipelines[1], &p, sizeof p, (c.width - p.from[0] + kGroup - 1) / kGroup, (c.height - p.from[1] + kGroup - 1) / kGroup);
  } else {
    e->dispatch(c.pipelines[0], &p, sizeof p, (width + kTile - 1) / kTile, (height + kTile - 1) / kTile);
  }
  e->end();
}

}  // namespace

void register_held(Registry& r, const std::vector<std::string>& forms) {
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("register_held: " + error);
  };
  for (std::size_t f = 0; f <= std::size_t(schema::TexelFormat::Float4); ++f) {
    NodeKind k;
    k.id = package_field_kind(schema::TexelFormat(f));
    k.stage = Stage::Data;
    PortDecl texels;
    texels.name = "texels";
    k.inputs = {texels};
    k.params = {{"least", ParamType::F32, 4}, {"greatest", ParamType::F32, 4}, {"kind", ParamType::U32}, {"width", ParamType::U32}, {"height", ParamType::U32}};
    k.params[Width].shape = k.params[Height].shape = true;
    k.output = [](const TypeArgs& a) {
      const eval::GridCopies all = copies(a.params[Width].u, a.params[Height].u);
      ProductType t;
      t.raster.grid = Grid::extent(all.width, all.height);
      return t;
    };
    k.reuse = Reuse::Shared;
    require(r.add_kind(k, &error));

    Implementation i;
    i.kind = i.id = i.group = k.id;
    i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    i.forms = {forms.at(f), "", {{forms.at(f)}}};
    const auto module = shaders::held();
    i.exec.modules = {module};
    i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csHeld", k.id}, gpu::ComputePipelineDesc{module, "csCopies", k.id + ".copies"}};
    i.exec.plan = plan;
    i.exec.sizes = sizes;
    i.exec.record = record;
    require(r.add_implementation(i, &error));
    for (const gpu::DeviceClass cls : i.classes) require(r.prefer(k.id, cls, {k.id}, &error));
  }
}

}  // namespace palladion::render::package
