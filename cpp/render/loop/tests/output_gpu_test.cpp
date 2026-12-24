// The output kinds' bytes on a GPU (C12 N4, the frame loop plan, S16; the coordinator's gate of 2026-12-22): each kind's
// output equals the independent CPU reference's (output_reference.h) exactly, byte for byte, on closed-form pictures
// written from stream data: random channels in and past [0, 1], every sRGB threshold and its two binary32 neighbours,
// zeros of both signs, the infinities, NaN and a denormal. At the fixture extents (1366 wide, an odd width and height
// padded, a 2x2 frame whose NV12 ends in a padded word, short last chunks), whole and cut into chunks. engine.out.surface
// is run through its production record callback into frame-local planes (a two-plane surface on a real device is M4's,
// with the hardware sinks), which a fixture kernel reads back. Zero counted errors.
//
// engine.out.surface10 the same for the outputs beside sRGB, from both of its forms.
//
// Reported, not gated: how many of engine.out.rgba8's codes differ from the present writeFinal's (its pow, unpinned) on
// the binary32 neighbourhoods of every threshold, where alone the two can differ.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>

#include "output_planes.h"
#include "output_reference.h"
#include "output_world.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"
#include "palladion/scene/description.h"
#include "palladion/shaders/pld_loop_check_shaders.h"
#include "palladion/shaders/pld_loop_present_shaders.h"

namespace palladion::render::loop {
namespace {

using namespace graph;
using namespace test;
namespace tk = gpu::testkit;
using U = std::uint32_t;
using A = std::uint64_t;

// The picture, from the test's stream data. The kinds of the outputs beside sRGB read the frame's composite data.
struct Shown : regions::CompositeFrame {
  Shown(const scene::FrameDescription& d, const schema::PresetSettingsT& s, const reference::Picture& p) : CompositeFrame(d, s), picture(&p) {}
  const reference::Picture* picture;
};
struct PicturePush {
  A pixels;
  U width, height, pad0, pad1;
  A picture;
};
static_assert(sizeof(PicturePush) == check::push::check::gPicture::size);
void picture_fixture(Registry& r) {
  Implementation i;
  i.kind = "engine.composite";
  i.id = "check.picture";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {regions::kPicture, "", {}};
  auto m = check::check();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, "csPicture", i.id}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"pixels", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p;
    p.name = "picture";
    p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCompute},
              {SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    p.cost = fixture_cost(pc);
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {A(c.width) * c.height * 16};
    return s;
  };
  i.exec.cpu = [](const CpuContext& c) {
    const auto& p = *static_cast<const Shown*>(static_cast<const regions::CompositeFrame*>(c.frame))->picture;
    std::memcpy(c.stream[0].data(), p.rgba.data(), p.rgba.size() * sizeof(float));
  };
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const PicturePush p{e->address(c.uses[0][0]), c.width, c.height, 0, 0, e->handle(c.uses[1][0])};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  };
  std::string error;
  ASSERT_TRUE(r.add_implementation(i, &error)) << error;
  for (auto cls : i.classes) ASSERT_TRUE(r.prefer(i.kind, cls, {i.id}, &error)) << error;
}

// The present writeFinal (present.slang), as an implementation of engine.out.rgba8 with the production one's cut.
Implementation present_rgba8() {
  Implementation i = output_implementation_of(OutputKind::Rgba8);
  i.id = "check.out.rgba8.present";
  auto m = present::present();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, "csWriteFinal", i.id}};
  // present.slang has only the 8x8 kernel, including on Vulkan.
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const abi::Rgba8 p{e->address(c.uses[1][0]), c.width, c.height, U(c.chunk.begin), U(c.chunk.end - c.chunk.begin),
                       e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (p.rows + 7) / 8);
    e->end();
  };
  return i;
}

enum class World { Production, Present, Linear, Wide, WideLinear };

