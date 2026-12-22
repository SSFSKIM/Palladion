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
//   warming   the class's whole set on a fresh device, each arm in a process of its own (the script's launches), cold
//             by a salt in the code (salt.h) where its name says so: Pipelines::warm with the layer's cache off; the
//             layer's persistent cache on, in a first process with an empty directory, a second, and a fresh one after
//             both exited, the three on one salt (GraphCostWarmCache); the set created on 1, 4 and 8 threads
//             (GraphCostWarmThreads); unsalted, the shipped code as earlier processes may have compiled it; on the L4,
//             with the driver's disk cache off and on. Each line: modules, pipelines, the time, the code and the
//             caches; then every pipeline dispatched by the job's runs and the coverage runs, and their digest
//   judge     no kind of part 1 is judged (no GPU-sized work before N2's M5), so there is no judge time to count here;
//             M4's pool kind brings it
#include <gtest/gtest.h>
#ifdef PLD_GRAPH_COST_COLD
#include <CoreFoundation/CoreFoundation.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/param.h>
#include <unistd.h>
#endif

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
#include <tuple>
#include <type_traits>
#include <variant>
#include <vector>

#include "arms.h"
#include "kinds.h"
#include "graph_open.h"
#include "take.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_graph_control_shaders.h"
#include "palladion/shaders/pld_graph_hw_shaders.h"
#include "palladion/shaders/pld_graph_shaders.h"
#include "pushes.h"
#include "salt.h"
#ifdef __APPLE__
#include "library_from_data.h"
#include "text_to_library.h"
#endif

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

/// Runs the graph once: the nanoseconds between its first and last Timestamp pass, per kernel (over kReps), judged
/// (take.h, stampInterval), or why there are none. `waits`: the rounds its admission and placement waited for room.
Measured<double> time_graph_once(gpu::Device& d, const gpu::PassGraph& g, const Recorder& rec,
                                 const std::function<void(gpu::Frame&)>& stream, std::uint64_t& waits) {
  using M = Measured<double>;
  Admitted adm = admitWaiting(d, d.frameBudget(), d.need(g), "the cost graph");
  waits = adm.waits;
  if (!adm.frame) return M::failed(adm.error);
  std::shared_ptr<gpu::Frame> f = adm.frame;
  std::shared_ptr<gpu::Recording> r;
  struct LetGo {
    std::shared_ptr<gpu::Recording>& r;
    std::shared_ptr<gpu::Frame>& f;
    ~LetGo() {
      r.reset();
      if (f) f->release();
    }
  } let_go{r, f};
  if (stream) stream(*f);
  const Readmit again{&d.frameBudget(), d.need(g), nullptr, stream};
  Recorded recorded = recordWaiting(d, f, g, {}, {}, "the cost graph", &again);
  waits += recorded.waits;
  if (!recorded.rec) return M::failed(recorded.error);
  r = std::move(recorded.rec);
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
  if (!l->end()) return M::failed("the cost graph's list did not end: " + r->refusal());
  if (stamps.size() < 2) return M::failed("the cost graph has fewer than two Timestamp passes");
  const gpu::SegmentRef ref{r, 0};
  // A refused submission has no serial (0): nothing to wait for, and the refusal named.
  const gpu::Serial serial = d.submit({&ref, 1});
  if (!serial) return M::failed("the cost graph's segment was not submitted: " + r->refusal());
  try {
    d.wait(serial);
  } catch (const gpu::SubmissionFailed& e) {
    return M::failed(std::string("the cost graph's segment failed: ") + e.what());
  }
  const Measured<std::uint64_t> t = stampInterval("the cost graph", BracketKind::Work, r->timestamp(stamps.front()),
                                                  r->timestamp(stamps.back()), gpu::kTimestampNotYet);
  if (!t.value) return M::failed(t.error);
  return M::ok(double(*t.value) / kReps);
}

/// One timed sample of the graph (take.h): accepted, or failed by name; a sample that waited for room is void and
/// re-taken, and the voided count is printed beside the case's timing.
Taken<double> time_graph(gpu::Device& d, const gpu::PassGraph& g, const Recorder& rec,
                         const std::function<void(gpu::Frame&)>& stream = {}) {
  Taken<double> t = take<double>("graph-cost timed sample", [&](std::uint64_t& waits) {
    return time_graph_once(d, g, rec, stream, waits);
  });
  if (t.voided) {
    std::printf("graph-cost timed sample: %u voided (its admission or placement waited for room), re-taken\n", t.voided);
    std::fflush(stdout);
  }
  return t;
}

std::uint32_t groups(std::uint32_t n, std::uint32_t s) { return s ? (n + s - 1) / s : 0; }

