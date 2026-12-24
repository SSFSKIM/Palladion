// engine.mix (loop/mix.h) on a GPU: its picture, every float of it, against the reference's in binary64, for two pictures
// and for one and a colour, with values above white and below 0; and every output kind's bytes, 8 bits and 10, equal to
// what the kinds' own reference makes of that picture. Whole and cut into chunks.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

#include "output_planes.h"
#include "output_reference.h"
#include "output_world.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/render/loop/mix.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/shaders/pld_loop_check_shaders.h"

namespace palladion::render::loop {
namespace {

using namespace graph;
using namespace test;
namespace tk = gpu::testkit;
using U = std::uint32_t;

constexpr char kFloatsForm[] = "loop.check.floats", kWrongForm[] = "check.fused.mix";
using Pictures = std::array<reference::Picture, 2>;  // a context's data: a composite draws the one its look names

struct TexelsPush {
  std::uint64_t texels;
  U width, height, pad0, pad1;
  std::uint64_t picture;
};
static_assert(sizeof(TexelsPush) == check::push::check::gPicture::size && sizeof(TexelsPush) == check::push::check::gKeep::size);

// One pass of `entry` between texels in a buffer (use 0) and a picture (use 1).
Implementation texels_pass(const char* kind, const char* id, const char* entry, PortForms forms, std::vector<UseTemplate> uses, bool cpu) {
  Implementation i;
  i.kind = kind, i.id = id, i.forms = std::move(forms);
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  const auto m = check::check();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, entry, i.id}};
  i.exec.plan = [uses, cpu](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    f.cpu = cpu;
    if (cpu) f.slots = {{"texels", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p;
    p.name = "texels", p.uses = uses, p.cost = fixture_cost(pc);
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const TexelsPush p{e->address(c.uses[0][0]), c.width, c.height, 0, 0, e->handle(c.uses[1][0])};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  };
  return i;
}

// `floats`: engine.out.rgba8 gives the picture back as it is.
std::shared_ptr<const RegistrySnapshot> registry(bool floats) {
  using enum gpu::Access;
  Registry r;
  std::string why;
  const auto add = [&](Registry& to, const Implementation& i) {
    ASSERT_TRUE(to.add_implementation(i, &why)) << why;
    for (auto cls : i.classes) ASSERT_TRUE(to.prefer(i.kind, cls, {i.id}, &why)) << why;
  };
  test::world(r, [&](Registry& to) {
    Implementation i = texels_pass("engine.composite", "check.pictures", "csPicture", {regions::kPicture, "", {}},
                                   {{SlotRef::own(0), Read, gpu::kStageCompute}, {SlotRef::output(), Write, gpu::kStageCompute}}, true);
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {std::uint64_t(c.width) * c.height * 16};
      return s;
    };
    i.exec.cpu = [](const CpuContext& c) {
      const auto& p = (*static_cast<const Pictures*>(c.frame))[c.nodes[0]->params[2].u];
      std::memcpy(c.stream[0].data(), p.rgba.data(), p.rgba.size() * sizeof(float));
    };
    add(to, i);
  }, [&](Registry& to) {
    register_output_forms(to);
    register_readback_forms(to);
    Component texels;
    texels.name = "texels", texels.kind = gpu::SlotKind::Bytes, texels.record_bytes = 16, texels.memory = gpu::Memory::Readback;
    ASSERT_TRUE(to.add_form({kFloatsForm, {texels}, "", false}, &why)) << why;
    Implementation keep = texels_pass("engine.out.rgba8", "check.out.floats", "csKeepPicture", {kFloatsForm, "", {{regions::kPicture}}},
                                      {{SlotRef::output(), Write, gpu::kStageCompute}, {SlotRef::input(0), Read, gpu::kStageCompute}}, false);
    keep.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{std::uint64_t(c.width) * c.height * 16}, {}}; };
    add(to, floats ? keep : output_implementation_of(OutputKind::Rgba8));
    add(to, output_implementation_of(OutputKind::Nv12));
    add(to, planes_check());
    add(to, planes_check(OutputKind::Surface10));
  });
  register_mix(r);
  // A form that would draw the composite's picture in the mix's place, with the data of the mix's context. The plan never
  // takes one through a port that reads whole pictures.
  graph::FusedForm wrong;
  wrong.id = kWrongForm;
  wrong.chain = {{"engine.composite", "check.pictures", 0}, {kMix, kMixImplementation, 1}};
  wrong.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  wrong.exec = r.implementation("engine.composite", "check.pictures")->exec;
  EXPECT_TRUE(r.add_fused(std::move(wrong), &why)) << why;
  return r.freeze();
}