std::shared_ptr<const RegistrySnapshot> registry(World which) {
  Registry r;
  test::world(r, picture_fixture, [which](Registry& r) {
    register_output_forms(r);
    register_readback_forms(r);
    std::string error;
    for (Implementation i : {which == World::Present ? present_rgba8() : output_implementation_of(OutputKind::Rgba8),
                             output_implementation_of(OutputKind::Nv12),
                             which == World::Linear ? linear_check() : planes_check()}) {
      ASSERT_TRUE(r.add_implementation(i, &error)) << error;
      for (auto cls : i.classes) ASSERT_TRUE(r.prefer(i.kind, cls, {i.id}, &error)) << error;
    }
    const bool wide = which == World::Wide || which == World::WideLinear;
    const Implementation ten = which == World::Linear || which == World::WideLinear ? linear_check(OutputKind::Surface10, wide)
                                                                                    : planes_check(OutputKind::Surface10, wide);
    ASSERT_TRUE(r.add_implementation(ten, &error)) << error;
    for (auto cls : ten.classes) ASSERT_TRUE(r.prefer(ten.kind, cls, {ten.id}, &error)) << error;
  });
  return r.freeze();
}

// ---- The pictures -------------------------------------------------------------------------------------------------

float as_float(U b) { return std::bit_cast<float>(b); }

// Every threshold of the reference's code and its two neighbours (found by the reference itself).
std::vector<float> threshold_values() {
  std::vector<float> v;
  for (U k = 1; k <= 255; ++k) {
    U lo = 0, hi = 0x3F800000u;
    while (lo < hi) {
      const U mid = lo + (hi - lo) / 2;
      if (reference::srgb_code(as_float(mid)) >= k) hi = mid;
      else lo = mid + 1;
    }
    for (U b : {lo - 1, lo, lo + 1}) v.push_back(as_float(b));
  }
  return v;
}

// `wide`: half of its other channels of any size a curve may tell apart, and past a display's peak.
reference::Picture picture(U width, U height, U seed, bool wide = false) {
  static const std::vector<float> thresholds = threshold_values();
  const float inf = std::numeric_limits<float>::infinity();
  std::vector<float> special = {0.0f, -0.0f, 1.0f, 2.0f, -0.5f, inf, -inf, std::numeric_limits<float>::quiet_NaN(),
                                std::numeric_limits<float>::denorm_min(), 0.0031308f, 0.5f};
  special.insert(special.end(), thresholds.begin(), thresholds.end());
  reference::Picture p;
  p.width = width;
  p.height = height;
  p.rgba.resize(std::size_t(width) * height * 4);
  std::uint64_t s = 0x9E3779B97F4A7C15ull * (seed + 1);
  std::size_t next = seed % special.size();
  for (std::size_t i = 0; i < p.rgba.size(); ++i) {
    if (i % 4 == 3) {
      p.rgba[i] = 1.0f;
      continue;
    }
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    // Half the channels special values in turn, half uniform in [-0.25, 1.25).
    if ((s >> 63) && next < special.size()) p.rgba[i] = special[next++];
    else p.rgba[i] = float(double(s >> 40) / double(1ull << 24) * 1.5 - 0.25);
    if (wide && (s >> 62 & 1)) p.rgba[i] = std::ldexp(p.rgba[i], int(s >> 32 & 63) % 42 - 37);
  }
  return p;
}

// ---- A frame on the device ----------------------------------------------------------------------------------------

struct Captured {
  std::map<std::string, std::vector<std::uint8_t>> bytes;  // per output kind
  std::map<std::string, std::vector<std::uint8_t>> cells;  // of each linear plane
  U chunks = 0, chunks10 = 0;                              // the output kinds' sites, and those of 10 bits
};

