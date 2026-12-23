// pld-exprnodes-check: engine.expr_surface's identity harness (D19, D21's forced cut, the negative controls). On a GPU it
// compares, word by word and region by region (A, F, I, S, by the layout header), each surface's streams, cut out of its
// group's product where groups.h places them, with today's Prepass output buffer (offset 0 to Outputs::bytes(), no
// derivative stream) for the same surface, grid and leaves alone, under each evaluator, on the same physical device; on
// the trace device (PALLADION_GPU_EXECUTOR=trace-apple / trace-vulkan) it runs the node's whole flow and compares nothing
// (no kernel runs there).
//
// Corpus: the graphs of cpp/render/expr/tests/ (fixtures.h), one frame per surface at its own steps, plus one package of
// the two output orders of one graph and one frame of many surfaces (many_surfaces); and every KernelGeometry of every
// frame of each package in PLD_EXPRNODES_PACKAGES ("<scene.pldn>[,...]", expr_surface built by the examples script),
// under each shutter-step count of PLD_EXPRNODES_STEPS ("1,8"). PLD_EXPRNODES_EVALUATORS picks the evaluators
// ("tape,kernel"). PLD_EXPRNODES_FRAMES picks the packages' frames:
// - "all" (the default): every frame (the identity arms, run without validation once the covering battery passed);
// - "cover": the covering subset (the validated battery): the first frame, the middle frame and the first frame of each
//   distinct shape signature. A signature is what decides the dispatches `record` makes: per group and surface its units
//   and steps, its kernel and its output order; the evaluator is the arm's.
// Arms, each its own test: identity (uncut), the forced cut (the finest chunk on every pass), the straddling cut (chunks
// of 7 units across a step's main and seam units, its steps and the surfaces), the fold, reuse across frames with the two
// output orders, and one negative control per region (A, F, I, S; Tape), each of which must differ in its own region and
// nowhere else. Lines on stdout, each flushed: per entry, the surfaces, steps and regions compared against what its
// descriptions say, and the words that differ per region; the first mismatches; the validation as the device reads it;
// the warm cost per structure under Kernel.
// Run through cpp/gpu/testkit/run_battery.sh (one process per executor), as overlay2d's check is.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

#include "fixtures.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/expr/prepass.h"
#include "palladion/rhi/rhi.h"
#include "palladion/rhi/vulkan/sync_trace.h"
#include "palladion/scene/frame_program.h"
#include "palladion/shaders/pld_exprnodes_control_shaders.h"

namespace palladion::render::exprnodes::test {
namespace {

using namespace graph;
namespace tk = gpu::testkit;
using Clock = std::chrono::steady_clock;
double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

std::vector<std::string> split(const char* v, char sep, const char* fallback) {
  std::vector<std::string> out;
  std::stringstream ss(v && *v ? v : fallback);
  for (std::string t; std::getline(ss, t, sep);)
    if (!t.empty()) out.push_back(t);
  return out;
}

std::vector<Evaluator> evaluators() {
  std::vector<Evaluator> out;
  for (const std::string& e : split(std::getenv("PLD_EXPRNODES_EVALUATORS"), ',', "tape,kernel")) {
    if (e == "tape") out.push_back(Evaluator::Tape);
    else if (e == "kernel") out.push_back(Evaluator::Kernel);
    else ADD_FAILURE() << "PLD_EXPRNODES_EVALUATORS names tape and kernel, not " << e;
  }
  return out;
}
const char* name(Evaluator e) { return e == Evaluator::Tape ? "tape" : "kernel"; }

/// Today's Prepass on cpp/rhi, on the executor's physical device (the oracle; only this harness links it).
class Oracle {
 public:
  static std::unique_ptr<Oracle> open(const std::string& executor, bool validation, std::string& why) {
    rhi::DeviceOptions o;
    o.validation = validation;
    o.onError = [](const char* m) { std::fprintf(stderr, "oracle backend error: %s\n", m); };
    if (executor == "lavapipe") o.adapter = "llvmpipe";
    const rhi::Backend b = executor == "metal" ? rhi::Backend::Metal : rhi::Backend::Vulkan;
    auto dev = rhi::createDevice(b, o);
    if (!dev) {
      why = std::string("no cpp/rhi ") + rhi::backendName(b) + " device";
      return nullptr;
    }
    auto out = std::unique_ptr<Oracle>(new Oracle);
    out->dev_ = std::move(dev);
    out->vulkan_ = b == rhi::Backend::Vulkan;
    for (Evaluator e : {Evaluator::Tape, Evaluator::Kernel}) {
      expr::PrepassOptions po;
      po.evaluator = e == Evaluator::Tape ? expr::Evaluator::Tape : expr::Evaluator::Kernel;
      out->pp_[int(e)] = expr::Prepass::create(*out->dev_, po, why);
      if (!out->pp_[int(e)]) return nullptr;
    }
    return out;
  }
  std::uint32_t errors() const { return dev_->errorCount(); }
  /// Surfaces run so far, and (Vulkan) the validation reports cpp/rhi counted and did not take as errors, per pass
  /// label: in-pass reports on the output buffer today's fix-up and flags passes name race-free (prepass.cpp, the seam's
  /// dispatches beside each pass's main one). Only today's passes carry the label; the node's (cpp/gpu) never do.
  std::uint64_t runs() const { return runs_; }
  std::map<std::string, std::uint32_t> exempted() const {
    return vulkan_ ? rhi::vulkan::exemptedReports(*dev_) : std::map<std::string, std::uint32_t>{};
  }