/// The case's pipelines, each with its entry's threads per group (kinds.h's `threads`: the module's reflection).
/// A kernel case's pipelines, from the shipped modules only: a salted module (salt.h) adds a comparison per thread, so
/// a figure taken on one is not comparable with the shipped kernels'; it fails the case, and the modules a case used
/// are printed with its lines.
struct Pipes {
  gpu::Device& d;
  std::vector<std::shared_ptr<gpu::Pipeline>> made;
  std::map<const gpu::Pipeline*, Threads> threads_of;
  std::set<std::string> ids;
  ~Pipes() {
    std::string all;
    for (const std::string& i : ids) all += (all.empty() ? "" : ", ") + i;
    std::printf("graph-cost %s kernels' modules, the shipped code (none salted): %s\n", testkit::executor().c_str(),
                all.c_str());
    std::fflush(stdout);
  }
  gpu::Pipeline* get(const std::shared_ptr<const gpu::ShaderModule>& m, const std::string& entry) {
    EXPECT_TRUE(sentinels(m->spirv) == 0 && sentinels(m->msl) == 0 && m->id.find("~salt") == std::string::npos)
        << m->id << ": a kernel case on graph-cost's salted copy";
    ids.insert(m->id);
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

/// Times `a` and `b` alternately, kRounds each, and prints their medians, per repetition of the kernel. `bytes_a` and
/// `bytes_b`, a texel's bytes read plus written by one repetition of each side (from the formats: the case's reads and
/// writes as its passes declare them), give each side's bytes per repetition and the rate they imply.
void compare(gpu::Device& d, const char* what, const char* ra, const std::function<Taken<double>()>& a,
             const char* rb, const std::function<Taken<double>()>& b, std::uint32_t w, std::uint32_t h, double bytes_a,
             double bytes_b, const char* traffic) {
  // Only accepted samples enter the medians: a failed one fails the case by name, and nothing stands in for it.
  std::vector<double> ta, tb;
  for (std::uint32_t i = 0; i < kRounds; ++i) {
    for (auto [side, take_one, into] : {std::tuple{ra, &a, &ta}, std::tuple{rb, &b, &tb}}) {
      const Taken<double> t = (*take_one)();
      if (!t.value) {
        ADD_FAILURE() << what << " (" << side << "): " << t.error;
        return;
      }
      into->push_back(*t.value);
    }
  }
  std::sort(ta.begin(), ta.end());
  std::sort(tb.begin(), tb.end());
  const double ma = ta[ta.size() / 2], mb = tb[tb.size() / 2];
  const double na = bytes_a * w * h, nb = bytes_b * w * h;  // bytes per repetition; bytes per ns is GB/s
  std::printf("graph-cost %s %s %ux%u: %s %.1f us, %s %.1f us (%+.1f%%); bytes read and written per repetition "
              "(%s): %s %.1f MB, %.0f GB/s, %s %.1f MB, %.0f GB/s; %s; median of %u rounds, per repetition of %u\n",
              testkit::executor().c_str(), what, w, h, ra, ma / 1e3, rb, mb / 1e3, mb > 0 ? (ma / mb - 1) * 100 : 0.0,
              traffic, ra, na / 1e6, ma > 0 ? na / ma : 0.0, rb, nb / 1e6, mb > 0 ? nb / mb : 0.0,
              testkit::validationTag(d).c_str(), kRounds, kReps);
  EXPECT_GT(ma, 0) << what << ": no timestamps";
  EXPECT_GT(mb, 0) << what << ": no timestamps";
}

/// One kernel reading A and writing an output texture of `fmt`, kReps times, between two timestamps.
Taken<double> one_kernel(gpu::Device& d, Pipes& pipes, gpu::Pipeline* source, gpu::Pipeline* k, gpu::Format fmt, std::uint32_t w,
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
  gpu::DeviceOptions o_ = graphCheckOptions();                                        \
  PLD_GRAPH_OPEN(d, o_);                                                              \
  ASSERT_TRUE(testkit::unvalidated(*d));                                              \
  if (!d->facts().timestamps) GTEST_SKIP() << "the device reports no timestamps";     \
  const std::uint32_t w = GetParam().first, h = GetParam().second

TEST_P(GraphCost, ContractionPin) {
  PLD_COST_OPEN(d);
  {
    Pipes pp{*d, {}, {}, {}};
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
            "unpinned", [&] { return one_kernel(*d, pp, src, free, gpu::Format::RGBA32Float, w, h, push); }, w, h, 32,
            32, "RGBA32F read, RGBA32F written: 16 + 16 bytes a texel");
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

TEST_P(GraphCost, RoundingInTheKernel) {
  PLD_COST_OPEN(d);
  {
    Pipes pp{*d, {}, {}, {}};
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
      const double out = form == "h16" ? 8 : 4;
      const std::string traffic = "RGBA32F read, " + std::string(form == "h16" ? "RGBA16F" : "RGBA8") +
                                  " written: 16 + " + std::to_string(int(out)) + " bytes a texel";
      compare(*d, ("rounding (g.mad." + form + ")").c_str(), "rounded",
              [&] { return one_kernel(*d, pp, src, rounded, fmt, w, h, push); }, "store-converted",
              [&] { return one_kernel(*d, pp, src, raw, fmt, w, h, push); }, w, h, 16 + out, 16 + out, traffic.c_str());
      gpu::Pipeline* hw = pp.get(palladion::graph::hw::cost_hw(), "csMadHw_" + form);
      compare(*d, ("hardware rounding (g.mad." + form + ")").c_str(), "rounded",
              [&] { return one_kernel(*d, pp, src, rounded, fmt, w, h, push); }, "hardware pack",
              [&] { return one_kernel(*d, pp, src, hw, fmt, w, h, push); }, w, h, 16 + out, 16 + out, traffic.c_str());
    }
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

TEST_P(GraphCost, ParamsInThePushedBlockOrATexture) {
  PLD_COST_OPEN(d);
  {
    Pipes pp{*d, {}, {}, {}};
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
    const auto in_texture = [&]() -> Taken<double> {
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
            auto s = f.stream(g.slots[stream].key, 32).bytes;
            if (s.size() >= 32) std::memcpy(s.data(), &tp, 32);
          });
    };
    compare(*d, "params (frame effect)", "pushed", in_push, "from a texture", in_texture, w, h, 24, 24,
            "RGBA32F read, RGBA16F written: 16 + 8 bytes a texel; the texture side also reads its 32-byte params, not "
            "counted");
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

TEST_P(GraphCost, SeparatePackageKernelOrSpecialised) {
  PLD_COST_OPEN(d);
  {
    Pipes pp{*d, {}, {}, {}};
    gpu::Pipeline* src = pp.get(sh::kinds(), "csSource");
    gpu::Pipeline* effect = pp.get(sh::pkg_effect(), "csFrameEffect");
    gpu::Pipeline* encode = pp.get(sh::kinds(), "csToBytes");
    gpu::Pipeline* fused = pp.get(sh::effect_encode(), "csEffectEncode");
    const TintParams tp{{0.75f, 0.5f, 0.9f, 1.1f}, {0.125f, 0.03f, 0.2f, -0.05f}};
    const std::uint32_t n = w * h;
    const std::vector<RecordRange> ranges =
        record_ranges(n, std::min(pp.line_threads(encode), pp.line_threads(fused)), d->facts().limits.maxDispatch[0]);
    ASSERT_FALSE(ranges.empty()) << "no dispatch of " << n << " records (an entry is not one-dimensional)";
    const auto run = [&](bool separate) -> Taken<double> {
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
            [&] { return run(false); }, w, h, 48, 32,
            "separate: RGBA32F read, RGBA16F written, read again, 16-byte records written, 16 + 8 + 8 + 16 bytes a "
            "texel; specialised: RGBA32F read, 16-byte records written, 16 + 16");
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// ---- Warming --------------------------------------------------------------------------------------------------------
// Each arm runs in a process of its own (run_graph_check.sh launches it, under the same lock and pid rules), so no arm
// inherits another's compiled state inside a process; what carries over between processes is a cache on disk:
//  - the system's or driver's: Apple's Metal shader cache, which persists across processes and has no switch (Apple's
//    "Build GPU binaries with Metal", WWDC20), and NVIDIA's shader disk cache, which the script switches off or on in
//    PALLADION_GRAPH_COST_DRIVER_CACHE (its directory one of the job's own, reported empty or not after each launch);
//  - the layer's persistent cache (DeviceOptions::pipelineCache): a directory the script makes empty and names in
//    PALLADION_GRAPH_COST_PIPELINE_CACHE, for the three launches of GraphCostWarmCache; off in every other arm.
// So a cold arm compiles code no cache has held: the salted copy of the class (salt.h), with the salt the script drew
// for the arm in PALLADION_GRAPH_COST_SALT (PALLADION_GRAPH_COST_SALT_USE "new" for its first process, "again" for a
// later process of the same arm). Without a salt an arm warms the shipped modules, which earlier processes on the
// machine may have compiled. Patching the salt in is outside the timed creation; compiling the patched text is inside.
// The kernels' cases (GraphCost above) take the shipped modules, never the copy. Every arm then runs the job and the
// coverage runs (arms.h) through the pipelines it holds, and fails unless each one was
// dispatched with no error; its line gives the digest of what they wrote, which the script requires equal across arms.

/// What the script says of the driver's cache for this process.
#ifdef PLD_GRAPH_COST_COLD
// graph-cost-coldcache, the archive arm's binary: graph-cost's cases linked once more with an Info.plist section whose
// bundle identifier gives Apple's shader cache a folder of this binary's own under the user's cache directory, which
// the script empties (its checked delete) before each process of the arm. Read back here, not assumed: the identifier
// the process runs under, and the files under the entries of Apple's cache it holds open, each printed relative to the
// cache directory (no path naming the user reaches a log).
/// The user's cache directory as confstr gives it, resolved physically once (F_GETPATH answers physical paths, under
/// /private/var on macOS where confstr says /var): every comparison and printed name uses this form.
std::string cache_dir() {
  char b[PATH_MAX];
  const std::size_t n = confstr(_CS_DARWIN_USER_CACHE_DIR, b, sizeof b);
  return n && n <= sizeof b ? physical(b) : std::string();
}
std::string bundle_identifier() {
  CFBundleRef b = CFBundleGetMainBundle();
  CFStringRef id = b ? CFBundleGetIdentifier(b) : nullptr;
  char out[256];
  return id && CFStringGetCString(id, out, sizeof out, kCFStringEncodingUTF8) ? std::string(out) : std::string();
}
/// Apple's cache entries the script names (PALLADION_GRAPH_COST_APPLE_PARTS), and the files of them this process holds
/// open (F_GETPATH over its descriptors), classified against the arm's folder (salt.h's apple_open).
struct AppleScan {
  std::vector<std::string> parts;
  std::string id;
  AppleOpen open;
  std::string error;
};
AppleScan apple_scan() {
  AppleScan s;
  s.parts = apple_parts(std::getenv("PALLADION_GRAPH_COST_APPLE_PARTS"), &s.error);
  s.id = bundle_identifier();
  const std::string dir = cache_dir();
  if (s.error.empty() && (dir.empty() || s.id.empty())) s.error = "the cache directory or the identifier is unknown";
  if (s.error.empty()) s.open = apple_open(dir, s.id, s.parts, open_files_containing("/"));
  return s;
}
/// Apple's cache files this process holds open in the arm's folder, relative to the cache directory.
std::string apple_cache_open() {
  const AppleScan s = apple_scan();
  if (!s.error.empty()) return "Apple's cache files open: unknown (" + s.error + ")";
  std::string out;
  for (const std::string& f : s.open.inside_files) out += (out.empty() ? "" : ", ") + f;
  return out.empty() ? "no file of Apple's cache open in the arm's folder" : "open: " + out;
}
/// Whether Apple's cache is this binary's alone: at least one file open under <cache dir>/<identifier>/com.apple.metal/
/// and no file open under any of the entries the script names anywhere else in the cache directory (the shared root's
/// same entries, another identifier's). `what` says how many under which entry.
/// One scan's verdicts: `alone` (no file open under the entries outside the arm's folder) and `shown` (at least one
/// open under its com.apple.metal), from the same snapshot of the descriptors.
struct Isolation {
  bool alone = false, shown = false;
  std::string what;
};
Isolation apple_isolation() {
  Isolation r;
  const AppleScan s = apple_scan();
  if (!s.error.empty()) {
    r.what = s.error;
    return r;
  }
  std::size_t inside = 0, metal = 0;
  std::string per;
  for (std::size_t i = 0; i < s.parts.size(); ++i) {
    inside += s.open.inside[i];
    if (s.parts[i] == "com.apple.metal") metal = s.open.inside[i];
    per += (per.empty() ? "" : ", ") + s.parts[i] + " " + std::to_string(s.open.inside[i]);
  }
  r.what = std::to_string(inside) + " Apple cache files open under <cache dir>/" + s.id + "/ (" + per + "), " +
           std::to_string(s.open.outside) + " under the same entries elsewhere in the cache directory" +
           (s.open.outside ? " (the first: " + s.open.first_outside + ")" : "");
  r.alone = s.open.outside == 0;
  r.shown = metal > 0;
  return r;
}
bool apple_cache_isolated(std::string& what) {
  const Isolation i = apple_isolation();
  what = i.what;
  return i.alone && i.shown;
}
#endif

std::string driver_cache() {
  const char* v = std::getenv("PALLADION_GRAPH_COST_DRIVER_CACHE");
  const std::string s = v ? v : "";
#ifdef PLD_GRAPH_COST_COLD
  if (testkit::executor() == "metal") {
    const char* size = std::getenv("MTL_SHADER_CACHE_SIZE");
    const char* archive = std::getenv("PALLADION_GRAPH_COST_APPLE_IDENTIFIER");
    return "Apple's shader cache in this binary's own folder (bundle identifier " + bundle_identifier() + "), " +
           (archive && *archive ? "emptied by the script before this process"
                                : "emptied by the script before the probe's first process and kept between its "
                                  "processes") +
           "; " + apple_cache_open() +
           (size && *size ? std::string("; MTL_SHADER_CACHE_SIZE ") + size +
                                " (undocumented: known from strings in the system's binaries and one third-party report)"
                          : std::string());
  }
#endif
  if (testkit::executor() == "metal")
    return "Apple's system shader cache not switched off (it has no switch; it persists across processes)";
  if (s == "off") return "driver's disk cache switched off (its directory's state after the run: the script's line)";
  if (s == "on") return "driver's disk cache ON, in the job's own directory (the script's line: whether it was filled)";
  return "driver's cache state unknown";
}

/// The snapshot an arm warms and what its line says of the code: salted when the script drew a salt for the arm.
struct ArmWorld {
  std::shared_ptr<const RegistrySnapshot> registry;
  std::string code;
  std::string error;
  std::string text;  // text_note's, set by salted_count
};
ArmWorld arm_world() {
  const char* v = std::getenv("PALLADION_GRAPH_COST_SALT");
  const char* use = std::getenv("PALLADION_GRAPH_COST_SALT_USE");
  if ((!v || !*v) && use && *use) return {nullptr, "", "PALLADION_GRAPH_COST_SALT_USE names a salted arm with no salt", ""};
  if (!v || !*v)
    return {world(), "unsalted: the shipped modules' code, which an earlier process on this machine may have compiled", "", ""};
  char* end = nullptr;
  const unsigned long salt = std::strtoul(v, &end, 16);
  if (*end || salt > 0xFFFFFFFFul) return {nullptr, "", "PALLADION_GRAPH_COST_SALT is not a 32-bit hexadecimal salt", ""};
  ArmWorld a;
  a.registry = salted_world(std::uint32_t(salt), &a.error);
  char line[256];
  if (use && std::string(use) == "again")
    std::snprintf(line, sizeof line,
                  "salted 0x%08lx, as this arm's earlier process: the caches that process filled may hold its code", salt);
  else
    std::snprintf(line, sizeof line, "salted 0x%08lx, drawn for this arm of this run: no cache has held its code", salt);
  a.code = line;
  return a;
}

/// For an unsalted arm: whether its kernel text is the text cf709b7d1's run warmed (salt.h), so a first unsalted line
/// on a rebuilt binary says whether Apple's cache answers text it has seen from another binary.
std::string text_note(const std::vector<PipelineDecl>& decls, const ArmWorld& w) {
  if (w.registry != world()) return "";
  const std::uint64_t h = text_hash(decls);
  char line[200];
  std::snprintf(line, sizeof line, "; the shipped modules' text hash %016llx, %s cf709b7d1's build's", (unsigned long long)h,
                h == kShippedTextAtCf709b7d1 ? "the same as" : "NOT");
  return line;
}

/// How many of the declarations are from a salted module; a salted arm fails unless all are (salt.h's copy has only
/// compute entries, and cost_salt.py refuses any other stage).
std::size_t salted_count(const std::vector<PipelineDecl>& decls, ArmWorld& w) {
  w.text = text_note(decls, w);
  std::size_t n = 0;
  for (const PipelineDecl& p : decls)
    std::visit([&](const auto& x) { n += x.module->id.find("~salt") != std::string::npos ? 1 : 0; }, p);
  if (w.registry != world()) EXPECT_EQ(n, decls.size()) << "pipelines of a salted arm on unsalted code";
  return n;
}

/// One warming line, every arm's (N2's M3 adds its compile and pipeline-state timers here, with every arm at once).
void warming_line(const char* arm, gpu::Device& d, const ArmWorld& w, std::size_t modules, std::size_t pipelines,
                  double ms, std::size_t salted, const std::string& layer_cache, const std::string& note) {
  std::printf("graph-cost %s warming, %s: %zu modules, %zu pipelines created in %.1f ms (%.2f ms each); %s, %zu of "
              "%zu pipelines salted%s; layer cache %s; %s; %s; %s\n",
              testkit::executor().c_str(), arm, modules, pipelines, ms, pipelines ? ms / pipelines : 0.0,
              w.code.c_str(), salted, pipelines, w.text.c_str(), layer_cache.c_str(), driver_cache().c_str(),
              note.c_str(), testkit::validationTag(d).c_str());
  std::fflush(stdout);
}

/// Runs the job and the coverage runs through `set` and says what they dispatched; a pipeline no run dispatched, or a
/// run that failed, fails the case.
std::string dispatched(gpu::Device& d, const std::shared_ptr<const Pipelines>& set, const ArmWorld& w) {
  Exec ex;
  ex.device = &d;
  ex.pipelines = set;
  ex.kernels = true;
  ex.registry = w.registry;
  const Dispatched u = dispatch_every(ex);
  EXPECT_EQ(u.error, "");
  EXPECT_EQ(u.distinct, u.held) << "pipelines shared between entries of the set";
  std::string missing;
  for (const std::string& l : u.undispatched) missing += (missing.empty() ? "" : ", ") + l;
  EXPECT_TRUE(u.undispatched.empty()) << "pipelines no run dispatched: " << missing;
  char line[256];
  std::snprintf(line, sizeof line,
                "%zu distinct pipelines held, %zu dispatched with no error (%zu by the job's runs, the rest by the "
                "coverage runs); the first run %s; digest %016llx",
                u.distinct, u.by_all, u.by_job, u.first.text().c_str(), (unsigned long long)u.digest);
  return line;
}

double ms_since(std::chrono::steady_clock::time_point t0) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

/// A wall time of work that admits no frame (pipeline or library creation), as one take (take.h), so that every printed
/// figure is a take's: it asks for no room, so its waits are 0 and nothing voids it, and it is never re-taken (bound 0:
/// a second creation would be warm). `fn` does the work and answers its wall time, or its failure by name, every check
/// made inside it.
template <class M>
Taken<M> take_creation(const std::string& what, const std::function<Measured<M>()>& fn) {
  return take<M>(what, [&](std::uint64_t& waits) {
    waits = 0;  // no frame is admitted or recorded: there is no room to wait for
    return fn();
  }, 0);
}

/// Pipelines::warm of `w`'s registry on `d`, timed as a creation take.
struct Warmed {
  std::shared_ptr<const Pipelines> set;
  double ms = 0;
};
Taken<Warmed> warm_taken(const std::string& what, const ArmWorld& w, gpu::Device& d) {
  return take_creation<Warmed>(what, [&]() -> Measured<Warmed> {
    const auto t0 = std::chrono::steady_clock::now();
    std::string e;
    std::shared_ptr<const Pipelines> set = Pipelines::warm(*w.registry, d, nullptr, &e);
    const double ms = ms_since(t0);
    if (!set) return Measured<Warmed>::failed(what + ": " + e);
    if (!(ms > 0)) return Measured<Warmed>::failed(what + ": no positive wall time");
    return Measured<Warmed>::ok(Warmed{std::move(set), ms});
  });
}

/// A library step's result judged inside its creation take: its error, every module's library made, a positive wall time.
template <class L>
Measured<L> judged_libraries(L r, std::size_t modules, const std::string& what) {
  if (!r.error.empty()) return Measured<L>::failed(what + ": " + r.error);
  if (r.libraries != modules)
    return Measured<L>::failed(what + ": " + std::to_string(r.libraries) + " libraries for " + std::to_string(modules) +
                               " modules");
  if (!(r.ms > 0)) return Measured<L>::failed(what + ": no positive wall time");
  return Measured<L>::ok(std::move(r));
}

// Every pipeline of the class made once by Pipelines::warm, the layer's cache off, salted or not as the script says.
TEST(GraphCostWarm, PipelinesOfAClassAgainstWhatTheJobUses) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  ArmWorld w = arm_world();
  ASSERT_TRUE(w.registry) << w.error;
  PLD_GRAPH_OPEN(d, graphCheckOptions());
  ASSERT_TRUE(testkit::unvalidated(*d));
  {
    const std::vector<PipelineDecl> decls = warm_declarations(*w.registry, *d);
    const Taken<Warmed> warmed = warm_taken("Pipelines::warm of the class", w, *d);
    ASSERT_TRUE(warmed.value) << warmed.error;
    const std::shared_ptr<const Pipelines>& all = warmed.value->set;
    const double ms = warmed.value->ms;
#ifdef PLD_GRAPH_COST_COLD
    if (testkit::executor() == "metal") {
      // The eviction probe's processes: no file of Apple's cache open outside the probe's folder is required (the
      // small size must not reach the shared folder); none open inside it is a reading, not a failure (a size that
      // keeps nothing may leave nothing open), and the line says so.
      const Isolation iso = apple_isolation();
      EXPECT_TRUE(iso.alone) << "Apple's cache is not the probe's folder alone: " << iso.what;
      std::printf("graph-cost metal eviction probe: %s%s\n", iso.what.c_str(),
                  iso.shown || !iso.alone ? "" : "; no file open under the folder's com.apple.metal");
      std::fflush(stdout);
    }
#endif
    warming_line("Pipelines::warm of the class", *d, w, distinct_modules(decls), all->created(), ms,
                 salted_count(decls, w), "off", dispatched(*d, all, w));
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// Pipelines::warm with the layer's persistent cache on, in a directory the script made empty before the first of three
// processes; PALLADION_GRAPH_COST_LAUNCH says which this is (the script's order, not this case's guess), and the three
// share one salt. Found and missing are the device's own count of pipelines in and absent from the cache it opened with.
TEST(GraphCostWarmCache, PersistentCacheAcrossProcesses) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  const char* dir = std::getenv("PALLADION_GRAPH_COST_PIPELINE_CACHE");
  const char* launch = std::getenv("PALLADION_GRAPH_COST_LAUNCH");
  ASSERT_TRUE(dir && *dir && launch && *launch)
      << "the persistent-cache arm runs only as run_graph_check.sh launches it (its directory and which launch)";
  ArmWorld w = arm_world();
  ASSERT_TRUE(w.registry) << w.error;
  gpu::DeviceOptions o = graphCheckOptions();
  o.pipelineCache = dir;
  PLD_GRAPH_OPEN(d, o);
  ASSERT_TRUE(testkit::unvalidated(*d));
  {
    const std::vector<PipelineDecl> decls = warm_declarations(*w.registry, *d);
    const Taken<Warmed> warmed = warm_taken("Pipelines::warm, layer cache on", w, *d);
    ASSERT_TRUE(warmed.value) << warmed.error;
    const std::shared_ptr<const Pipelines>& all = warmed.value->set;
    const double ms = warmed.value->ms;
    // Read before the dispatches: what the warm found, not what running the job looked up.
    const testkit::CacheStats c = testkit::pipelineCacheStats(*d);
    // The label is the counts': an empty directory finds nothing, and every later process finds every pipeline. On
    // Vulkan a first process also finds each pipeline the declarations name again (the same module, entry and layout
    // as one made earlier in the process: the application cache holds the first by then); on Metal (whose counts are
    // archive lookups) it finds none, and a disagreement fails the case. On Vulkan any other count is a line that says
    // so, not a failure.
    const bool first = std::string(launch) == "first";
    const std::vector<RepeatedPipeline> again =
        first && testkit::executor() == "vulkan" ? repeated_pipelines(*w.registry, *d) : std::vector<RepeatedPipeline>{};
    const bool agree = first ? c.hits == again.size() && c.misses + again.size() == all->created()
                             : c.misses == 0 && c.hits == all->created();
    if (testkit::executor() == "metal") EXPECT_TRUE(agree) << "found " << c.hits << ", missing " << c.misses;
    std::string repeats;
    for (const RepeatedPipeline& r : again)
      repeats += (repeats.empty() ? "" : "; ") + r.again + " and " + r.first + " both " + module_stem(r.module) +
                 "::" + r.entry;
    const std::string found =
        std::to_string(c.hits) +
        (again.empty() ? ""
                       : std::string(" (") + (again.size() == 1 ? "a pipeline" : "pipelines") +
                             " the same as one made earlier in this process: " + repeats + ")");
    const std::string which = std::string(launch) == "first"    ? "layer cache on, first process (empty directory)"
                              : std::string(launch) == "second" ? "layer cache on, second process"
                              : std::string(launch) == "third"  ? "layer cache on, a fresh process after both exited"
                                                                : "layer cache on, launch unnamed";
    warming_line(which.c_str(), *d, w, distinct_modules(decls), all->created(), ms, salted_count(decls, w),
                 "on (found " + found + ", missing " + std::to_string(c.misses) +
                     (agree ? (again.empty() ? ", as the launch's name says)" : ", as expected)")
                            : ": NOT what the launch's name says)"),
                 dispatched(*d, all, w));
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

#ifdef PLD_GRAPH_COST_COLD
// The archive arm (graph-cost-coldcache only): Apple's cache empty, in two processes on one salt. The first with the
// layer's cache empty too (true cold); the second with the layer's cache the first filled and Apple's emptied again
// (what a kept or shipped archive alone buys on a first run after an OS update or on a fresh machine). An archive skips
// only the pipeline step: both halves still compile text to library (N2's timers will split the two). The process must
// run under the identifier the script expects, or the redirect did not happen and the case fails.
TEST(GraphCostColdCache, AppleCacheEmpty) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  const char* dir = std::getenv("PALLADION_GRAPH_COST_PIPELINE_CACHE");
  const char* launch = std::getenv("PALLADION_GRAPH_COST_LAUNCH");
  const char* expect = std::getenv("PALLADION_GRAPH_COST_APPLE_IDENTIFIER");
  ASSERT_TRUE(dir && *dir && launch && *launch && expect && *expect)
      << "the archive arm runs only as run_graph_check.sh launches it (its directories, which half, the identifier)";
  ASSERT_EQ(bundle_identifier(), expect) << "this process does not run under the arm's own bundle identifier";
  ArmWorld w = arm_world();
  ASSERT_TRUE(w.registry) << w.error;
  gpu::DeviceOptions o = graphCheckOptions();
  o.pipelineCache = dir;
  PLD_GRAPH_OPEN(d, o);
  ASSERT_TRUE(testkit::unvalidated(*d));
  {
    const std::vector<PipelineDecl> decls = warm_declarations(*w.registry, *d);
    const Taken<Warmed> warmed = warm_taken("Pipelines::warm, layer cache on", w, *d);
    ASSERT_TRUE(warmed.value) << warmed.error;
    const std::shared_ptr<const Pipelines>& all = warmed.value->set;
    const double ms = warmed.value->ms;
    // Apple's cache must be this binary's alone before anything else counts: the eviction probe's small cap is applied
    // only behind this (a cap honoured on the shared folder would trim every unbundled program's cache).
    std::string isolated;
    EXPECT_TRUE(apple_cache_isolated(isolated)) << "Apple's cache is not the arm's alone: " << isolated;
    std::printf("graph-cost metal archive arm, %s process: %s\n", launch, isolated.c_str());
    std::fflush(stdout);
    const testkit::CacheStats c = testkit::pipelineCacheStats(*d);
    // The label is the counts': the first half finds nothing in the layer's archive, the second finds every pipeline
    // there (a second half that could not load the archive would compile cold and must not pass as the archive's).
    if (std::string(launch) == "first")
      EXPECT_TRUE(c.hits == 0 && c.misses == all->created()) << "found " << c.hits << ", missing " << c.misses;
    else
      EXPECT_TRUE(c.misses == 0 && c.hits == all->created()) << "found " << c.hits << ", missing " << c.misses;
    const char* parts = std::getenv("PALLADION_GRAPH_COST_APPLE_PARTS");
    const std::string emptied = std::string("its folder and every entry of it (") + (parts ? parts : "") +
                                ") removed by the script before this process";
    const std::string which = std::string(launch) == "first"
                                  ? "Apple's cache empty, " + emptied + ", layer cache empty (true cold)"
                                  : "Apple's cache empty again, " + emptied +
                                        ", layer cache full (what the archive alone buys; it skips only the pipeline "
                                        "step: the text-to-library step, the front end's module build included, is "
                                        "paid here too)";
    warming_line(which.c_str(), *d, w, distinct_modules(decls), all->created(), ms, salted_count(decls, w),
                 "on (found " + std::to_string(c.hits) + ", missing " + std::to_string(c.misses) + ")",
                 dispatched(*d, all, w));
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}
#endif

#ifdef __APPLE__
// The text-to-library step alone (text_to_library.h), Metal only: the twelve salted modules' Metal text compiled into
// libraries directly, in a process of its own on a salt of its own, timed alone. Beside the salted caches-off whole it
// gives the split of the front ends against the pipeline builds, which N2's own timers will replace. In graph-cost it
// runs in Apple's shared cache folder; in graph-cost-coldcache, in the archive arm's folder the script emptied first,
// so the front end's module is built there and the figure against the shared folder's bounds what that build costs.
TEST(GraphCostText, MetalTextToLibraryAlone) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  validateFramePoolOverride();  // its device is Metal's own (text_to_library.h), with no frame pool to pin
  ASSERT_EQ(testkit::executor(), "metal") << "the text-to-library step alone is Metal's (the script launches it there)";
  const char* v = std::getenv("PALLADION_GRAPH_COST_SALT");
  ASSERT_TRUE(v && *v) << "the text-to-library step alone runs on a salt the script draws for it";
  ArmWorld w = arm_world();
  ASSERT_TRUE(w.registry) << w.error;
  std::string e;
  const auto mods = salted_modules(std::uint32_t(std::strtoul(v, nullptr, 16)), &e);
  ASSERT_EQ(mods.size(), 12u) << e;
#ifdef PLD_GRAPH_COST_COLD
  // Scanned while the compiler and the libraries are alive. No file of Apple's cache open elsewhere is required; one
  // open under the arm's com.apple.metal is what shows the step used the arm's folder, and without it the line says
  // the folder's use is unproven rather than claiming it.
  Isolation iso;
  const Taken<TextToLibrary> lib = take_creation<TextToLibrary>("text to library", [&]() -> Measured<TextToLibrary> {
    return judged_libraries(text_to_library(mods, [&] { iso = apple_isolation(); }), mods.size(), "text to library");
  });
  ASSERT_TRUE(lib.value) << lib.error;
  const TextToLibrary& r = *lib.value;
  EXPECT_TRUE(iso.alone) << "Apple's cache is not the arm's alone: " << iso.what;
  const char* parts = std::getenv("PALLADION_GRAPH_COST_APPLE_PARTS");
  const std::string where = "in the archive arm's folder, every entry of it (" + std::string(parts ? parts : "") +
                            ") removed by the script before this process; " + iso.what +
                            (iso.shown || !iso.alone ? "" : "; that this step used the arm's folder is UNPROVEN (no file open under its "
                                          "com.apple.metal)");
#else
  const Taken<TextToLibrary> lib = take_creation<TextToLibrary>("text to library", [&]() -> Measured<TextToLibrary> {
    return judged_libraries(text_to_library(mods), mods.size(), "text to library");
  });
  ASSERT_TRUE(lib.value) << lib.error;
  const TextToLibrary& r = *lib.value;
  const std::string where = "in Apple's shared cache folder, where earlier processes on this machine left the front "
                            "end's precompiled module";
#endif
  std::printf("graph-cost metal text to library alone: %zu modules' Metal text compiled to %zu libraries in %.1f ms "
              "(%.2f ms each); %s; through an MTL4Compiler and a device of its own, the layer's options mirrored "
              "(MTLCompileOptions mathMode MTLMathModeSafe, preserveInvariance YES; each library named by its module "
              "id), sharing nothing with the layer's memo, no pipeline made; %s\n",
              mods.size(), r.libraries, r.ms, mods.empty() ? 0.0 : r.ms / mods.size(), w.code.c_str(), where.c_str());
  std::fflush(stdout);
}
#endif

// graph-cost's writer for the offline compile (run_graph_check.sh, both modes): the twelve salted modules' Metal text,
// salted by PALLADION_GRAPH_COST_SALT, each to <PALLADION_GRAPH_COST_MSL_DIR>/<stem>.metal, from which the script
// compiles the libraries the offline arm and graph-check's validated meeting load. No device is opened. Outside the
// script (no directory named) it has nothing to do and skips.
TEST(GraphCostMsl, WriteSaltedModules) {
  const char* dir = std::getenv("PALLADION_GRAPH_COST_MSL_DIR");
  const char* v = std::getenv("PALLADION_GRAPH_COST_SALT");
  if (!dir || !*dir) GTEST_SKIP() << "run_graph_check.sh names the directory the Metal text is written to";
  ASSERT_TRUE(v && *v) << "the writer writes the modules for the salt the script hands it";
  const std::uint32_t salt = std::uint32_t(std::strtoul(v, nullptr, 16));
  std::string e;
  const auto mods = salted_modules(salt, &e);
  ASSERT_EQ(mods.size(), 12u) << e;
  ASSERT_TRUE(write_msl(dir, mods, &e)) << e;
  std::printf("graph-cost metal text written: %zu salted modules' Metal text, salt 0x%08x, one file each\n", mods.size(),
              salt);
}

#ifdef __APPLE__
// The offline route's runtime part (library_from_data.h), Metal only: the twelve salted modules' metallibs, compiled by
// run_graph_check.sh ahead of this process from what the writer above wrote for the same salt, loaded with
// newLibraryWithData: on a device of the case's own, in a process of its own, timed alone. Beside the text-to-library
// step it says what loading compiled libraries costs in place of compiling text; the compile itself is the script's
// line (paid at build).
TEST(GraphCostOffline, MetalLibraryFromData) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  validateFramePoolOverride();  // its device is Metal's own (library_from_data.h), with no frame pool to pin
  ASSERT_EQ(testkit::executor(), "metal") << "the load from data is Metal's (the script launches it there)";
  const char* dir = std::getenv("PALLADION_GRAPH_COST_METALLIB_DIR");
  const char* v = std::getenv("PALLADION_GRAPH_COST_SALT");
  ASSERT_TRUE(dir && *dir && v && *v) << "the load from data runs on the libraries and the salt the script hands it";
  ArmWorld w = arm_world();
  ASSERT_TRUE(w.registry) << w.error;
  std::string e;
  const auto mods = salted_modules(std::uint32_t(std::strtoul(v, nullptr, 16)), &e);
  ASSERT_EQ(mods.size(), 12u) << e;
  const auto bytes = read_metallibs(dir, mods, &e);
  ASSERT_EQ(bytes.size(), mods.size()) << e;
  std::size_t total = 0;
  for (const auto& b : bytes) total += b.size();
  const Taken<DataToLibrary> lib = take_creation<DataToLibrary>("library from data", [&]() -> Measured<DataToLibrary> {
    return judged_libraries(data_to_library(mods, bytes), mods.size(), "library from data");
  });
  ASSERT_TRUE(lib.value) << lib.error;
  const DataToLibrary& r = *lib.value;
  std::printf("graph-cost metal library from data: %zu modules' metallibs (%zu KB, compiled by the job before this "
              "process) loaded into %zu libraries in %.1f ms (%.2f ms each), every entry present; newLibraryWithData: "
              "on a device of its own, sharing nothing with the layer's memo, no pipeline made; %s\n",
              mods.size(), (total + 1023) / 1024, r.libraries, r.ms, mods.empty() ? 0.0 : r.ms / mods.size(),
              w.code.c_str());
  std::fflush(stdout);
}
#endif

// The threaded arm: the same set as Pipelines::warm makes, each pipeline created from its declaration through the
// device's public calls, by a pool of threads taking the next declaration in turn, the layer's cache off. A
// measurement, not a change to Pipelines::warm (whose serial loop is the arm above). One thread count per process.
// The pool's pipelines are in no set a run can take them from, so they are counted (distinct, none refused); then the
// same snapshot is warmed once more in this process and that set is dispatched, which shows the modules the pool
// compiled run, and its time is what a warm costs after the pool.
class GraphCostWarmThreads : public ::testing::TestWithParam<std::uint32_t> {};
TEST_P(GraphCostWarmThreads, TheClassOnAPoolOfThreads) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  ArmWorld w = arm_world();
  ASSERT_TRUE(w.registry) << w.error;
  PLD_GRAPH_OPEN(d, graphCheckOptions());
  ASSERT_TRUE(testkit::unvalidated(*d));
  {
    const std::uint32_t threads = GetParam();
    const std::vector<PipelineDecl> decls = warm_declarations(*w.registry, *d);
    // salt.h: the pool graph-check meets under validation; its wall time a creation take, its checks inside it.
    const Taken<Pool> pooled = take_creation<Pool>("the pool of threads", [&]() -> Measured<Pool> {
      Pool p = create_on_pool(*d, decls, threads);
      if (p.refused)
        return Measured<Pool>::failed("the pool: " + std::to_string(p.refused) + " pipelines the device refused");
      if (p.distinct != decls.size())
        return Measured<Pool>::failed("the pool: " + std::to_string(p.distinct) + " distinct pipelines for " +
                                      std::to_string(decls.size()) + " declarations (one handed out twice)");
      if (!(p.ms > 0)) return Measured<Pool>::failed("the pool: no positive wall time");
      return Measured<Pool>::ok(std::move(p));
    });
    ASSERT_TRUE(pooled.value) << pooled.error;
    const Pool& pool = *pooled.value;
    const double ms = pool.ms;
    const Taken<Warmed> warmed = warm_taken("the same snapshot warmed again", w, *d);
    ASSERT_TRUE(warmed.value) << warmed.error;
    const std::shared_ptr<const Pipelines>& again = warmed.value->set;
    const double again_ms = warmed.value->ms;
    const std::string arm = "on " + std::to_string(threads) + (threads == 1 ? " thread" : " threads");
    char after[160];
    std::snprintf(after, sizeof after, "the same snapshot warmed again in this process took %.1f ms, and of that set ",
                  again_ms);
    // How many module compiles the pool made is not counted here (N2's timers will): on Metal the layer's memo
    // checks under its lock and compiles outside it, so the count lies between the modules and the pipelines.
    const std::size_t modules = distinct_modules(decls);
    const std::string compiles =
        testkit::executor() == "metal"
            ? "module compiles: unknown, between " + std::to_string(modules) + " and " +
                  std::to_string(decls.size()) + ": the layer's memo checks under its lock and compiles outside it"
            : std::string("module compiles: unknown");
    warming_line(arm.c_str(), *d, w, modules, pool.distinct, ms, salted_count(decls, w), "off",
                 compiles + "; the pool's own pipelines are not dispatched: " + std::string(after) +
                     dispatched(*d, again, w));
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