void run(gpu::Device& dev, const std::shared_ptr<const RegistrySnapshot>& reg, const std::shared_ptr<const Pipelines>& pl,
         const reference::Picture& pic, std::uint64_t dispatch_ns, Captured& out, const char* output = "sRGB") {
  auto p = builtin_preset("preview", *reg);
  ASSERT_TRUE(p);
  p->settings->output_width = pic.width;
  p->settings->output_height = pic.height;
  p->settings->output_transform = output;
  if (dispatch_ns) {
    std::erase_if(p->tuning->entries, [](const auto& e) { return e->name == "dispatch_ns"; });
    auto t = std::make_unique<schema::TuningEntryT>();
    t->name = "dispatch_ns";
    t->value = dispatch_ns;
    p->tuning->entries.push_back(std::move(t));
  }
  std::string why;
  const auto preset = resolve_preset(*p, *reg, dev.deviceClass(), dev.facts(), &why);
  ASSERT_TRUE(preset) << why;
  const std::set<OutputKind> kinds{OutputKind::Rgba8, OutputKind::Nv12, OutputKind::Surface, OutputKind::Surface10};
  const BuildResult built = test::picture_graph(*reg, kinds, pic.width, pic.height);
  ASSERT_TRUE(built.graph) << built.errors.at(0).message;
  const Canonical canon = canonical(*built.graph);
  const Lowered lowered = lower(canon.shape, *preset, *reg);
  ASSERT_TRUE(lowered.plan) << lowered.error;
  LocalResolver resolver(dev, dev.derivedBudget());
  resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  InstanceContext ctx;
  ctx.graph = &*built.graph;
  ctx.canonical = &canon;
  ctx.plan = lowered.plan.get();
  ctx.registry = reg;
  ctx.preset = &*preset;
  ctx.resolver = &resolver;
  ctx.pipelines = pl;
  ctx.device = &dev;
  const Shown shown(*scene::DescriptionBuilder{}.finish(), *p->settings, pic);
  ctx.frame = static_cast<const regions::CompositeFrame*>(&shown);
  const Instantiated inst = instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  for (U u = 0; u < inst.instance->units.size(); ++u) {
    const Unit& unit = inst.instance->units[u];
    for (const PassSite& s : unit.passes)
      if (s.kind == PassSite::Kind::Work &&
          inst.instance->works[s.work].implementation.rfind("check.picture", 0) != 0 &&
          inst.instance->works[s.work].fragment->passes[s.tmpl].cut)
        ++out.chunks, out.chunks10 += inst.instance->works[s.work].implementation.contains("surface10");
    auto a = dev.admit(dev.frameBudget(), unit.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    ASSERT_TRUE(prepare(*inst.instance, u, *a.frame, ctx, &why)) << why;
    auto rec = dev.record(a.frame, unit.graph, unit.bindings, unit.labels);
    ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
    ASSERT_TRUE(record(*inst.instance, u, *rec, dev, ctx, &why)) << why;
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
      for (U i = 0; i < unit.slots.size(); ++i) {
        if (unit.graph.slots[i].memory != gpu::Memory::Readback) continue;
        const auto bytes = raw->readback(i);
        if (bytes.empty()) continue;
        const std::string& kind = lowered.plan->nodes[unit.slots[i].node].shape.kind;
        auto& to = (unit.slots[i].role == SlotSite::Role::Product ? out.bytes : out.cells)[kind];
        to.resize(bytes.size());
        std::memcpy(to.data(), bytes.data(), bytes.size());
      }
    });
    std::vector<gpu::SegmentRef> segs;
    for (U s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
    const auto serial = dev.submit(segs);
    ASSERT_NE(serial, 0u) << rec->refusal();
    dev.wait(serial);
    a.frame->release();
  }
}

// The first difference of two planes, or empty.
template <class T>
std::string first_difference(const std::vector<T>& got, const std::vector<T>& want) {
  if (got.size() != want.size()) return "sizes " + std::to_string(got.size()) + " and " + std::to_string(want.size());
  std::size_t n = 0, first = 0;
  for (std::size_t i = 0; i < got.size(); ++i)
    if (got[i] != want[i] && !n++) first = i;
  if (!n) return {};
  return std::to_string(n) + " values differ, the first at " + std::to_string(first) + ": " + std::to_string(got[first]) +
         " for " + std::to_string(want[first]);
}

struct Extents {
  U width, height;
};
constexpr Extents kExtents[] = {{64, 48}, {1366, 35}, {1367, 37}, {1368, 11}, {65, 33},
                                {1, 1}, {2, 2}, {130, 7}, {17, 9}};

// Says in the log whether the device validated, and holds it to what the run asked for (check_outputs.sh reads the line).
void expectValidated(const gpu::Device& d) {
  std::printf("[outputs] device %s\n", tk::validationTag(d).c_str());
  if (!tk::options().validation) return;
  EXPECT_TRUE(d.validationState().api) << tk::validationTag(d);
  if (d.facts().backend == gpu::Backend::Metal) EXPECT_TRUE(d.validationState().shader) << tk::validationTag(d);
}

