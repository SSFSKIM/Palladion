// The output kinds' bytes on a GPU (C12 N4, the frame loop plan, S16; the coordinator's gate of 2026-12-22): each kind's
// output equals the independent CPU reference's (output_reference.h) exactly, byte for byte, on closed-form pictures
// written from stream data: random channels in and past [0, 1], every sRGB threshold and its two binary32 neighbours,
// zeros of both signs, the infinities, NaN and a denormal. At the fixture extents (1366 wide, an odd width and height
// padded, a 2x2 frame whose NV12 ends in a padded word, short last chunks), whole and cut into chunks. engine.out.surface
// is run through its production record callback into frame-local planes (a two-plane surface on a real device is M4's,
// with the hardware sinks), which a fixture kernel reads back. Zero counted errors.
//
// Reported, not gated: how many of engine.out.rgba8's codes differ from the present writeFinal's (its pow, unpinned) on
// the binary32 neighbourhoods of every threshold, where alone the two can differ.
#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cstdlib>
#include <set>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>

#include "output_reference.h"
#include "output_world.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/shaders/pld_loop_check_shaders.h"
#include "palladion/shaders/pld_loop_present_shaders.h"

namespace palladion::render::loop {
namespace {

using namespace graph;
namespace tk = gpu::testkit;
using U = std::uint32_t;
using A = std::uint64_t;

constexpr char kPlanesForm[] = "loop.check.planes";  // the surface kind's planes read back, one word a byte

// A fixture cost: its source is the composite test's fixture rate (twice the ~5 ps/B slope, 32 bytes a texel) and the
// L4's readback envelope; a test pass, never a node's estimate.
Cost fixture_cost(const PlanContext& pc) {
  const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
  Cost c;
  c.fixed = Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull);
  c.counts = {{std::string(kTexels), Cost::Fs::fs(apple ? 320'000 : 19'000'000)}};
  return c;
}

// The picture, from the test's stream data: its frame data is a reference::Picture.
struct PicturePush {
  A pixels;
  U width, height, pad0, pad1;
  A picture;
};
static_assert(sizeof(PicturePush) == check::push::check::gPicture::size);
struct CapturePush {
  A bytes;
  U width, height, pad0, pad1;
  A luma, chroma;
};
static_assert(sizeof(CapturePush) == check::push::check::gCapture::size);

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
    const auto& p = *static_cast<const reference::Picture*>(c.frame);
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

// engine.out.surface's production implementation with its planes retargeted to frame-local textures of the planes'
// extents (own slots), and a capture pass after it that reads them back into Readback memory.
Implementation planes_check() {
  Implementation base = output_implementation_of(OutputKind::Surface);
  Implementation i = base;
  i.id = "check.out.surface";
  i.forms.main = kPlanesForm;
  auto m = check::check();
  i.exec.modules.push_back(m);
  i.exec.pipelines.push_back(gpu::ComputePipelineDesc{m, "csCapturePlanes", i.id + ".capture"});
  i.exec.plan = [plan = base.exec.plan](std::span<const NodeShape> s, const PlanContext& pc) {
    Fragment f = plan(s, pc);
    PassTemplate& p = f.passes.at(0);
    p.uses.at(1).slot = SlotRef::own(0);
    p.uses.at(2).slot = SlotRef::own(1);
    f.slots = {{"luma", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::R8Unorm,
                gpu::kTexStorage | gpu::kTexSampled},
               {"chroma", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RG8Unorm,
                gpu::kTexStorage | gpu::kTexSampled}};
    PassTemplate capture;
    capture.name = "capture";
    capture.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCompute},
                    {SlotRef::own(1), gpu::Access::Read, gpu::kStageCompute},
                    {SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    capture.cost = fixture_cost(pc);
    f.passes.push_back(std::move(capture));
    return f;
  };
  i.exec.sizes = [sizes = base.exec.sizes](const SizeContext& c) {
    Sizes s = sizes(c);
    const Extent e = even_extent(c.width, c.height);
    s.slots = {0, 0};
    s.extents = {{e.width, e.height}, {e.width / 2, e.height / 2}};
    return s;
  };
  i.exec.outputs = [](const SizeContext& c) -> std::vector<std::vector<std::uint64_t>> {
    const Extent e = even_extent(c.width, c.height);
    return {{A(e.width) * e.height * 3 / 2 * 4}, {}};
  };
  i.exec.record = [record = base.exec.record](RecordContext& c) {
    if (c.template_index == 0) return record(c);
    auto* e = c.open();
    if (!e) return;
    const Extent x = even_extent(c.width, c.height);
    const CapturePush p{e->address(c.uses[2][0]), x.width, x.height, 0, 0, e->handle(c.uses[0][0]),
                        e->handle(c.uses[1][0])};
    e->dispatch(c.pipelines[1], &p, sizeof p, (x.width + 7) / 8, (x.height + 7) / 8);
    e->end();
  };
  return i;
}

// The present writeFinal (present.slang), as an implementation of engine.out.rgba8 with the production one's cut.
Implementation present_rgba8() {
  Implementation base = output_implementation_of(OutputKind::Rgba8);
  Implementation i = base;
  i.id = "check.out.rgba8.present";
  auto m = present::present();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, "csWriteFinal", i.id}};
  return i;  // its record pushes abi::Rgba8, which present.slang's block shares
}

// Identical compute pipeline and push constants. Move only its byte
// destination to scratch, then copy the entire packed result to the root.
Implementation staged(OutputKind kind) {
  auto i = output_implementation_of(kind);
  i.id += ".copy";
  auto& x = i.exec;
  x.plan = [plan = x.plan](auto nodes, const PlanContext& pc) {
    auto f = plan(nodes, pc);
    f.slots = {{"local", gpu::SlotKind::Bytes, gpu::Memory::Scratch}};
    f.passes.at(0).uses.at(1).slot = SlotRef::own(0);
    PassTemplate copy;
    copy.name = "to readback";
    copy.kind = gpu::PassKind::Copy;
    copy.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCopy},
                 {SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(copy));
    return f;
  };
  x.sizes = [sizes = x.sizes, kind](const SizeContext& c) {
    auto s = sizes(c);
    s.slots = {kind == OutputKind::Rgba8 ? rgba8_bytes(c.width, c.height) : nv12_bytes(c.width, c.height)};
    return s;
  };
  x.record = [record = x.record](RecordContext& c) {
    if (!c.template_index) return record(c);
    c.list.copy(c.pass, 0, 0, c.sizes.slots.at(0));
  };
  return i;
}

enum class World { Production, Present, Staged };

std::shared_ptr<const RegistrySnapshot> registry(World which) {
  Registry r;
  test::world(r, picture_fixture, [which](Registry& r) {
    register_output_forms(r);
    Component c;
    c.name = "planes";
    c.kind = gpu::SlotKind::Bytes;
    c.record_bytes = 4;
    c.memory = gpu::Memory::Readback;
    std::string error;
    ASSERT_TRUE(r.add_form({kPlanesForm, {c}, "", false}, &error)) << error;
    auto output = [which](OutputKind k) { return which == World::Staged ? staged(k) : output_implementation_of(k); };
    for (Implementation i : {which == World::Present ? present_rgba8() : output(OutputKind::Rgba8),
                             output(OutputKind::Nv12), planes_check()}) {
      ASSERT_TRUE(r.add_implementation(i, &error)) << error;
      for (auto cls : i.classes) ASSERT_TRUE(r.prefer(i.kind, cls, {i.id}, &error)) << error;
    }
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

reference::Picture picture(U width, U height, U seed) {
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
  }
  return p;
}

// ---- A frame on the device ----------------------------------------------------------------------------------------

struct Captured {
  U copies = 0;
  A interval = 0, scratch = 0;
  std::map<std::string, std::vector<std::uint8_t>> bytes;  // per output kind
  U chunks = 0;                                            // the output kinds' sites
};

void run(gpu::Device& dev, const std::shared_ptr<const RegistrySnapshot>& reg, const std::shared_ptr<const Pipelines>& pl,
         const reference::Picture& pic, std::uint64_t dispatch_ns, Captured& out,
         std::set<OutputKind> kinds = {OutputKind::Rgba8, OutputKind::Nv12, OutputKind::Surface},
         bool bracket = false) {
  auto p = builtin_preset("preview", *reg);
  ASSERT_TRUE(p);
  p->settings->output_width = pic.width;
  p->settings->output_height = pic.height;
  if (bracket) {
    auto t = std::make_unique<schema::TuningEntryT>();
    t->name = "timed";
    t->value = 1;
    p->tuning->entries.push_back(std::move(t));
  }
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
  ctx.frame = &pic;
  if (bracket) ctx.bracket_only = [](const Work& w) { return w.nodes.front()->kind->id.starts_with("engine.out."); };
  const Instantiated inst = instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  for (U u = 0; u < inst.instance->units.size(); ++u) {
    const Unit& unit = inst.instance->units[u];
    out.scratch += unit.reservation.scratch;
    for (const auto& pass : unit.graph.passes) out.copies += pass.kind == gpu::PassKind::Copy;
    for (const PassSite& s : unit.passes)
      if (s.kind == PassSite::Kind::Work &&
          inst.instance->works[s.work].implementation.rfind("check.picture", 0) != 0 &&
          inst.instance->works[s.work].fragment->passes[s.tmpl].cut)
        ++out.chunks;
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
        auto& to = out.bytes[kind];
        to.resize(bytes.size());
        std::memcpy(to.data(), bytes.data(), bytes.size());
      }
    });
    std::vector<gpu::SegmentRef> segs;
    for (U s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
    const auto serial = dev.submit(segs);
    ASSERT_NE(serial, 0u) << rec->refusal();
    const auto done = dev.wait(serial);
    ASSERT_EQ(done.outcome, gpu::Outcome::Completed);
    if (bracket) {
      std::vector<U> stamps;
      for (U pass = 0; pass < unit.passes.size(); ++pass)
        if (unit.passes[pass].kind == PassSite::Kind::Timestamp) stamps.push_back(pass);
      ASSERT_EQ(stamps.size(), 2u);
      ASSERT_EQ(stamps[1] - stamps[0], 1 + out.chunks + out.copies);
      for (U pass = stamps[0] + 1; pass < stamps[1]; ++pass)
        ASSERT_TRUE(inst.instance->works.at(unit.passes[pass].work).nodes.front()->kind->id.starts_with("engine.out."));
      auto start = rec->timestamp(stamps[0]), end = rec->timestamp(stamps[1]);
      ASSERT_TRUE(start && end && *end != gpu::kTimestampNotYet && *start < *end);
      out.interval = *end - *start;
    }
    a.frame->release();
  }
}

// The surface kind's capture (one word a byte) as its planes' bytes.
reference::Planes planes_of(const std::vector<std::uint8_t>& words, U width, U height) {
  const Extent e = even_extent(width, height);
  reference::Planes p;
  p.width = e.width;
  p.height = e.height;
  const std::size_t luma = std::size_t(e.width) * e.height;
  std::vector<std::uint32_t> w(words.size() / 4);
  std::memcpy(w.data(), words.data(), w.size() * 4);
  for (std::size_t i = 0; i < luma && i < w.size(); ++i) p.luma.push_back(std::uint8_t(w[i]));
  for (std::size_t i = luma; i < luma * 3 / 2 && i < w.size(); ++i) p.chroma.push_back(std::uint8_t(w[i]));
  return p;
}

// The first difference of two byte strings, or empty.
std::string first_difference(const std::vector<std::uint8_t>& got, const std::vector<std::uint8_t>& want) {
  if (got.size() != want.size()) return "sizes " + std::to_string(got.size()) + " and " + std::to_string(want.size());
  std::size_t n = 0, first = 0;
  for (std::size_t i = 0; i < got.size(); ++i)
    if (got[i] != want[i] && !n++) first = i;
  if (!n) return {};
  return std::to_string(n) + " bytes differ, the first at " + std::to_string(first) + ": " + std::to_string(got[first]) +
         " for " + std::to_string(want[first]);
}

struct Extents {
  U width, height;
};
constexpr Extents kExtents[] = {{64, 48}, {1366, 10}, {65, 33}, {1, 1}, {2, 2}, {130, 7}, {17, 9}};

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
      // The pad (S16's fixture case): an odd width's last column and an odd height's last row repeat the edge's codes.
      const auto& n = got.bytes["engine.out.nv12"];
      const Extent e = even_extent(x.width, x.height);
      if (n.size() >= std::size_t(e.width) * e.height) {
        for (U y = 0; y < e.height && (x.width & 1); ++y)
          EXPECT_EQ(n[std::size_t(y) * e.width + x.width], n[std::size_t(y) * e.width + x.width - 1]) << "row " << y;
        for (U c = 0; c < e.width && (x.height & 1); ++c)
          EXPECT_EQ(n[std::size_t(x.height) * e.width + c], n[std::size_t(x.height - 1) * e.width + c]) << "column " << c;
      }
      if (ns == 9'000 && x.width == 1366) EXPECT_GT(got.chunks, 3u);  // the bound cut the kinds into chunks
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

// The timed interval starts after the picture producer and ends after
// the output node, including its copy and dependency in the staged arm.
// Use both varying and mostly constant codes: threshold divergence differs.
void output_pairs(gpu::Device& d, bool measure) {
  const bool software = d.facts().executor == gpu::Executor::Cpu;
  std::array regs = {registry(World::Production), registry(World::Staged)};
  std::array<std::shared_ptr<const Pipelines>, 2> pipelines;
  for (U arm = 0; arm < 2; ++arm) {
    std::string why;
    pipelines[arm] = Pipelines::warm(*regs[arm], d, nullptr, &why);
    ASSERT_TRUE(pipelines[arm]) << why;
  }
  for (Extents x : {Extents{1366, 11}, Extents{1920, 1080}, Extents{3840, 2160}}) {
    if (software && x.width > 1366) continue;
    if (measure && x.width < 1920) continue;
    for (bool sparse : {false, true}) {
      auto pic = picture(x.width, x.height, 42);
      if (sparse) {
        for (U i = 0; i < x.width * x.height; ++i)
          if ((i * 17u / x.width) % 32 != 0)
            for (U k = 0; k < 3; ++k) pic.rgba[4 * i + k] = 0;
      }
      for (auto kind : {OutputKind::Rgba8, OutputKind::Nv12}) {
        const auto expected = kind == OutputKind::Rgba8 ? reference::rgba8(pic) : reference::nv12(pic);
        const auto name = output_kind_id(kind);
        for (U lap = 0; lap < (measure ? 10u : 1u); ++lap) {
          A ns[2]{}, scratch[2]{};
          for (U arm : {lap % 2, 1u - lap % 2}) {
            Captured out;
            ASSERT_NO_FATAL_FAILURE(run(d, regs[arm], pipelines[arm], pic, 0, out, {kind}, true));
            ASSERT_EQ(out.copies, arm);
            ASSERT_EQ(out.chunks, 1u);
            ASSERT_EQ(out.bytes.size(), 1u);
            ASSERT_EQ(first_difference(out.bytes.at(std::string(name)), expected), "");
            ns[arm] = out.interval;
            scratch[arm] = out.scratch;
          }
          ASSERT_GE(scratch[1], scratch[0] + expected.size());
          if (measure && lap >= 2)
            std::printf("outputPair kind=%s width=%u height=%u sparse=%u lap=%u first=%u bytes=%zu "
                        "direct_ns=%llu copy_ns=%llu saved_ns=%lld extra_scratch=%llu\n",
                        std::string(name).c_str(), x.width, x.height, U(sparse), lap, lap % 2, expected.size(),
                        (unsigned long long)ns[0], (unsigned long long)ns[1], (long long)ns[0] - (long long)ns[1],
                        (unsigned long long)(scratch[1] - scratch[0]));
        }
      }
    }
  }
}

TEST(OutputPair, Validated) {
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(d->validationState().api && tk::runsKernels(*d) && d->facts().timestamps);
  ASSERT_NO_FATAL_FAILURE(output_pairs(*d, false));
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(OutputPair, Timed) {
  if (!std::getenv("PALLADION_OUTPUT_PAIR")) GTEST_SKIP();
  ASSERT_NE(std::getenv("PALLADION_MEASURE_LOCK_FILE"), nullptr);
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(!d->validationState().on() && d->facts().timestamps);
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_EQ(d->facts().adapter, "NVIDIA L4");
  ASSERT_NO_FATAL_FAILURE(output_pairs(*d, true));
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::loop