struct Asked {
  bool first, second;
  U weight, of;
  std::array<float, 3> colour;
  bool unfused = false;
};
constexpr Asked kAsked[] = {{true, true, 1, 2, {}},   {true, true, 1, 16, {}},            {true, true, 15, 16, {}},
                            {true, false, 1, 3, {}},  {true, false, 2, 3, {1, .5f, .1f}}, {false, true, 1, 4, {}},
                            {false, true, 1, 1, {}},  {false, false, 1, 1, {.2f, .4f, .9f}}};

using Bytes = std::map<std::string, std::vector<std::uint8_t>>;  // by output kind

void draw(gpu::Device& dev, const std::shared_ptr<const RegistrySnapshot>& reg, const std::shared_ptr<const Pipelines>& pipelines,
          const std::array<Pictures, 2>& contexts, const Asked& asked, const std::set<OutputKind>& kinds, std::uint64_t dispatch_ns, U& chunks, Bytes& out) {
  schema::PresetT p = builtin_preset("preview", *reg).value();
  p.settings->output_width = contexts[0][0].width, p.settings->output_height = contexts[0][0].height;
  const auto tune = [&](const char* name, std::uint64_t value) {
    std::erase_if(p.tuning->entries, [&](const auto& e) { return e->name == name; });
    auto t = std::make_unique<schema::TuningEntryT>();
    t->name = name, t->value = value;
    p.tuning->entries.push_back(std::move(t));
  };
  if (dispatch_ns) tune("dispatch_ns", dispatch_ns);
  tune("unfused", asked.unfused);
  std::string why;
  const auto preset = resolve_preset(p, *reg, dev.deviceClass(), dev.facts(), &why);
  ASSERT_TRUE(preset) << why;
  GraphBuilder b(*reg);
  const auto picture = [&](U which) {
    return Input::of(b.add("engine.composite", {Value::f32s(std::array<float, 3>{}), Value::f32s(std::array<float, 2>{16, 9}), Value::u32(which)}, {{}, {}}, {}, 0, which));
  };
  const Input first = asked.first ? picture(0) : Input::absent(), second = asked.second ? picture(1) : Input::absent();
  const NodeRef mix = b.add(kMix, mix_params(asked.weight, asked.of, asked.colour), {{first}, {second}});
  b.picture(mix);
  add_roots(b, mix, {kinds, false, false});
  const BuildResult built = b.build();
  ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
  const Canonical canon = canonical(*built.graph);
  const Lowered lowered = lower(canon.shape, *preset, *reg);
  ASSERT_TRUE(lowered.plan) << lowered.error;
  EXPECT_FALSE(std::ranges::any_of(lowered.plan->chains, [](const PlanChain& c) { return c.id == kWrongForm; }));
  LocalResolver resolver(dev, dev.derivedBudget());
  resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  InstanceContext ctx;
  ctx.graph = &*built.graph, ctx.canonical = &canon, ctx.plan = lowered.plan.get(), ctx.registry = reg, ctx.preset = &*preset;
  ctx.resolver = &resolver, ctx.device = &dev, ctx.frame = &contexts[0], ctx.contexts = {{.frame = &contexts[1]}}, ctx.pipelines = pipelines;
  const Instantiated inst = instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  ASSERT_EQ(inst.instance->units.size(), 1u);
  const Unit& unit = inst.instance->units[0];
  chunks = U(std::ranges::count_if(unit.passes, [&](const PassSite& s) {
    return s.kind == PassSite::Kind::Work && inst.instance->works[s.work].implementation == kMixImplementation;
  }));
  auto a = dev.admit(dev.frameBudget(), unit.reservation);
  ASSERT_TRUE(a.frame) << a.what;
  ASSERT_TRUE(prepare(*inst.instance, 0, *a.frame, ctx, &why)) << why;
  auto rec = dev.record(a.frame, unit.graph, unit.bindings, unit.labels);
  ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
  ASSERT_TRUE(record(*inst.instance, 0, *rec, dev, ctx, &why)) << why;
  rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
    for (U i = 0; i < unit.slots.size(); ++i) {
      if (unit.graph.slots[i].memory != gpu::Memory::Readback || unit.slots[i].role != SlotSite::Role::Product) continue;
      const auto bytes = raw->readback(i);
      auto& to = out[lowered.plan->nodes[unit.slots[i].node].shape.kind];
      if (!bytes.empty()) to.resize(bytes.size()), std::memcpy(to.data(), bytes.data(), bytes.size());
    }
  });
  std::vector<gpu::SegmentRef> segments;
  for (U s = 0; s < unit.graph.segments.size(); ++s) segments.push_back({rec, s});
  const auto serial = dev.submit(segments);
  ASSERT_NE(serial, 0u) << rec->refusal();
  dev.wait(serial);
  a.frame->release();
}