  /// Today's output buffer for a surface of `graph` on `grid` with `leaves`, without the derivative stream.
  std::vector<std::uint32_t> run(Evaluator e, const eval::Graph& graph, std::span<const std::uint32_t> outputs,
                                 const expr::Grid& grid, std::span<const float> leaves, std::string& error) {
    expr::Prepass& pp = *pp_[int(e)];
    ++runs_;
    auto s = pp.prepare(graph, outputs, 2, error);
    if (!s) return {};
    rhi::CommandEncoder* enc = dev_->beginCommands();
    const expr::Outputs o = pp.record(*enc, *s, grid, leaves);
    if (!o.buffer) {
      error = o.error;
      dev_->wait(dev_->submit(enc));
      return {};
    }
    rhi::Buffer* rb = dev_->createBuffer({o.bytes(), rhi::kBufReadback | rhi::kBufCopyDst, "oracle.expr"});
    enc->copyBufferToBuffer(o.buffer, 0, rb, 0, o.bytes());
    dev_->wait(dev_->submit(enc));
    std::vector<std::uint32_t> w(o.bytes() / 4);
    std::memcpy(w.data(), dev_->mapRead(rb), o.bytes());
    dev_->destroy(rb);
    return w;
  }

 private:
  Oracle() = default;
  std::unique_ptr<rhi::Device> dev_;
  std::unique_ptr<expr::Prepass> pp_[2];
  bool vulkan_ = false;
  std::uint64_t runs_ = 0;
};

// The oracle lives from its first use to the end of RUN_ALL_TESTS, released by a global environment: never by static
// destruction, which runs after a Vulkan validation layer's own statics are gone (a cpp/rhi device destroyed there
// aborted the process at exit on KosmicKrisp).
std::unique_ptr<Oracle> g_oracle;
bool g_oracle_tried = false;

struct ReleaseTheOracle : ::testing::Environment {
  void TearDown() override { g_oracle.reset(); }
};
[[maybe_unused]] ::testing::Environment* const g_release_the_oracle =
    ::testing::AddGlobalTestEnvironment(new ReleaseTheOracle);

Oracle* oracle() {
  std::unique_ptr<Oracle>& o = g_oracle;
  bool& tried = g_oracle_tried;
  if (!tried) {
    tried = true;
    // The reference is today's Prepass on the same physical device, always: there is no other (no determinism
    // fallback), so an oracle that cannot open fails the run. The trace device runs no kernel and compares nothing.
    const std::string ex = tk::executor();
    if (ex.rfind("trace", 0) != 0) {
      std::string why;
      o = Oracle::open(ex, tk::options().validation, why);
      if (!o) ADD_FAILURE() << "the oracle: " << why;
      std::printf("{\"reference\": \"%s\", \"executor\": \"%s\"}\n",
                  o ? "today's Prepass (cpp/rhi) on the same device" : "none: the oracle did not open (a failure)",
                  ex.c_str());
    } else {
      std::printf("{\"reference\": \"none: the trace device runs no kernel\", \"executor\": \"%s\"}\n", ex.c_str());
    }
    std::fflush(stdout);
  }
  return o.get();
}

/// Words that differ per region: A (the draw stream), F (flags), I (the index stream), S (seam words), and the first
/// mismatches.
/// Of the largest coordinate a surface has: a quarter of a pixel, of a surface that fills a frame of 1,024.
constexpr float kRounding = 0x1p-12f;

struct Diff {
  std::uint64_t a = 0, f = 0, i = 0, s = 0, length = 0;
  std::uint64_t moved = 0;  // of `a`, the positions further off than kRounding
  std::vector<std::string> first;
  /// What must be 0 where `ev` ran. Neither SPIR-V module forbids a driver to fuse a multiply and an add, and KosmicKrisp
  /// chooses otherwise in the node's kernel than in today's, whose arithmetic is the same (kernels_test.cpp): there a
  /// position is today's but for rounding, and a normal, which is worth nothing where the tangents nearly cancel, is
  /// counted in the report alone. Everything that says which triangles there are is exact, as it is everywhere.
  std::uint64_t faults(Evaluator ev) const {
    const bool rounds = ev == Evaluator::Kernel && tk::executor() == "kosmickrisp";
    return (rounds ? moved : a) + f + i + s + length;
  }
  void add(const Diff& d) {
    a += d.a, f += d.f, i += d.i, s += d.s, length += d.length, moved += d.moved;
    for (const auto& x : d.first)
      if (first.size() < 8) first.push_back(x);
  }
};

Diff compare(const StreamsLayout& l, std::span<const std::uint32_t> got, const std::vector<std::uint32_t>& want,
             const std::string& what) {
  Diff d;
  if (got.size() * 4 != l.bytes() || want.size() * 4 != l.bytes()) {
    d.length = 1;
    d.first.push_back(what + ": lengths " + std::to_string(got.size() * 4) + " and " + std::to_string(want.size() * 4) +
                      " bytes, the layout's " + std::to_string(l.bytes()));
    return d;
  }
  const auto position = [&](std::size_t w) { return w * 4 < l.draw_bytes() && w % expr::abi::kStreamFloats < 3; };
  float extent = 0;
  for (std::size_t w = 0; w < want.size(); ++w)
    if (const float v = position(w) ? std::abs(std::bit_cast<float>(want[w])) : 0; std::isfinite(v)) extent = std::max(extent, v);
  for (std::size_t w = 0; w < got.size(); ++w) {
    if (got[w] == want[w]) continue;
    if (position(w) && !(std::abs(std::bit_cast<float>(got[w]) - std::bit_cast<float>(want[w])) <= kRounding * extent)) ++d.moved;
    const std::uint64_t b = std::uint64_t(w) * 4;
    char region = b < l.draw_bytes() ? 'A' : b < l.index_offset(0) ? 'F' : b < l.seam_offset(0) ? 'I' : 'S';
    ++(region == 'A' ? d.a : region == 'F' ? d.f : region == 'I' ? d.i : d.s);
    if (d.first.size() < 4) {
      char buf[160];
      std::snprintf(buf, sizeof buf, ": region %c word %zu: node 0x%08x, today 0x%08x", region, w, got[w], want[w]);
      d.first.push_back(what + buf);
    }
  }
  return d;
}

void say_validation(gpu::Device& d) {
  static std::once_flag once;
  std::call_once(once, [&] {
    const gpu::ValidationState v = d.validationState();
    std::printf("[exprnodes] validation as the device reads it: api %d, shader %d (%s); asked %d\n", int(v.api),
                int(v.shader), v.detail.c_str(), int(tk::options().validation));
    std::fflush(stdout);
  });
}

/// One entry of the corpus: frames, each with its own steps, sharing resources and a package.
struct Entry {
  std::string name;
  std::vector<std::shared_ptr<const scene::FrameDescription>> frames;
  std::vector<std::uint32_t> pick;
  std::uint32_t steps = 1;
  std::shared_ptr<Resources> res;          // fixtures' resources
  regions::ResourceFn fn;                  // the resources by hash
  std::shared_ptr<const void> keep;        // what the descriptions pin (an opened scene)
  std::shared_ptr<const Package> package;  // opened over every frame's surfaces
  std::map<ir::Hash, std::shared_ptr<const eval::Graph>> graphs;  // the oracle's graphs, by resource
};

std::shared_ptr<const eval::Graph> graph_of(Entry& e, const ir::Hash& h) {
  auto it = e.graphs.find(h);
  if (it != e.graphs.end()) return it->second;
  const auto bytes = e.fn(h);
  std::shared_ptr<const eval::Graph> g;
  if (!bytes.empty()) {
    flatbuffers::Verifier v(bytes.data(), bytes.size());
    if (v.VerifyBuffer<schema::ExprGraph>(nullptr))
      g = std::make_shared<const eval::Graph>(eval::from_schema(flatbuffers::GetRoot<schema::ExprGraph>(bytes.data())));
  }
  return e.graphs[h] = g;
}

/// The registry of an arm: the Tape evaluator, or the entry's package's Kernel evaluator through the hook.
std::shared_ptr<const RegistrySnapshot> registry_for(Evaluator ev, const Entry& e, const Options& o) {
  return ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(e.package, o);
}

/// A frame's shape signature (the file's comment).
std::string signature(const Entry& e, std::uint32_t frame) {
  std::ostringstream out;
  const auto data = FrameData::make(*e.frames[frame], e.package);
  for (const FrameData::Prepared& g : data->groups()) {
    out << "node ";
    for (std::size_t i = 0; i < g.entries.size(); ++i) {
      const FrameData::Entry& s = g.entries[i];
      out << g.records[i].main << '+' << g.records[i].seam << 'x' << s.layout.steps;
      out << 'k' << (s.surface ? s.surface->kernel : ~0u) << 'o';
      for (std::uint32_t o : s.kernel->outputs) out << o << '-';
      out << ',';
    }
  }
  return out.str();
}

bool covering() {
  const char* v = std::getenv("PLD_EXPRNODES_FRAMES");
  const std::string m = v && *v ? v : "all";
  if (m != "all" && m != "cover") ADD_FAILURE() << "PLD_EXPRNODES_FRAMES is all or cover, not " << m;
  return m == "cover";
}

/// A fixture's entry: one frame of `cases`' draws at the first case's steps, with a package of its own.
Entry fixture_entry(std::string name, const std::vector<SurfaceCase>& cases) {
  Entry e;
  e.name = std::move(name);
  e.res = std::make_shared<Resources>();
  std::vector<scene::Draw3> draws;
  for (const SurfaceCase& c : cases) draws.push_back(kernel_draw(c, *e.res, leaf_count_of(c)));
  e.steps = steps_of(cases.front());
  e.frames.push_back(frame_of(std::move(draws)));
  e.pick = {0};
  e.fn = e.res->fn();
  e.package = Package::open(e.fn, surfaces_of(e.frames));
  return e;
}

/// The corpus: each fixture a frame of its own at its own steps, the two orders in one package, one frame of many
/// surfaces, then each package's frames at each step count (under "cover", their covering subset).
std::vector<Entry> corpus() {
  std::vector<Entry> out;
  const auto fixture = [&](std::string name, std::vector<SurfaceCase> cases) {
    out.push_back(fixture_entry(std::move(name), cases));
  };
  for (SurfaceCase& c : corpus_cases()) fixture("fixture " + c.name, {std::move(c)});
  const auto orders = two_orders();
  fixture("fixture two output orders of one graph", {orders[0], orders[1]});
  fixture("fixture many surfaces in two nodes", many_surfaces());
  EXPECT_EQ(groups_of(*out.back().frames[0]->scene3).size(), 2u);
  const bool cover = covering();
  for (const std::string& path : split(std::getenv("PLD_EXPRNODES_PACKAGES"), ',', "")) {
    ir::Diagnostics diags;
    auto scene = scene::OpenedScene::open_file(path, diags);
    if (!scene) {
      ADD_FAILURE() << "package does not open: " << path;
      continue;
    }
    const std::filesystem::path pp(path);
    const std::string scene_name = pp.has_parent_path() ? pp.parent_path().filename().string() : path;
    for (const std::string& t : split(std::getenv("PLD_EXPRNODES_STEPS"), ',', "1,8")) {
      const std::uint32_t n = std::uint32_t(std::stoul(t));
      Entry e;
      e.name = scene_name + " steps " + t;
      e.steps = n;
      e.keep = scene;
      e.fn = [scene](const ir::Hash& k) -> std::span<const std::uint8_t> {
        const auto r = scene->evaluator().resource(k);
        return r ? *r : std::span<const std::uint8_t>{};
      };
      scene::Worker worker(scene);
      for (std::int64_t fr = 0; fr < scene->duration(); ++fr) {
        ir::Diagnostics fd;
        auto d = worker.describe(fr, {n}, fd);
        if (!d) ADD_FAILURE() << path << " frame " << fr << " refused by N1";
        else e.frames.push_back(std::move(d));
      }
      e.package = Package::open(e.fn, surfaces_of(e.frames));
      const std::uint32_t frames = std::uint32_t(e.frames.size());
      if (!cover) {
        for (std::uint32_t i = 0; i < frames; ++i) e.pick.push_back(i);
      } else if (frames) {
        std::map<std::string, std::pair<std::uint32_t, std::uint32_t>> shapes;
        std::vector<std::string> of(frames);
        for (std::uint32_t i = 0; i < frames; ++i) {
          of[i] = signature(e, i);
          auto [it, fresh] = shapes.try_emplace(of[i], i, 0);
          ++it->second.second;
        }
        std::set<std::uint32_t> pick{0, frames / 2};
        for (const auto& [sig, fc] : shapes) pick.insert(fc.first);
        e.pick.assign(pick.begin(), pick.end());
        std::set<std::string> covered;
        for (std::uint32_t i : e.pick) covered.insert(of[i]);
        std::printf("{\"subset\": \"%s\", \"frames\": %u, \"signatures\": %zu, \"subset_frames\": %zu, "
                    "\"subset_signatures\": %zu}\n",
                    e.name.c_str(), frames, shapes.size(), e.pick.size(), covered.size());
        for (const auto& [sig, fc] : shapes)
          std::printf("{\"signature\": \"%s\", \"first\": %u, \"frames\": %u, \"shape\": \"%s\"}\n", e.name.c_str(),
                      fc.first, fc.second, sig.c_str());
        std::fflush(stdout);
        EXPECT_EQ(covered.size(), shapes.size()) << e.name << ": the subset misses a signature";
      }
      out.push_back(std::move(e));
    }
  }
  return out;
}

/// Runs one entry's picked frames under `ev` with `o` and compares each surface with today's. Prints the entry's line.
Diff run_entry(gpu::Device& dev, Entry& e, Evaluator ev, const Options& o, const char* arm,
               const std::vector<std::pair<std::string, std::uint64_t>>& tuning = {}) {
  Diff total;
  Oracle* orc = oracle();
  std::string error;
  const auto reg = registry_for(ev, e, o);
  const auto t0 = Clock::now();
  const auto warmed = Pipelines::warm(*reg, dev, nullptr, &error);
  const double warm_s = since(t0);
  if (!warmed) {
    ADD_FAILURE() << e.name << ": pipelines: " << error;
    return total;
  }
  std::uint64_t surfaces = 0, steps = 0, expected_surfaces = 0, expected_steps = 0, frames = 0, bytes = 0;
  double node_s = 0, oracle_s = 0;
  for (std::uint32_t i : e.pick) {
    const auto& d = e.frames[i];
    auto t = Clock::now();
    FrameSetup f(dev, reg, d, e.package, e.steps, Answer::Keep, warmed, tuning);
    const Products got = run_frame(f);
    node_s += since(t);
    EXPECT_TRUE(got.error.empty()) << e.name << " frame " << i << " " << name(ev) << " " << arm << ": " << got.error;
    if (!got.error.empty()) continue;
    ++frames;
    // Every draw of a formula that the description holds, each found where the groups place it and compared with today's
    // Prepass on the draw's own fields: its graph from the package's resources, its outputs, grid and leaves.
    for (std::uint32_t draw = 0; d->scene3 && draw < d->scene3->draws.size(); ++draw) {
      const scene::Kernel& k = d->scene3->draws[draw].kernel;
      if (d->scene3->draws[draw].kind != scene::Draw3::Kind::Kernel || !k.u_samples || !k.v_samples) continue;
      const std::uint64_t of_draw = k.leaf_count ? k.params.size() / k.leaf_count : 1;
      ++expected_surfaces, expected_steps += of_draw;
      const auto placed = std::ranges::find(f.surfaces, draw, &FrameSetup::Placed::draw);
      if (placed == f.surfaces.end()) {
        ADD_FAILURE() << e.name << " frame " << i << ": no node holds draw " << draw;
        continue;
      }
      if (!orc) {
        ++surfaces, steps += of_draw;
        continue;
      }
      const auto g = graph_of(e, k.kernel);
      if (!g) {
        ADD_FAILURE() << e.name << ": no graph for a draw";
        continue;
      }
      expr::Grid grid;
      grid.u = k.u_samples, grid.v = k.v_samples;
      grid.u0 = k.domain[0], grid.u1 = k.domain[1], grid.v0 = k.domain[2], grid.v1 = k.domain[3];
      t = Clock::now();
      std::string why;
      const auto want = orc->run(ev, *g, k.outputs, grid, k.params, why);
      oracle_s += since(t);
      EXPECT_TRUE(why.empty()) << e.name << " oracle: " << why;
      if (!why.empty()) continue;
      const Diff dd = compare(placed->layout, got.of(*placed), want,
                              e.name + " frame " + std::to_string(i) + " draw " + std::to_string(draw));
      total.add(dd);
      if (!dd.length) ++surfaces, steps += of_draw, bytes += 4 * std::uint64_t(want.size());
    }
  }
  std::printf("{\"arm\": \"%s\", \"entry\": \"%s\", \"evaluator\": \"%s\", \"executor\": \"%s\", \"frames\": %llu, "
              "\"surfaces\": %llu, \"expected_surfaces\": %llu, \"steps\": %llu, \"expected_steps\": %llu, "
              "\"compared\": %d, \"differ_a\": %llu, \"moved\": %llu, \"differ_f\": %llu, \"differ_i\": %llu, \"differ_s\": %llu, "
              "\"differ_length\": %llu, \"bytes_compared\": %llu, \"warm_s\": %.3f, \"node_s\": %.2f, \"oracle_s\": %.2f}\n",
              arm, e.name.c_str(), name(ev), tk::executor().c_str(), (unsigned long long)frames,
              (unsigned long long)surfaces, (unsigned long long)expected_surfaces, (unsigned long long)steps,
              (unsigned long long)expected_steps, orc ? 1 : 0, (unsigned long long)total.a, (unsigned long long)total.moved, (unsigned long long)total.f,
              (unsigned long long)total.i, (unsigned long long)total.s, (unsigned long long)total.length,
              (unsigned long long)bytes, warm_s, node_s,
              oracle_s);
  for (const auto& m : total.first) std::printf("{\"mismatch\": \"%s\"}\n", m.c_str());
  std::fflush(stdout);
  // Coverage is checked against the description's own inventory, not only differences: every drawn surface and step
  // compared (with no oracle, the trace device's, matched).
  EXPECT_EQ(surfaces, expected_surfaces) << e.name;
  EXPECT_EQ(steps, expected_steps) << e.name;
  return total;
}

class Check : public ::testing::Test {
 protected:
  void SetUp() override {
    std::string why;
    dev_ = tk::open(tk::options(), &why);
    if (!dev_) {
      if (tk::required()) FAIL() << "no device: " << why;
      GTEST_SKIP() << "no device: " << why;
    }
    say_validation(*dev_);
    // Read only where it is open (a fresh one counts from zero): opening it here would add a device to a timed run.
    if (Oracle* o = g_oracle.get()) runs_before_ = o->runs(), exempted_before_ = o->exempted();
  }
  void TearDown() override {
    // Per test, the oracle's surfaces and its exempted reports (the teardown line's total, split by arm).
    if (Oracle* o = g_oracle.get(); o && dev_) {
      std::printf("{\"oracle\": \"%s\", \"surfaces\": %llu",
                  ::testing::UnitTest::GetInstance()->current_test_info()->name(),
                  (unsigned long long)(o->runs() - runs_before_));
      for (const auto& [label, n] : o->exempted())
        std::printf(", \"exempted %s\": %u", label.c_str(), n - exempted_before_[label]);
      std::printf("}\n");
      std::fflush(stdout);
    }
    if (dev_) {
      EXPECT_TRUE(tk::noErrors(*dev_));
      if (Oracle* o = oracle()) EXPECT_EQ(o->errors(), 0u) << "the oracle's backend errors";
      tk::drain(dev_);
    }
  }
  std::vector<Entry>& entries() {
    static std::vector<Entry> c = corpus();
    return c;
  }
  std::unique_ptr<gpu::Device> dev_;
  std::uint64_t runs_before_ = 0;
  std::map<std::string, std::uint32_t> exempted_before_;
};

// D19: every surface equals today's Prepass, word for word, under each evaluator (Diff::faults has the one exception).
TEST_F(Check, IdentityWithTodaysPrepass) {
  for (Evaluator ev : evaluators())
    for (Entry& e : entries()) {
      const Diff d = run_entry(*dev_, e, ev, {}, "identity");
      EXPECT_EQ(d.faults(ev), 0u) << e.name << " " << name(ev);
    }
}

// D21: the finest chunk on every pass, cut by N3's lowering under a fixture row (finest_fixture) and dispatch_ns,
// gives the uncut oracle's bytes; every dispatch recorded is one workgroup of one step.
TEST_F(Check, AForcedCutGivesTheSameBytes) {
  constexpr std::uint64_t kBoundNs = 1000;
  std::uint64_t dispatched = 0, wide = 0;
  Options o;
  o.coefficients = finest_fixture(kBoundNs);
  o.observe = [&](Pass, const Options::Dispatched& d) {
    ++dispatched;
    if (d.x * d.y != 1) ++wide;
  };
  for (Evaluator ev : evaluators())
    for (Entry& e : entries()) {
      const Diff d = run_entry(*dev_, e, ev, o, "forced-cut", {{"dispatch_ns", kBoundNs}});
      EXPECT_EQ(d.faults(ev), 0u) << e.name << " " << name(ev);
    }
  EXPECT_GT(dispatched, 0u);
  EXPECT_EQ(wide, 0u) << "a dispatch of more than one workgroup of one step under the finest cut";
}

// D21: chunks of 7 units (one microsecond a unit, dispatch_ns 7 us), which straddle a step's main and seam units, its
// step boundaries and, in the frame of many, the surfaces, give the uncut oracle's bytes.
TEST_F(Check, AStraddlingCutGivesTheSameBytes) {
  constexpr std::uint64_t kUnits = 7;
  std::uint64_t whole = 0, over = 0, across = 0;
  Options o;
  Coefficients unit;
  for (int p = 0; p < 3; ++p) unit.group_fs[p] = Coefficients::Fs::fs(1'000'000'000);
  o.coefficients = unit;
  o.observe = [&](Pass, const Options::Dispatched& d) {
    const std::uint32_t units = d.push.unit_end - d.push.unit_base;
    whole += units == kUnits, over += units > kUnits, across += d.push.count > 1;
  };
  for (Evaluator ev : evaluators())
    for (Entry& e : entries()) {
      const Diff d = run_entry(*dev_, e, ev, o, "straddling-cut", {{"dispatch_ns", kUnits * 1000}});
      EXPECT_EQ(d.faults(ev), 0u) << e.name << " " << name(ev);
    }
  EXPECT_GT(whole, 0u);
  EXPECT_EQ(over, 0u);
  EXPECT_GT(across, 0u) << "no dispatch held units of two surfaces";
}

// D21's fold on a GPU: a torus of 1024 x 520 samples at 4 steps, uncut, is past kFold groups a chunk on every pass
// (evaluate 33,280 units, fix-up and flags 33,380), so each pass's one dispatch is two rows of kFold workgroups, the
// second partly filled (its padding, ids at or past unit_end, returns before it reads or writes). Under both evaluators
// it gives today's bytes; and again with a full row of padding added to every dispatch (Options::pad_rows): those
// groups' ids run a whole kFold past each pass's end, across the later regions of the product (F, I, S, which later
// passes read, or which no later pass writes) and past it, so a padded group that wrote would show in the bytes.
// Its limit: a padded write that a later pass overwrites without reading it is not seen (evaluate's or fix-up's padding
// into I or S, which fix-up's own writes then replace), and a write past the product's end lands in memory nothing
// compares; the layer's poison mode, which would expose both, fills only CPU-visible slots, and the product is not one.
TEST_F(Check, AFoldedAxisGivesTheSameBytesAndItsPaddingWritesNothing) {
  static Entry fold = [] {
    auto tor = [](auto u, auto v, auto t, auto) { return torus(u, v, t); };
    return fixture_entry("fixture seam torus 1024 x 520 (folded)",
                         {seam_case("torus 1024 x 520", 1024, 520, {0, 1, 0, 1}, {0.0f, 0.4f, 1.3f, 2.9f}, tor)});
  }();
  for (std::uint32_t pad : {0u, 1u})
    for (Evaluator ev : evaluators()) {
      SCOPED_TRACE(std::string(name(ev)) + (pad ? " padded a row" : ""));
      std::set<int> folded;
      std::uint64_t dispatched = 0;
      Options o;
      o.pad_rows = pad;
      // A picosecond a unit and nothing else: no class's default bound cuts the axis.
      Coefficients uncut;
      for (int p = 0; p < 3; ++p) uncut.group_fs[p] = Coefficients::Fs::fs(1'000);
      o.coefficients = uncut;
      o.observe = [&](Pass p, const Options::Dispatched& d) {
        ++dispatched;
        const std::uint32_t n = d.push.unit_end - d.push.unit_base;
        EXPECT_EQ(d.x, kFold);
        EXPECT_EQ(d.y, 2u + pad);
        if (d.y >= 2 && n > (d.y - 1 - pad) * kFold && n < (d.y - pad) * kFold) folded.insert(int(p));
      };
      const Diff d = run_entry(*dev_, fold, ev, o, pad ? "fold-padded" : "fold");
      EXPECT_EQ(d.faults(ev), 0u);
      EXPECT_EQ(dispatched, 3u) << "one dispatch a pass, uncut";
      EXPECT_EQ(folded, (std::set<int>{int(Pass::Evaluate), int(Pass::Fixup), int(Pass::Flags)}))
          << "every pass's second row partly filled";
    }
}

// D19: two orders of one graph in one package differ wherever today's do, each equal to today's (the identity arm), and
// a later frame that reads their product from the store gets a fresh evaluation's bytes, evaluating nothing.
TEST_F(Check, TwoOrdersAndReuseAcrossFrames) {
  Entry* two = nullptr;
  for (Entry& e : entries())
    if (e.name == "fixture two output orders of one graph") two = &e;
  ASSERT_NE(two, nullptr);
  for (Evaluator ev : evaluators()) {
    SCOPED_TRACE(name(ev));
    const auto reg = registry_for(ev, *two, {});
    std::string error;
    const auto warmed = Pipelines::warm(*reg, *dev_, nullptr, &error);
    ASSERT_TRUE(warmed) << error;
    LocalResolver store(*dev_, dev_->derivedBudget());
    store.policy = [](const ProductRequest&) { return Answer::Publish; };
    std::vector<std::vector<std::uint32_t>> first;  // the words of their one node
    for (int frame = 0; frame < 3; ++frame) {
      FrameSetup f(*dev_, reg, two->frames[0], two->package, 1, Answer::Publish, warmed, {},
                   frame == 2 ? nullptr : &store);
      ASSERT_TRUE(f.error.empty()) << f.error;
      regions::ProducerCounts n;
      regions::CounterScope scope(&n);
      const Products got = run_frame(f);
      ASSERT_TRUE(got.error.empty()) << got.error;
      ASSERT_EQ(f.surfaces.size(), 2u);
      const std::uint64_t evaluated = ev == Evaluator::Tape ? n.tape_evaluations : n.kernel_evaluations;
      // Frame 0 evaluates both; frame 1 reads both from the store; frame 2 (a store of its own) evaluates afresh.
      EXPECT_EQ(evaluated, frame == 1 ? 0u : 2u) << "frame " << frame;
      if (frame == 0) first = got.words;
      else EXPECT_EQ(got.words, first) << "frame " << frame;
      if (frame == 0 && oracle()) {
        // The orders' streams differ wherever today's do.
        EXPECT_FALSE(std::ranges::equal(got.of(f.surfaces[0]), got.of(f.surfaces[1])));
      }
    }
  }
}

// The negative controls: one bounded perturbation per region, each failing its own comparison and leaving the others
// passing, so the harness sees each region and attributes a difference to the right one.
TEST_F(Check, EachNegativeControlFailsItsOwnRegionOnly) {
  if (!oracle()) GTEST_SKIP() << "no oracle on this executor (the trace device runs no kernel)";
  Entry* torus = nullptr;
  for (Entry& e : entries())
    if (e.name == "fixture seam torus, u and v") torus = &e;
  ASSERT_NE(torus, nullptr);
  const struct {
    char region;
    std::shared_ptr<const gpu::ShaderModule> fused;
  } controls[] = {{'A', controls::exprnodes_a_fused()},
                  {'F', controls::exprnodes_f_fused()},
                  {'I', controls::exprnodes_i_fused()},
                  {'S', controls::exprnodes_s_fused()}};
  for (const auto& c : controls) {
    Options o;
    o.fused = c.fused;
    const Diff d = run_entry(*dev_, *torus, Evaluator::Tape, o, (std::string("control ") + c.region).c_str());
    EXPECT_EQ(d.a != 0, c.region == 'A') << c.region;
    EXPECT_EQ(d.f != 0, c.region == 'F') << c.region;
    EXPECT_EQ(d.i != 0, c.region == 'I') << c.region;
    EXPECT_EQ(d.s != 0, c.region == 'S') << c.region;
    EXPECT_EQ(d.length, 0u);
  }
}

// The warm cost per structure under Kernel (D18's report), as the package hook pays it: the package's snapshot is made
// from the engine's (Registry(base)) and warmed with the engine's set as base, so the engine's pipelines are shared and
// only the Kernel implementation's are created: fix-up's and flags' own two and one kernel per structure. The two are
// timed on their own, from a package of no structure, and reported apart. The counts hold on every device, the trace
// devices included, and over every entry with a structure (the fixtures too, so that a run without packages still checks
// them); the timing line is the scenes' report.
TEST_F(Check, WarmCostPerStructure) {
  constexpr std::size_t kFixed = 2;
  std::uint64_t checked = 0;
  std::string error;
  const auto base = base_registry({}, false).freeze();
  const auto base_set = Pipelines::warm(*base, *dev_, nullptr, &error);
  ASSERT_TRUE(base_set) << error;
  const auto empty = kernel_registry_from(*base, Package::open({}, {}));
  auto t0 = Clock::now();
  const auto fixed_set = Pipelines::warm(*empty, *dev_, base_set.get(), &error);
  const double fixed_s = since(t0);
  ASSERT_TRUE(fixed_set) << error;
  EXPECT_EQ(fixed_set->created(), kFixed) << "the Kernel implementation's fixed pipelines alone";
  for (Entry& e : entries()) {
    const std::size_t n = e.package->structures().size();
    if (n == 0) continue;
    const auto reg = kernel_registry_from(*base, e.package);
    t0 = Clock::now();
    const auto set = Pipelines::warm(*reg, *dev_, base_set.get(), &error);
    const double s = since(t0);
    ASSERT_TRUE(set) << error;
    ++checked;
    EXPECT_EQ(set->created(), kFixed + n) << "only the hook's pipelines are created: " << e.name;
    if (e.name.rfind("fixture", 0) == 0) continue;
    std::printf("{\"warm\": \"%s\", \"executor\": \"%s\", \"structures\": %zu, \"created\": %zu, "
                "\"seconds\": %.3f, \"fixed_seconds\": %.3f, \"seconds_per_structure\": %.3f}\n",
                e.name.c_str(), tk::executor().c_str(), n, set->created(), s, fixed_s,
                std::max(0.0, s - fixed_s) / double(n));
    std::fflush(stdout);
  }
  EXPECT_GT(checked, 0u) << "no entry with a structure: the per-structure count checked nothing";
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
