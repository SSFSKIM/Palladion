// graph-check's cost cases (GraphCost.*, PALLADION_GRAPH_COST=1, without validation; the job graph-cost): what the rules
// this plan questions cost on a GPU, under the owner's rule ("Question constraints that cap performance"). Each case
// times two kernels doing the same work, one under the rule and one without it, in graphs of the layer's own form: a
// source pass, a timestamp, the kernel `kReps` times, a timestamp; the graphs alternate `kRounds` times and each
// figure is the median, per repetition of the kernel (one or more dispatches). Indicative, not a timed row: no
// tools/measure, the GPU possibly shared; every line names the validation the device reports, and the case refuses a
// validated device.
//   pin       the fused kernel F3 with contraction pinned off, against the same source without the pin
//   rounding  g.mad.h16 and g.mad.u8 rounding in the kernel, against the device's conversion on store, and against the
//             target's own pack and unpack (the recorded hardware rounding)
//   params    the frame effect with its Params in the pushed block, against them read from a texture (what a kernel
//             with more than 80 bytes of values does)
//   package   the frame effect separate (its pass, then the encode reading its product), against its specialised form
//             (the encode compiled over its type)
//   warming   the class's whole set on a fresh device, each arm in a process of its own (the script's launches): (a)
//             Pipelines::warm with the layer's cache off, against the pipelines the job's plans use; (b) to (d) the
//             layer's persistent cache on, in a first process with an empty directory, a second, and a fresh one after
//             both exited (GraphCostWarmCache); the set created on 1, 4 and 8 threads (GraphCostWarmThreads); on the
//             L4, (a) again with the driver's disk cache on. Each line: modules, pipelines, the time, the caches
//   judge     no kind of part 1 is judged (no GPU-sized work before N2's M5), so there is no judge time to count here;
//             M4's pool kind brings it
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <set>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <type_traits>
#include <variant>
#include <vector>

#include "arms.h"
#include "kinds.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_graph_control_shaders.h"
#include "palladion/shaders/pld_graph_hw_shaders.h"
#include "palladion/shaders/pld_graph_shaders.h"
#include "pushes.h"