TEST(OutputKindsGpu, EveryKindEqualsTheReference) {
  PLD_GPU_OPEN(dev, tk::options());
  expectValidated(*dev);
  const auto reg = registry(World::Production);
  std::string why;
  const auto pl = Pipelines::warm(*reg, *dev, nullptr, &why);
  ASSERT_TRUE(pl) << why;
  U seed = 0;
  for (const Extents& x : kExtents)
    for (std::uint64_t ns : {0, 9'000, 20'000}) {
      SCOPED_TRACE(std::to_string(x.width) + "x" + std::to_string(x.height) + " dispatch_ns " + std::to_string(ns));
      const reference::Picture pic = picture(x.width, x.height, seed++);
      Captured got;
      ASSERT_NO_FATAL_FAILURE(run(*dev, reg, pl, pic, ns, got));
      const auto rgba8 = reference::rgba8(pic);
      const auto nv12 = reference::nv12(pic);
      const reference::Planes planes = reference::planes(pic);
      EXPECT_EQ(first_difference(got.bytes["engine.out.rgba8"], rgba8), "");
      EXPECT_EQ(first_difference(got.bytes["engine.out.nv12"], nv12), "");
      const reference::Planes g = planes_of(got.bytes["engine.out.surface"], x.width, x.height);
      EXPECT_EQ(first_difference(g.luma, planes.luma), "") << "luma";
      EXPECT_EQ(first_difference(g.chroma, planes.chroma), "") << "chroma";
      const auto ten = samples_of(got.bytes["engine.out.surface10"]);
      EXPECT_EQ(first_difference(ten, reference::p010(pic)), "") << "10 bits";
      EXPECT_TRUE(std::ranges::all_of(ten, [](std::uint16_t v) { return v % 64 == 0; }));
      if (x.width >= 64) {  // the 8-bit codes moved up are another picture
        std::vector<std::uint16_t> eight;
        for (const auto* plane : {&planes.luma, &planes.chroma})
          for (std::uint8_t v : *plane) eight.push_back(std::uint16_t(v * 4 * 64));
        EXPECT_NE(first_difference(ten, eight), "");
      }
      // The pad (S16's fixture case): an odd width's last column and an odd height's last row repeat the edge's codes.
      const auto& n = got.bytes["engine.out.nv12"];
      const Extent e = even_extent(x.width, x.height);
      if (n.size() >= std::size_t(e.width) * e.height) {
        for (U y = 0; y < e.height && (x.width & 1); ++y)
          EXPECT_EQ(n[std::size_t(y) * e.width + x.width], n[std::size_t(y) * e.width + x.width - 1]) << "row " << y;
        for (U c = 0; c < e.width && (x.height & 1); ++c)
          EXPECT_EQ(n[std::size_t(x.height) * e.width + c], n[std::size_t(x.height - 1) * e.width + c]) << "column " << c;
      }
      if (ns == 9'000 && x.width >= 1366) EXPECT_GT(got.chunks, 3u);  // the bound cut the kinds into chunks
      if (ns == 9'000 && x.width >= 1366 && x.height > kChromaSquare) EXPECT_GT(got.chunks10, 1u);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

std::vector<std::uint8_t> rows(const std::vector<std::uint8_t>& bytes, U width, U height, U pitch) {
  std::vector<std::uint8_t> out;
  for (U y = 0; y < height * 3 / 2; ++y)
    for (U x = 0; x < width; ++x) out.push_back(bytes.at(std::size_t(y) * pitch + x));
  return out;
}

// The padded buffer NVENC reads: every row's bytes are the reference's NV12 (the readback kind's order of sums, today's
// encoder's), `surface_pitch` bytes apart, whole and cut into chunks. What lies past a row's width is unspecified.
TEST(OutputKindsGpu, TheLinearSurfacesRowsEqualTheReference) {
  PLD_GPU_OPEN(dev, tk::options());
  expectValidated(*dev);
  const auto reg = registry(World::Linear);
  std::string why;
  const auto pl = Pipelines::warm(*reg, *dev, nullptr, &why);
  ASSERT_TRUE(pl) << why;
  U seed = 100;
  for (const Extents& x : kExtents)
    for (std::uint64_t ns : {0, 9'000}) {
      SCOPED_TRACE(std::to_string(x.width) + "x" + std::to_string(x.height) + " dispatch_ns " + std::to_string(ns));
      const reference::Picture pic = picture(x.width, x.height, seed++);
      Captured got;
      ASSERT_NO_FATAL_FAILURE(run(*dev, reg, pl, pic, ns, got));
      if (ns && x.width >= 1366 && x.height > kChromaSquare) EXPECT_GT(got.chunks10, 1u);
      const Extent e = even_extent(x.width, x.height);
      const auto& linear = got.bytes["engine.out.surface"];
      ASSERT_EQ(linear.size(), linear_surface_bytes(x.width, x.height));
      EXPECT_EQ(first_difference(rows(linear, e.width, e.height, surface_pitch(x.width)),
                                 rows(reference::nv12(pic), e.width, e.height, e.width)),
                "");
      const auto& ten = got.bytes["engine.out.surface10"];
      ASSERT_EQ(ten.size(), linear_surface_bytes(x.width, x.height, 10));
      const std::vector<std::uint16_t> samples = reference::p010(pic);
      std::vector<std::uint8_t> want(samples.size() * 2);
      std::memcpy(want.data(), samples.data(), want.size());
      EXPECT_EQ(first_difference(rows(ten, 2 * e.width, e.height, surface_pitch(x.width, 10)), want), "") << "10 bits";
      EXPECT_EQ(first_difference(got.cells["engine.out.surface"], test::cells_of(linear, x.width, x.height, 8)), "");
      EXPECT_EQ(first_difference(got.cells["engine.out.surface10"], test::cells_of(ten, x.width, x.height, 10)), "");
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Rec.709, Display P3 and PQ, by the one kernel of each form: every sample is the reference's.
TEST(OutputKindsGpu, TheOutputsBesideSrgbEqualTheReference) {
  PLD_GPU_OPEN(dev, tk::options());
  expectValidated(*dev);
  U seed = 200;
  for (const World world : {World::Wide, World::WideLinear}) {
    const auto reg = registry(world);
    std::string why;
    const auto pl = Pipelines::warm(*reg, *dev, nullptr, &why);
    ASSERT_TRUE(pl) << why;
    for (const auto t : {ir::OutputTransform::Rec709, ir::OutputTransform::DisplayP3, ir::OutputTransform::Pq})
      for (const Extents& x : kExtents)
        for (std::uint64_t ns : {0, 9'000}) {
          const bool one = world == World::WideLinear;
          const std::string name(ir::name(t));
          SCOPED_TRACE(name + (one ? " linear " : " planes ") + std::to_string(x.width) + "x" + std::to_string(x.height) +
                       " dispatch_ns " + std::to_string(ns));
          const reference::Picture pic = picture(x.width, x.height, seed++, true);
          Captured got;
          ASSERT_NO_FATAL_FAILURE(run(*dev, reg, pl, pic, ns, got, name.c_str()));
          if (ns && x.width >= 1366 && x.height > kChromaSquare) EXPECT_GT(got.chunks10, 1u);
          const auto& ten = got.bytes["engine.out.surface10"];
          const auto want = reference::p010(pic, t);
          if (!one) {
            EXPECT_EQ(first_difference(samples_of(ten), want), "");
            if (x.width >= 64) EXPECT_NE(first_difference(samples_of(ten), reference::p010(pic)), "");
            continue;
          }
          const Extent e = even_extent(x.width, x.height);
          ASSERT_EQ(ten.size(), linear_surface_bytes(x.width, x.height, 10));
          const auto tight = rows(ten, 2 * e.width, e.height, surface_pitch(x.width, 10));
          std::vector<std::uint16_t> samples(tight.size() / 2);
          std::memcpy(samples.data(), tight.data(), tight.size());
          EXPECT_EQ(first_difference(samples, want), "");
          EXPECT_EQ(first_difference(got.cells["engine.out.surface10"], test::cells_of(ten, x.width, x.height, 10)), "");
        }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The NV12 rounding witnesses (output_world.h) on the kernels, whole and as one-pair chunks: the readback keeps division
// and the column order (Y 148, Cb 109), the planes division and the row order (Cb 108), as the reference does.
TEST(OutputKindsGpu, RoundingWitnesses) {
  PLD_GPU_OPEN(dev, tk::options());
  expectValidated(*dev);
  const auto reg = registry(World::Production);
  std::string why;
  const auto pl = Pipelines::warm(*reg, *dev, nullptr, &why);
  ASSERT_TRUE(pl) << why;
  const reference::Picture pic = test::witness_picture();
  for (std::uint64_t ns : {0, 9'000}) {
    SCOPED_TRACE("dispatch_ns " + std::to_string(ns));
    Captured got;
    ASSERT_NO_FATAL_FAILURE(run(*dev, reg, pl, pic, ns, got));
    const auto& nv12 = got.bytes["engine.out.nv12"];
    ASSERT_GT(nv12.size(), test::kWitnessNv12Cb);
    EXPECT_EQ(nv12[test::kWitnessLuma], test::kWitnessY);
    EXPECT_EQ(nv12[test::kWitnessNv12Cb], test::kWitnessCbColumns);
    const reference::Planes g = planes_of(got.bytes["engine.out.surface"], pic.width, pic.height);
    ASSERT_GT(g.chroma.size(), test::kWitnessPlanesCb);
    EXPECT_EQ(g.luma[test::kWitnessLuma], test::kWitnessY);
    EXPECT_EQ(g.chroma[test::kWitnessPlanesCb], test::kWitnessCbRows);
    EXPECT_EQ(first_difference(nv12, reference::nv12(pic)), "");
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Reported: engine.out.rgba8's threshold rule against the present writeFinal's pow, over the binary32 neighbourhood of
// every threshold (4,096 values each side), where alone the two can differ (pow's error is a few ulps of its result).
TEST(OutputKindsGpu, ReportedDifferencesFromThePresentWriteFinal) {
  PLD_GPU_OPEN(dev, tk::options());
  expectValidated(*dev);
  const auto reg = registry(World::Present);
  std::string why;
  const auto pl = Pipelines::warm(*reg, *dev, nullptr, &why);
  ASSERT_TRUE(pl) << why;
  constexpr U kSide = 4096, kWidth = 1024;
  std::vector<float> values;
  for (U k = 1; k <= 255; ++k) {
    U lo = 0, hi = 0x3F800000u;
    while (lo < hi) {
      const U mid = lo + (hi - lo) / 2;
      if (reference::srgb_code(as_float(mid)) >= k) hi = mid;
      else lo = mid + 1;
    }
    for (U b = lo - kSide; b < lo + kSide; ++b) values.push_back(as_float(b));
  }
  reference::Picture pic;
  pic.width = kWidth;
  pic.height = U((values.size() + 3 * kWidth - 1) / (3 * kWidth));
  pic.rgba.assign(std::size_t(pic.width) * pic.height * 4, 0.0f);
  for (std::size_t i = 0; i < values.size(); ++i) pic.rgba[(i / 3) * 4 + i % 3] = values[i];
  Captured got;
  ASSERT_NO_FATAL_FAILURE(run(*dev, reg, pl, pic, 0, got));
  const auto& bytes = got.bytes["engine.out.rgba8"];
  ASSERT_EQ(bytes.size(), pic.rgba.size());
  std::map<U, U> by_code;  // the rule's code -> how many differ there
  U differ = 0, most = 0;
  for (std::size_t i = 0; i < values.size(); ++i) {
    const std::size_t at = (i / 3) * 4 + i % 3;
    const U rule = reference::srgb_code(values[i]), present = bytes[at];
    if (rule != present) {
      ++differ;
      ++by_code[rule];
      most = std::max<U>(most, rule > present ? rule - present : present - rule);
    }
  }
  std::printf("[outputs] present writeFinal against the threshold rule on %s: %u of %zu values near the 255 thresholds "
              "differ, by at most %u; codes with differences: %zu\n",
              gpu::className(dev->deviceClass()), differ, values.size(), most, by_code.size());
  for (const auto& [code, n] : by_code) std::printf("[outputs]   code %u: %u\n", code, n);
  EXPECT_LE(most, 1u);  // a tie flipped, never more
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::loop