// Channels from -0.5 to 8, half of them near the ends of the curve's parts and of what a screen shows.
reference::Picture values(U width, U height, std::uint64_t seed) {
  constexpr float kSpecial[] = {0, 1, .0031308f, .003f, .0032f, -.0031308f, -.01f, -.5f, 1.0001f, .9999f, 2, 4, 100, 1e-6f, .5f, .18f};
  reference::Picture p{width, height, std::vector<float>(std::size_t(width) * height * 4, 1.0f)};
  std::uint64_t s = 0x9E3779B97F4A7C15ull * (seed + 1);
  for (std::size_t i = 0; i < p.rgba.size(); ++i) {
    if (i % 4 == 3) continue;
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    p.rgba[i] = s >> 63 ? kSpecial[s >> 40 & 15] : float(double(s >> 40 & 0x7fffff) / double(1 << 23) * 8.5 - .5);
  }
  return p;
}

TEST(MixGpu, ThePictureIsTheReferencesAndTheOutputsAreThePictures) {
  PLD_GPU_OPEN(dev, tk::options());
  std::printf("[outputs] device %s\n", tk::validationTag(*dev).c_str());
  if (tk::options().validation) EXPECT_TRUE(dev->validationState().api);
  std::string why;
  const auto as_floats = registry(true), as_bytes = registry(false);
  const auto floats = Pipelines::warm(*as_floats, *dev, nullptr, &why), bytes = Pipelines::warm(*as_bytes, *dev, nullptr, &why);
  ASSERT_TRUE(floats && bytes) << why;
  const std::set<OutputKind> kinds{OutputKind::Rgba8, OutputKind::Nv12, OutputKind::Surface, OutputKind::Surface10};
  double worst = 0;  // in encoded values, by the value's size where it is above 1
  std::uint64_t seed = 0;
  for (const auto& [width, height] : {std::pair{64u, 48u}, {1367u, 13u}, {65u, 33u}, {1u, 1u}})
    for (const std::uint64_t ns : {0, 9'000})
      for (const Asked& asked : kAsked) {
        SCOPED_TRACE(std::to_string(width) + "x" + std::to_string(height) + ", dispatch_ns " + std::to_string(ns) + ", " +
                     std::to_string(asked.weight) + "/" + std::to_string(asked.of) + (asked.first ? " first" : "") + (asked.second ? " second" : ""));
        // The first picture is the frame's own context's and the second the other's; each has what the other would take
        // for its own.
        const Pictures pictures{values(width, height, seed), values(width, height, seed + 1)};
        const std::array<Pictures, 2> contexts{Pictures{pictures[0], values(width, height, seed + 2)},
                                               Pictures{values(width, height, seed + 3), pictures[1]}};
        seed += 4;
        const reference::Picture want = reference::mix(asked.first ? &pictures[0] : nullptr, asked.second ? &pictures[1] : nullptr, width, height,
                                                       asked.colour.data(), asked.weight, asked.of);
        U chunks = 0;
        Bytes kept, coded;
        ASSERT_NO_FATAL_FAILURE(draw(*dev, as_floats, floats, contexts, asked, {OutputKind::Rgba8}, ns, chunks, kept));
        if (ns && height == 13) EXPECT_GT(chunks, 1u);
        if (asked.first && asked.second) {
          Asked alone = asked;
          alone.unfused = true;
          Bytes other;
          ASSERT_NO_FATAL_FAILURE(draw(*dev, as_floats, floats, contexts, alone, {OutputKind::Rgba8}, ns, chunks, other));
          EXPECT_EQ(other, kept);
        }
        reference::Picture got{width, height, std::vector<float>(want.rgba.size())};
        ASSERT_EQ(kept["engine.out.rgba8"].size(), got.rgba.size() * sizeof(float));
        std::memcpy(got.rgba.data(), kept["engine.out.rgba8"].data(), kept["engine.out.rgba8"].size());
        double off = 0;
        for (std::size_t i = 0; i < got.rgba.size(); ++i) {
          const double e = reference::extended_srgb(want.rgba[i]);
          const double d = std::abs(reference::extended_srgb(got.rgba[i]) - e) / std::max(1., std::abs(e));
          off = d <= off ? off : d;  // a NaN stays
        }
        EXPECT_LE(off, .25 / 65535) << "a quarter of a 16-bit step";
        worst = std::max(worst, off);

        ASSERT_NO_FATAL_FAILURE(draw(*dev, as_bytes, bytes, contexts, asked, kinds, ns, chunks, coded));
        EXPECT_EQ(coded["engine.out.rgba8"], reference::rgba8(got));
        EXPECT_EQ(coded["engine.out.nv12"], reference::nv12(got));
        const reference::Planes planes = planes_of(coded["engine.out.surface"], width, height), planes_want = reference::planes(got);
        EXPECT_EQ(planes.luma, planes_want.luma);
        EXPECT_EQ(planes.chroma, planes_want.chroma);
        EXPECT_EQ(samples_of(coded["engine.out.surface10"]), reference::p010(got, reference::SumOrder::Rows));
      }
  std::printf("[outputs] engine.mix is at most %.3g from the reference in encoded values\n", worst);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::loop