namespace palladion::graph::check {
namespace {

namespace testkit = palladion::gpu::testkit;
namespace sh = palladion::graph::shaders;
using gpu::Access;

constexpr std::uint32_t kReps = 20, kRounds = 7;
constexpr std::uint32_t kTex = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopyDst | gpu::kTexCopySrc;

bool wanted() {
  const char* v = std::getenv("PALLADION_GRAPH_COST");
  return v && std::string(v) == "1";
}

/// A graph of one list and one segment, slots keyed by their index.
struct Graph {
  gpu::PassGraph g;
  std::uint32_t texture(gpu::Format f, std::uint32_t w, std::uint32_t h) {
    gpu::SlotDecl s;
    s.kind = gpu::SlotKind::Texture;
    s.texture = {f, w, h, 1, 1, 1, kTex};
    return add(s);
  }
  std::uint32_t bytes(std::uint64_t n, gpu::Memory m = gpu::Memory::Scratch) {
    gpu::SlotDecl s;
    s.memory = m;
    s.bytes = n;
    return add(s);
  }
  std::uint32_t add(gpu::SlotDecl s) {
    s.key = std::uint32_t(g.slots.size() + 1);
    g.slots.push_back(s);
    return std::uint32_t(g.slots.size() - 1);
  }
  std::uint32_t pass(gpu::PassKind k, std::vector<gpu::UseDecl> uses, std::uint32_t flags = 0) {
    gpu::PassDecl p;
    p.kind = k;
    p.firstUse = std::uint32_t(g.uses.size());
    p.useCount = std::uint32_t(uses.size());
    p.flags = flags;
    g.uses.insert(g.uses.end(), uses.begin(), uses.end());
    g.passes.push_back(p);
    return std::uint32_t(g.passes.size() - 1);
  }
  gpu::PassGraph done() {
    g.lists = {{0, std::uint32_t(g.passes.size())}};
    g.segments = {{0, 1}};
    return g;
  }
};

/// Records a pass of the graph: the case's own calls. Timestamps and copies are recorded by `time_graph`.
using Recorder = std::function<void(gpu::List&, std::uint32_t pass, gpu::PassEncoder* e)>;

/// Runs the graph once and gives the nanoseconds between its first and last Timestamp pass, per kernel (over kReps).
double time_graph(gpu::Device& d, const gpu::PassGraph& g, const Recorder& rec,
                  const std::function<void(gpu::Frame&)>& stream = {}) {
  std::shared_ptr<gpu::Frame> f = testkit::admit(d, g);
  if (!f) return -1;
  if (stream) stream(*f);
  std::shared_ptr<gpu::Recording> r = d.record(f, g);
  if (r->state() != gpu::RecordingState::Recording) {
    ADD_FAILURE() << "the cost graph was refused: " << r->refusal();
    r.reset();
    f->release();
    return -1;
  }
  gpu::List* l = r->list(0);
  std::vector<std::uint32_t> stamps;
  for (std::uint32_t p = 0; p < g.passes.size(); ++p) {
    switch (g.passes[p].kind) {
      case gpu::PassKind::Timestamp:
        l->timestamp(p);
        stamps.push_back(p);
        break;
      case gpu::PassKind::Copy: rec(*l, p, nullptr); break;
      default: {
        gpu::PassEncoder* e = l->compute(p);
        if (!e) break;
        rec(*l, p, e);
        e->end();
      }
    }
  }
  EXPECT_TRUE(l->end()) << r->refusal();
  const gpu::SegmentRef ref{r, 0};
  double ns = -1;
  // A refused submission has no serial (0): nothing to wait for, and the refusal named.
  const gpu::Serial serial = d.submit({&ref, 1});
  if (!serial) ADD_FAILURE() << "the cost graph's segment was not submitted: " << r->refusal();
  try {
    if (serial) {
      d.wait(serial);
      const auto a = r->timestamp(stamps.front()), b = r->timestamp(stamps.back());
      if (a && b && *a != gpu::kTimestampNotYet && *b != gpu::kTimestampNotYet && *b > *a) ns = double(*b - *a) / kReps;
    }
  } catch (const gpu::SubmissionFailed& e) {
    ADD_FAILURE() << e.what();
  }
  r.reset();
  f->release();
  return ns;
}

std::uint32_t groups(std::uint32_t n, std::uint32_t s) { return s ? (n + s - 1) / s : 0; }

/// The case's pipelines, each with its entry's threads per group (kinds.h's `threads`: the module's reflection).
struct Pipes {
  gpu::Device& d;
  std::vector<std::shared_ptr<gpu::Pipeline>> made;
  std::map<const gpu::Pipeline*, Threads> threads_of;
  gpu::Pipeline* get(const std::shared_ptr<const gpu::ShaderModule>& m, const std::string& entry) {
    gpu::ComputePipelineDesc desc{m, entry, m->id + "." + entry};
    made.push_back(d.computePipeline(desc));
    EXPECT_TRUE(made.back()) << desc.label;
    threads_of[made.back().get()] = threads(m, entry);
    return made.back().get();
  }
  /// Groups covering w (x) or h (y) with the entry's own counts.
  std::uint32_t gx(const gpu::Pipeline* p, std::uint32_t w) const { return groups(w, threads_of.at(p)[0]); }
  std::uint32_t gy(const gpu::Pipeline* p, std::uint32_t h) const { return groups(h, threads_of.at(p)[1]); }
  /// Groups covering n records along x alone: the pipeline's product (groupThreads) where the entry is one-dimensional.
  std::uint32_t line(const gpu::Pipeline* p, std::uint32_t n) const { return groups(n, line_threads(p)); }
  /// A one-dimensional entry's threads per group; 0 for any other.
  std::uint32_t line_threads(const gpu::Pipeline* p) const {
    const Threads& t = threads_of.at(p);
    return t[1] == 1 && t[2] == 1 && p->groupThreads() == t[0] ? t[0] : 0;
  }
};

/// A graph: source -> A (RGBA32F); timestamp; `kReps` passes of `body` (which declares its own uses); timestamp.
struct Bench {
  Graph g;
  std::uint32_t w, h, a, t0, t1;
  std::vector<std::uint32_t> body;
  Bench(std::uint32_t width, std::uint32_t height) : w(width), h(height) {
    a = g.texture(gpu::Format::RGBA32Float, w, h);
    g.pass(gpu::PassKind::Compute, {{a, Access::Write, gpu::kStageCompute}});
  }
};

/// Times `a` and `b` alternately, kRounds each, and prints their medians, per repetition of the kernel.
void compare(gpu::Device& d, const char* what, const char* ra, const std::function<double()>& a, const char* rb,
             const std::function<double()>& b, std::uint32_t w, std::uint32_t h) {
  std::vector<double> ta, tb;
  for (std::uint32_t i = 0; i < kRounds; ++i) {
    ta.push_back(a());
    tb.push_back(b());
  }
  std::sort(ta.begin(), ta.end());
  std::sort(tb.begin(), tb.end());
  const double ma = ta[ta.size() / 2], mb = tb[tb.size() / 2];
  std::printf("graph-cost %s %s %ux%u: %s %.1f us, %s %.1f us (%+.1f%%); %s; "
              "median of %u rounds, per repetition of %u\n",
              testkit::executor().c_str(), what, w, h, ra, ma / 1e3, rb, mb / 1e3, mb > 0 ? (ma / mb - 1) * 100 : 0.0,
              testkit::validationTag(d).c_str(), kRounds, kReps);
  EXPECT_GT(ma, 0) << what << ": no timestamps";
  EXPECT_GT(mb, 0) << what << ": no timestamps";
}

/// One kernel reading A and writing an output texture of `fmt`, kReps times, between two timestamps.
double one_kernel(gpu::Device& d, Pipes& pipes, gpu::Pipeline* source, gpu::Pipeline* k, gpu::Format fmt, std::uint32_t w,
                  std::uint32_t h, const std::function<std::vector<std::uint8_t>(std::uint64_t in, std::uint64_t out)>& push,
                  std::uint32_t flags = 0) {
  Bench b(w, h);
  const std::uint32_t o = b.g.texture(fmt, w, h);
  b.t0 = b.g.pass(gpu::PassKind::Timestamp, {});
  for (std::uint32_t i = 0; i < kReps; ++i)
    b.g.pass(gpu::PassKind::Compute, {{b.a, Access::Read, gpu::kStageCompute}, {o, Access::Write, gpu::kStageCompute}}, flags);
  b.t1 = b.g.pass(gpu::PassKind::Timestamp, {});
  const gpu::PassGraph g = b.g.done();
  return time_graph(d, g, [&](gpu::List&, std::uint32_t p, gpu::PassEncoder* e) {
    if (p == 0) {
      SourcePush s{{0, 0}, {w, h}, 1, 0, e->handle(0)};
      e->dispatch(source, &s, sizeof s, pipes.gx(source, w), pipes.gy(source, h));
      return;
    }
    const std::vector<std::uint8_t> bytes = push(e->handle(0), e->handle(1));
    e->dispatch(k, bytes.data(), std::uint32_t(bytes.size()), pipes.gx(k, w), pipes.gy(k, h));
  });
}

template <class T>
std::vector<std::uint8_t> as_bytes(const T& t) {
  std::vector<std::uint8_t> v(sizeof t);
  std::memcpy(v.data(), &t, sizeof t);
  return v;
}

class GraphCost : public ::testing::TestWithParam<std::pair<std::uint32_t, std::uint32_t>> {
 protected:
  void SetUp() override {
    if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  }
};

#define PLD_COST_OPEN(d)                                                              \
  gpu::DeviceOptions o_ = testkit::options();                                         \
  PLD_GPU_OPEN(d, o_);                                                                \
  ASSERT_TRUE(testkit::unvalidated(*d));                                              \
  if (!d->facts().timestamps) GTEST_SKIP() << "the device reports no timestamps";     \
  const std::uint32_t w = GetParam().first, h = GetParam().second

TEST_P(GraphCost, ContractionPin) {
  PLD_COST_OPEN(d);
  {
    Pipes pp{*d, {}, {}};
    gpu::Pipeline* src = pp.get(sh::kinds(), "csSource");
    gpu::Pipeline* pinned = pp.get(sh::fused(), "csF3");
    gpu::Pipeline* free = pp.get(palladion::graph::control::fused(), "csF3");
    const auto push = [&](std::uint64_t in, std::uint64_t out) {
      FusedPush p{};
      for (int l = 0; l < 3; ++l)
        for (int q = 0; q < 8; ++q) p.p[l * 2 + q / 4][q % 4] = link_params(chains()[2].links[l], 7 + l)[q];
      p.extent[0] = w, p.extent[1] = h, p.input = in, p.output = out;
      return as_bytes(p);
    };
    compare(*d, "pin (fused F3)", "pinned", [&] { return one_kernel(*d, pp, src, pinned, gpu::Format::RGBA32Float, w, h, push); },
            "unpinned", [&] { return one_kernel(*d, pp, src, free, gpu::Format::RGBA32Float, w, h, push); }, w, h);
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

TEST_P(GraphCost, RoundingInTheKernel) {
  PLD_COST_OPEN(d);
  {
    Pipes pp{*d, {}, {}};
    gpu::Pipeline* src = pp.get(sh::kinds(), "csSource");
    const auto push = [&](std::uint64_t in, std::uint64_t out) {
      const auto v = link_params("g.mad.h16", 9);
      OpPush p{{v[0], v[1], v[2], v[3]}, {v[4], v[5], v[6], v[7]}, {0, 0}, {w, h}, in, out};
      return as_bytes(p);
    };
    for (const auto& [form, fmt] : {std::pair<std::string, gpu::Format>{"h16", gpu::Format::RGBA16Float},
                                    std::pair<std::string, gpu::Format>{"u8", gpu::Format::RGBA8Unorm}}) {
      gpu::Pipeline* rounded = pp.get(sh::ops(), "csMad_" + form);
      gpu::Pipeline* raw = pp.get(sh::cost(), "csMadRaw_" + form);
      compare(*d, ("rounding (g.mad." + form + ")").c_str(), "rounded",
              [&] { return one_kernel(*d, pp, src, rounded, fmt, w, h, push); }, "store-converted",
              [&] { return one_kernel(*d, pp, src, raw, fmt, w, h, push); }, w, h);
      gpu::Pipeline* hw = pp.get(palladion::graph::hw::cost_hw(), "csMadHw_" + form);
      compare(*d, ("hardware rounding (g.mad." + form + ")").c_str(), "rounded",
              [&] { return one_kernel(*d, pp, src, rounded, fmt, w, h, push); }, "hardware pack",
              [&] { return one_kernel(*d, pp, src, hw, fmt, w, h, push); }, w, h);
    }
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

TEST_P(GraphCost, ParamsInThePushedBlockOrATexture) {
  PLD_COST_OPEN(d);
  {
    Pipes pp{*d, {}, {}};
    gpu::Pipeline* src = pp.get(sh::kinds(), "csSource");
    gpu::Pipeline* pushed = pp.get(sh::pkg_effect(), "csFrameEffect");
    gpu::Pipeline* textured = pp.get(sh::cost(), "csTintFromTexture");
    const TintParams tp{{0.75f, 0.5f, 0.9f, 1.1f}, {0.125f, 0.03f, 0.2f, -0.05f}};
    const auto in_push = [&] {
      return one_kernel(*d, pp, src, pushed, gpu::Format::RGBA16Float, w, h, [&](std::uint64_t in, std::uint64_t out) {
        PackagePush<TintParams> p{{0, 0}, {w, h}, {w, h}, 0, 0, tp, out, in};
        return as_bytes(p);
      }, gpu::kPassNoAddress);
    };
    const auto in_texture = [&]() -> double {
      // The params texture (2 texels) from a stream slot, then the kernel kReps times.
      Bench b(w, h);
      const std::uint32_t stream = b.g.bytes(32, gpu::Memory::Stream);
      const std::uint32_t pt = b.g.texture(gpu::Format::RGBA32Float, 2, 1);
      const std::uint32_t o = b.g.texture(gpu::Format::RGBA16Float, w, h);
      const std::uint32_t up = b.g.pass(gpu::PassKind::Copy, {{stream, Access::Read, gpu::kStageCopy}, {pt, Access::Write, gpu::kStageCopy}});
      b.t0 = b.g.pass(gpu::PassKind::Timestamp, {});
      for (std::uint32_t i = 0; i < kReps; ++i)
        b.g.pass(gpu::PassKind::Compute, {{pt, Access::Read, gpu::kStageCompute}, {b.a, Access::Read, gpu::kStageCompute},
                                          {o, Access::Write, gpu::kStageCompute}}, gpu::kPassNoAddress);
      b.t1 = b.g.pass(gpu::PassKind::Timestamp, {});
      const gpu::PassGraph g = b.g.done();
      return time_graph(
          *d, g,
          [&](gpu::List& l, std::uint32_t p, gpu::PassEncoder* e) {
            if (p == up) {
              l.copy(p, 0, 0, 32, 0, 32);
              return;
            }
            if (p == 0) {
              SourcePush s{{0, 0}, {w, h}, 1, 0, e->handle(0)};
              e->dispatch(src, &s, sizeof s, pp.gx(src, w), pp.gy(src, h));
              return;
            }
            TexParamsPush q{{0, 0}, {w, h}, e->handle(0), e->handle(1), e->handle(2)};
            e->dispatch(textured, &q, sizeof q, pp.gx(textured, w), pp.gy(textured, h));
          },
          [&](gpu::Frame& f) {
            auto s = f.stream(g.slots[stream].key, 32);
            if (s.size() >= 32) std::memcpy(s.data(), &tp, 32);
          });
    };
    compare(*d, "params (frame effect)", "pushed", in_push, "from a texture", in_texture, w, h);
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

TEST_P(GraphCost, SeparatePackageKernelOrSpecialised) {
  PLD_COST_OPEN(d);
  {
    Pipes pp{*d, {}, {}};
    gpu::Pipeline* src = pp.get(sh::kinds(), "csSource");
    gpu::Pipeline* effect = pp.get(sh::pkg_effect(), "csFrameEffect");
    gpu::Pipeline* encode = pp.get(sh::kinds(), "csToBytes");
    gpu::Pipeline* fused = pp.get(sh::effect_encode(), "csEffectEncode");
    const TintParams tp{{0.75f, 0.5f, 0.9f, 1.1f}, {0.125f, 0.03f, 0.2f, -0.05f}};
    const std::uint32_t n = w * h;
    const std::vector<RecordRange> ranges =
        record_ranges(n, std::min(pp.line_threads(encode), pp.line_threads(fused)), d->facts().limits.maxDispatch[0]);
    ASSERT_FALSE(ranges.empty()) << "no dispatch of " << n << " records (an entry is not one-dimensional)";
    const auto run = [&](bool separate) -> double {
      Bench b(w, h);
      const std::uint32_t mid = b.g.texture(gpu::Format::RGBA16Float, w, h);
      const std::uint32_t out = b.g.bytes(std::uint64_t(n) * 16);
      b.t0 = b.g.pass(gpu::PassKind::Timestamp, {});
      for (std::uint32_t i = 0; i < kReps; ++i) {
        if (separate) {
          b.g.pass(gpu::PassKind::Compute, {{b.a, Access::Read, gpu::kStageCompute}, {mid, Access::Write, gpu::kStageCompute}},
                   gpu::kPassNoAddress);
          b.g.pass(gpu::PassKind::Compute, {{mid, Access::Read, gpu::kStageCompute}, {out, Access::Write, gpu::kStageCompute}});
        } else {
          b.g.pass(gpu::PassKind::Compute, {{b.a, Access::Read, gpu::kStageCompute}, {out, Access::Write, gpu::kStageCompute}});
        }
      }
      if (!separate) b.g.pass(gpu::PassKind::Compute, {{mid, Access::Write, gpu::kStageCompute}});  // every slot has a use
      b.t1 = b.g.pass(gpu::PassKind::Timestamp, {});
      const gpu::PassGraph g = b.g.done();
      return time_graph(*d, g, [&](gpu::List&, std::uint32_t p, gpu::PassEncoder* e) {
        if (p == 0) {
          SourcePush s{{0, 0}, {w, h}, 1, 0, e->handle(0)};
          e->dispatch(src, &s, sizeof s, pp.gx(src, w), pp.gy(src, h));
          return;
        }
        const gpu::PassDecl& pd = g.passes[p];
        if (!separate && pd.useCount == 1) return;  // the unused texture's pass (rule 3): opened, nothing dispatched
        if (separate && (pd.flags & gpu::kPassNoAddress)) {
          PackagePush<TintParams> q{{0, 0}, {w, h}, {w, h}, 0, 0, tp, e->handle(1), e->handle(0)};
          e->dispatch(effect, &q, sizeof q, pp.gx(effect, w), pp.gy(effect, h));
        } else {
          // n records in ranges the device takes (its maxDispatch in x; 4K at 64 a group is 129,600 groups, past
          // Vulkan's guaranteed 65,535), each from its first record with its output advanced to it. The ranges are
          // cut for the smaller of the two entries' groups, so both sides do the same ranges, the same work.
          for (const RecordRange& r : ranges) {
            const std::uint64_t at = e->address(1) + std::uint64_t(r.first) * 16;
            if (separate) {
              RecordsPush q{at, w, r.first, r.count, 0, e->handle(0), 0};
              e->dispatch(encode, &q, sizeof q, groups(r.count, pp.line_threads(encode)));
            } else {
              EffectEncodePush<TintParams> q{at, w, r.first, r.count, 0, 0, 0, tp, e->handle(0)};
              e->dispatch(fused, &q, sizeof q, groups(r.count, pp.line_threads(fused)));
            }
          }
        }
      });
    };
    compare(*d, "package frame effect then encode", "separate", [&] { return run(true); }, "specialised",
            [&] { return run(false); }, w, h);
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// ---- Warming --------------------------------------------------------------------------------------------------------
// Each arm runs in a process of its own (run_graph_check.sh launches it, under the same lock and pid rules), so no arm
// inherits another's compiled state inside a process; what can still carry over between processes is a cache on disk,
// and each line names the ones in play:
//  - the layer's persistent cache (DeviceOptions::pipelineCache): a directory the script makes empty and names in
//    PALLADION_GRAPH_COST_PIPELINE_CACHE, for the three launches of GraphCostWarmCache; off in every other arm;
//  - the driver's: NVIDIA's shader disk cache, switched off or on by the script in PALLADION_GRAPH_COST_DRIVER_CACHE
//    (with its directory pointed at one of the job's own, which the script reports empty or not after each launch, so
//    the label comes from the run); Apple's system-wide Metal shader cache, which persists across processes and has no
//    switch (Apple's "Build GPU binaries with Metal", WWDC20), so on Metal no arm is colder than what this machine has
//    not compiled before.

/// What the script says of the driver's cache for this process.
std::string driver_cache() {
  const char* v = std::getenv("PALLADION_GRAPH_COST_DRIVER_CACHE");
  const std::string s = v ? v : "";
  if (testkit::executor() == "metal")
    return "Apple's system shader cache not switched off (it has no switch; it persists across processes)";
  if (s == "off") return "driver's disk cache switched off (its directory's state after the run: the script's line)";
  if (s == "on") return "driver's disk cache ON, in the job's own directory (the script's line: whether it was filled)";
  return "driver's cache state unknown";
}

/// One warming line, every arm's (N2's M3 adds its compile and pipeline-state timers here, with every arm at once).
void warming_line(const char* arm, gpu::Device& d, std::size_t modules, std::size_t pipelines, double ms,
                  const std::string& layer_cache, const std::string& note = {}) {
  std::printf("graph-cost %s warming, %s: %zu modules, %zu pipelines created in %.1f ms (%.2f ms each); layer cache "
              "%s; %s;%s %s\n",
              testkit::executor().c_str(), arm, modules, pipelines, ms, pipelines ? ms / pipelines : 0.0,
              layer_cache.c_str(), driver_cache().c_str(), note.empty() ? "" : (" " + note + ";").c_str(),
              testkit::validationTag(d).c_str());
  std::fflush(stdout);
}

double ms_since(std::chrono::steady_clock::time_point t0) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

// Arm (a): every pipeline of the class made once by Pipelines::warm, the layer's cache off, against what the whole
// job's instances use.
TEST(GraphCostWarm, PipelinesOfAClassAgainstWhatTheJobUses) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  PLD_GPU_OPEN(d, testkit::options());
  ASSERT_TRUE(testkit::unvalidated(*d));
  {
    const std::size_t modules = distinct_modules(warm_declarations(*world(), *d));
    const auto t0 = std::chrono::steady_clock::now();
    std::string e;
    std::shared_ptr<const Pipelines> all = Pipelines::warm(*world(), *d, nullptr, &e);
    const double ms = ms_since(t0);
    ASSERT_TRUE(all) << e;
    std::set<std::pair<std::string, std::string>> used;
    Exec ex;
    ex.device = d.get();
    ex.pipelines = all;
    ex.kernels = true;
    for (const check::Run& r : acceptance_runs()) {
      const Outcome o = execute(ex, r);
      EXPECT_EQ(o.error, "");
      for (std::size_t k = 0; k < o.implementations.size(); ++k) used.insert({o.kinds[k], o.implementations[k]});
    }
    std::size_t used_pipelines = 0;
    for (const auto& [kind, id] : used) {
      const std::vector<gpu::Pipeline*>* p = all->of(kind, id);
      used_pipelines += p ? p->size() : 0;
    }
    warming_line("Pipelines::warm of the class", *d, modules, all->created(), ms, "off",
                 "the job's instances use " + std::to_string(used_pipelines) + " of them, over " +
                     std::to_string(used.size()) + " implementations");
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// Arms (b) to (d): Pipelines::warm with the layer's persistent cache on, in a directory the script made empty before
// the first of three processes; PALLADION_GRAPH_COST_LAUNCH says which this is (the script's order, not this case's
// guess). Found and missing are the device's own count of pipelines in and absent from the cache it opened with.
TEST(GraphCostWarmCache, PersistentCacheAcrossProcesses) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  const char* dir = std::getenv("PALLADION_GRAPH_COST_PIPELINE_CACHE");
  const char* launch = std::getenv("PALLADION_GRAPH_COST_LAUNCH");
  ASSERT_TRUE(dir && *dir && launch && *launch)
      << "the persistent-cache arm runs only as run_graph_check.sh launches it (its directory and which launch)";
  gpu::DeviceOptions o = testkit::options();
  o.pipelineCache = dir;
  PLD_GPU_OPEN(d, o);
  ASSERT_TRUE(testkit::unvalidated(*d));
  {
    const std::size_t modules = distinct_modules(warm_declarations(*world(), *d));
    const auto t0 = std::chrono::steady_clock::now();
    std::string e;
    std::shared_ptr<const Pipelines> all = Pipelines::warm(*world(), *d, nullptr, &e);
    const double ms = ms_since(t0);
    ASSERT_TRUE(all) << e;
    const testkit::CacheStats c = testkit::pipelineCacheStats(*d);
    const std::string which = std::string(launch) == "first"    ? "layer cache on, first process (empty directory)"
                              : std::string(launch) == "second" ? "layer cache on, second process"
                              : std::string(launch) == "third"  ? "layer cache on, a fresh process after both exited"
                                                                : "layer cache on, launch unnamed";
    warming_line(which.c_str(), *d, modules, all->created(), ms,
                 "on (found " + std::to_string(c.hits) + ", missing " + std::to_string(c.misses) + ")");
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// The threaded arm: the same set as Pipelines::warm makes, each pipeline created from its declaration through the
// device's public calls, by a pool of threads taking the next declaration in turn, the layer's cache off. A
// measurement, not a change to Pipelines::warm (whose serial loop is arm (a)). One thread count per process.
class GraphCostWarmThreads : public ::testing::TestWithParam<std::uint32_t> {};
TEST_P(GraphCostWarmThreads, TheClassOnAPoolOfThreads) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  PLD_GPU_OPEN(d, testkit::options());
  ASSERT_TRUE(testkit::unvalidated(*d));
  {
    const std::uint32_t threads = GetParam();
    const std::vector<PipelineDecl> decls = warm_declarations(*world(), *d);
    std::vector<std::shared_ptr<gpu::Pipeline>> made(decls.size());
    std::atomic<std::size_t> next{0};
    const auto t0 = std::chrono::steady_clock::now();
    {
      std::vector<std::thread> pool;
      for (std::uint32_t t = 0; t < threads; ++t)
        pool.emplace_back([&] {
          for (std::size_t i = next++; i < decls.size(); i = next++)
            made[i] = std::visit(
                [&](const auto& x) -> std::shared_ptr<gpu::Pipeline> {
                  if constexpr (std::is_same_v<std::decay_t<decltype(x)>, gpu::ComputePipelineDesc>)
                    return d->computePipeline(x);
                  else
                    return d->renderPipeline(x);
                },
                decls[i]);
        });
      for (std::thread& t : pool) t.join();
    }
    const double ms = ms_since(t0);
    // Read after the join: a count read while creations run is no consistent snapshot.
    std::size_t refused = 0;
    for (const auto& p : made) refused += p ? 0 : 1;
    EXPECT_EQ(refused, 0u) << "pipelines the device refused";
    const std::string arm = "on " + std::to_string(threads) + (threads == 1 ? " thread" : " threads");
    warming_line(arm.c_str(), *d, distinct_modules(decls), decls.size() - refused, ms, "off",
                 "the layer under it does not yet compile a module once across threads (Metal: a module's first "
                 "pipelines on several threads may each compile it)");
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}
INSTANTIATE_TEST_SUITE_P(Threads, GraphCostWarmThreads, ::testing::Values(1u, 4u, 8u),
                         [](const auto& i) { return std::to_string(i.param); });

// 2560 x 1440 tells apart what the L4's two sizes could not (1080p to 4K: 4 times the pixels, 12 to 28 times the time
// in the texture cases, on the old machine of 2026-12-12): a cache-resident 1080p against a DRAM-bound 4K puts 1440p's
// working set, past the L4's 48 MB L2, at 4K's rate per byte; what scales with the pixels puts it near 1080p's.
INSTANTIATE_TEST_SUITE_P(Sizes, GraphCost,
                         ::testing::Values(std::pair{1920u, 1080u}, std::pair{2560u, 1440u}, std::pair{3840u, 2160u}),
                         [](const auto& i) { return std::to_string(i.param.first) + "x" + std::to_string(i.param.second); });

}  // namespace
}  // namespace palladion::graph::check
