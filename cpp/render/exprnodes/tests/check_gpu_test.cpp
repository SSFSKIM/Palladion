// pld-exprnodes-check: engine.expr_surface's identity harness (D19, D21's forced cut, the negative controls). On a GPU it
// compares, word by word and region by region (A, F, I, S, by the layout header), each node's product with today's
// Prepass output buffer (offset 0 to Outputs::bytes(), no derivative stream) for the same surface, grid and leaves,
// under each evaluator, on the same physical device; on the trace device (PALLADION_GPU_EXECUTOR=trace-apple /
// trace-vulkan) it runs the node's whole flow and compares nothing (no kernel runs there).
//
// Corpus: the graphs of cpp/render/expr/tests/ (fixtures.h), one frame per surface at its own steps, plus one package of
// the two output orders of one graph; and every KernelGeometry of every frame of each package in PLD_EXPRNODES_PACKAGES
// ("<scene.pldn>[,...]", expr_surface built by the examples script), under each shutter-step count of
// PLD_EXPRNODES_STEPS ("1,8"). PLD_EXPRNODES_EVALUATORS picks the evaluators ("tape,kernel").
// PLD_EXPRNODES_FRAMES picks the packages' frames:
// - "all" (the default): every frame (the identity arms, run without validation once the covering battery passed);
// - "cover": the covering subset (the validated battery). Each frame's shape signature is read on a trace device of the
//   GPU's class from what `record` records: per node its grid (groups a step and seam groups, as powers of two), its
//   steps, its output order and its chunk counts under the forced cut (powers of two). The subset is the first frame,
//   the middle frame and the first frame of each distinct signature; a subset that misses a signature fails.
// Arms, each its own test: identity (uncut), the forced cut (the finest chunk on every pass), reuse across frames, the
// two output orders, and one negative control per region (A, F, I, S; Tape), each of which must differ in its own
// region and nowhere else. Lines on stdout, each flushed: per entry, the surfaces, steps and regions compared against
// what its descriptions say, and the words that differ per region; the first mismatches; the validation as the device
// reads it; the warm cost per structure under Kernel.
// Run through cpp/gpu/testkit/run_battery.sh (one process per executor), as overlay2d's check is.
#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <sstream>

#include "fixtures.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/expr/prepass.h"
#include "palladion/rhi/rhi.h"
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
    for (Evaluator e : {Evaluator::Tape, Evaluator::Kernel}) {
      expr::PrepassOptions po;
      po.evaluator = e == Evaluator::Tape ? expr::Evaluator::Tape : expr::Evaluator::Kernel;
      out->pp_[int(e)] = expr::Prepass::create(*out->dev_, po, why);
      if (!out->pp_[int(e)]) return nullptr;
    }
    return out;
  }
  std::uint32_t errors() const { return dev_->errorCount(); }

  /// Today's output buffer for a surface of `graph` on `grid` with `leaves`, without the derivative stream.
  std::vector<std::uint32_t> run(Evaluator e, const eval::Graph& graph, std::span<const std::uint32_t> outputs,
                                 const expr::Grid& grid, std::span<const float> leaves, std::string& error) {
    expr::Prepass& pp = *pp_[int(e)];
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
};

Oracle* oracle() {
  static std::unique_ptr<Oracle> o;
  static bool tried = false;
  if (!tried) {
    tried = true;
    const std::string ex = tk::executor();
    if (ex.rfind("trace", 0) != 0) {
      std::string why;
      o = Oracle::open(ex, tk::options().validation, why);
      if (!o) ADD_FAILURE() << "the oracle: " << why;
    }
  }
  return o.get();
}

/// Words that differ per region: A (the draw stream), F (flags), I (the index stream), S (seam words), and the first
/// mismatches.
struct Diff {
  std::uint64_t a = 0, f = 0, i = 0, s = 0, length = 0;
  std::vector<std::string> first;
  std::uint64_t total() const { return a + f + i + s + length; }
  void add(const Diff& d) {
    a += d.a, f += d.f, i += d.i, s += d.s, length += d.length;
    for (const auto& x : d.first)
      if (first.size() < 8) first.push_back(x);
  }
};

Diff compare(const StreamsLayout& l, const std::vector<std::uint32_t>& got, const std::vector<std::uint32_t>& want,
             const std::string& what) {
  Diff d;
  if (got.size() * 4 != l.bytes() || want.size() * 4 != l.bytes()) {
    d.length = 1;
    d.first.push_back(what + ": lengths " + std::to_string(got.size() * 4) + " and " + std::to_string(want.size() * 4) +
                      " bytes, the layout's " + std::to_string(l.bytes()));
    return d;
  }
  for (std::size_t w = 0; w < got.size(); ++w) {
    if (got[w] == want[w]) continue;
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
  regions::ResourceFn fn;                  // the resources as nodes read them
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

/// A frame's shape signature on a trace device (the file's comment).
std::string signature(gpu::Device& trace, const Entry& e, const scene::FrameDescription& d) {
  std::ostringstream out;
  const auto data = FrameData::make(d, e.package);
  const auto pow2 = [](std::uint64_t n) {
    std::uint64_t b = 1;
    while (b < n) b <<= 1;
    return n ? b : 0;
  };
  for (const FrameData::Node& n : data->nodes()) {
    const Values v = values_of(n.params);
    const StreamsLayout l = streams_layout(v.u, v.v, v.leaf_steps);
    const Surface* s = e.package->find(v.kernel, v.outputs);
    out << "g" << pow2((l.count + 63) / 64) << ".w" << l.seam_words << ".s" << l.steps << ".o";
    if (s)
      for (std::uint32_t k : s->key.outputs) out << k << "-";
    // The forced cut's chunking: one finest chunk per unit of each pass's axis.
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) out << ".c" << pow2(extent(p, l));
    out << ";";
  }
  (void)trace;
  return std::to_string(data->nodes().size()) + "|" + out.str();
}

bool covering() {
  const char* v = std::getenv("PLD_EXPRNODES_FRAMES");
  const std::string m = v && *v ? v : "all";
  if (m != "all" && m != "cover") ADD_FAILURE() << "PLD_EXPRNODES_FRAMES is all or cover, not " << m;
  return m == "cover";
}

/// The corpus: each fixture a frame of its own at its own steps, the two orders in one package, then each package's
/// frames at each step count (under "cover", their covering subset).
std::vector<Entry> corpus(gpu::DeviceClass cls) {
  std::vector<Entry> out;
  const auto fixture = [&](std::string name, std::vector<SurfaceCase> cases) {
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
    out.push_back(std::move(e));
  };
  for (SurfaceCase& c : corpus_cases()) fixture("fixture " + c.name, {std::move(c)});
  const auto orders = two_orders();
  fixture("fixture two output orders of one graph", {orders[0], orders[1]});
  const bool cover = covering();
  auto trace = gpu::trace::TraceDevice::running(cls);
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
        auto d = worker.describe(fr, n, fd);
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
          of[i] = signature(*trace, e, *e.frames[i]);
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

/// Runs one entry's picked frames under `ev` with `o` and compares each node with today's. Prints the entry's line.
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
  std::uint64_t surfaces = 0, steps = 0, expected_surfaces = 0, expected_steps = 0, frames = 0;
  double node_s = 0, oracle_s = 0;
  for (std::uint32_t i : e.pick) {
    const auto& d = e.frames[i];
    // What the description says: every kernel draw with a non-empty grid is a node, with its own steps.
    const auto data = FrameData::make(*d, e.package);
    for (const FrameData::Node& n : data->nodes()) {
      ++expected_surfaces;
      expected_steps += values_of(n.params).leaf_steps;
    }
    auto t = Clock::now();
    FrameSetup f(dev, reg, d, e.package, Resources{}, e.steps, Answer::Keep, warmed, tuning);
    // The nodes read the entry's resources: FrameSetup's context takes them from a Resources; replace the lookup.
    if (f.error.empty()) {
      f.ctx = std::make_unique<regions::FrameContext>(d, f.settings, e.fn, regions::Producers{nullptr, f.data, nullptr});
      f.ic.frame = f.ctx->context();
    }
    const Products got = run_frame(f);
    node_s += since(t);
    EXPECT_TRUE(got.error.empty()) << e.name << " frame " << i << " " << name(ev) << " " << arm << ": " << got.error;
    if (!got.error.empty()) continue;
    ++frames;
    for (std::size_t k = 0; k < f.data->nodes().size(); ++k) {
      const Values v = values_of(f.data->nodes()[k].params);
      ++surfaces;
      steps += v.leaf_steps;
      if (!orc) continue;
      const Surface* s = e.package->find(v.kernel, v.outputs);
      const auto g = graph_of(e, v.kernel);
      if (!s || !g) {
        ADD_FAILURE() << e.name << ": no surface or graph for node " << k;
        continue;
      }
      expr::Grid grid;
      grid.u = v.u, grid.v = v.v, grid.u0 = v.domain[0], grid.u1 = v.domain[1], grid.v0 = v.domain[2], grid.v1 = v.domain[3];
      t = Clock::now();
      const std::vector<float>* leaves = f.data->leaves(v.leaves);
      std::string why;
      const auto want = orc->run(ev, *g, s->key.outputs, grid, *leaves, why);
      oracle_s += since(t);
      EXPECT_TRUE(why.empty()) << e.name << " oracle: " << why;
      if (!why.empty()) continue;
      total.add(compare(f.layouts[k], got.words[k], want,
                        e.name + " frame " + std::to_string(i) + " node " + std::to_string(k)));
    }
  }
  std::printf("{\"arm\": \"%s\", \"entry\": \"%s\", \"evaluator\": \"%s\", \"executor\": \"%s\", \"frames\": %llu, "
              "\"surfaces\": %llu, \"expected_surfaces\": %llu, \"steps\": %llu, \"expected_steps\": %llu, "
              "\"compared\": %d, \"differ_a\": %llu, \"differ_f\": %llu, \"differ_i\": %llu, \"differ_s\": %llu, "
              "\"differ_length\": %llu, \"warm_s\": %.3f, \"node_s\": %.2f, \"oracle_s\": %.2f}\n",
              arm, e.name.c_str(), name(ev), tk::executor().c_str(), (unsigned long long)frames,
              (unsigned long long)surfaces, (unsigned long long)expected_surfaces, (unsigned long long)steps,
              (unsigned long long)expected_steps, orc ? 1 : 0, (unsigned long long)total.a, (unsigned long long)total.f,
              (unsigned long long)total.i, (unsigned long long)total.s, (unsigned long long)total.length, warm_s, node_s,
              oracle_s);
  for (const auto& m : total.first) std::printf("{\"mismatch\": \"%s\"}\n", m.c_str());
  std::fflush(stdout);
  // Coverage is checked, not only differences.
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
  }
  void TearDown() override {
    if (dev_) {
      EXPECT_TRUE(tk::noErrors(*dev_));
      if (Oracle* o = oracle()) EXPECT_EQ(o->errors(), 0u) << "the oracle's backend errors";
      tk::drain(dev_);
    }
  }
  std::vector<Entry>& entries() {
    static std::vector<Entry> c = corpus(dev_->deviceClass());
    return c;
  }
  std::unique_ptr<gpu::Device> dev_;
};

// D19: every node equals today's Prepass, word for word, under each evaluator.
TEST_F(Check, IdentityWithTodaysPrepass) {
  for (Evaluator ev : evaluators())
    for (Entry& e : entries()) {
      const Diff d = run_entry(*dev_, e, ev, {}, "identity");
      EXPECT_EQ(d.total(), 0u) << e.name << " " << name(ev);
    }
}

// D21: the finest chunk on every pass, cut by N3's lowering under a fixture row (finest_fixture) and dispatch_ns,
// gives the uncut oracle's bytes; every dispatch recorded is one workgroup of one step.
TEST_F(Check, AForcedCutGivesTheSameBytes) {
  constexpr std::uint64_t kBoundNs = 1000;
  std::uint64_t dispatched = 0, wide = 0;
  Options o;
  o.coefficients = finest_fixture(kBoundNs);
  o.observe = [&](Pass, const Rect& r, const ExprPush&) {
    ++dispatched;
    if (r.groups * r.steps != 1) ++wide;
  };
  std::printf("{\"arm\": \"forced-cut\", \"coefficients\": \"%s\", \"dispatch_ns\": %llu}\n", o.coefficients->name,
              (unsigned long long)kBoundNs);
  for (Evaluator ev : evaluators())
    for (Entry& e : entries()) {
      const Diff d = run_entry(*dev_, e, ev, o, "forced-cut", {{"dispatch_ns", kBoundNs}});
      EXPECT_EQ(d.total(), 0u) << e.name << " " << name(ev);
    }
  EXPECT_GT(dispatched, 0u);
  EXPECT_EQ(wide, 0u) << "a dispatch of more than one workgroup of one step under the finest cut";
}

// D19: two orders of one graph in one package differ wherever today's do, each equal to today's (the identity arm), and
// a later frame that reads either product from the store gets a fresh evaluation's bytes, evaluating nothing.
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
    std::vector<std::vector<std::uint32_t>> first;
    for (int frame = 0; frame < 3; ++frame) {
      FrameSetup f(*dev_, reg, two->frames[0], two->package, *two->res, 1, Answer::Publish, warmed, {},
                   frame == 2 ? nullptr : &store);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Products got = run_frame(f);
      ASSERT_TRUE(got.error.empty()) << got.error;
      ASSERT_EQ(got.words.size(), 2u);
      const Counters n = f.data->counters();
      const std::uint64_t evaluated = ev == Evaluator::Tape ? n.tape_evaluations : n.kernel_evaluations;
      // Frame 0 evaluates both; frame 1 reads both from the store; frame 2 (a store of its own) evaluates afresh.
      EXPECT_EQ(evaluated, frame == 1 ? 0u : 2u) << "frame " << frame;
      if (frame == 0) first = got.words;
      else EXPECT_EQ(got.words, first) << "frame " << frame;
      if (frame == 0 && oracle()) {
        // The orders' products differ wherever today's do.
        EXPECT_NE(got.words[0], got.words[1]);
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
    std::shared_ptr<const gpu::ShaderModule> interp, seam;
  } controls[] = {{'A', controls::exprnodes_a_interp(), controls::exprnodes_a_seam()},
                  {'F', controls::exprnodes_f_interp(), controls::exprnodes_f_seam()},
                  {'I', controls::exprnodes_i_interp(), controls::exprnodes_i_seam()},
                  {'S', controls::exprnodes_s_interp(), controls::exprnodes_s_seam()}};
  for (const auto& c : controls) {
    Options o;
    o.interp = c.interp;
    o.seam = c.seam;
    const Diff d = run_entry(*dev_, *torus, Evaluator::Tape, o, (std::string("control ") + c.region).c_str());
    EXPECT_EQ(d.a != 0, c.region == 'A') << c.region;
    EXPECT_EQ(d.f != 0, c.region == 'F') << c.region;
    EXPECT_EQ(d.i != 0, c.region == 'I') << c.region;
    EXPECT_EQ(d.s != 0, c.region == 'S') << c.region;
    EXPECT_EQ(d.length, 0u);
  }
}

// The warm cost per structure under Kernel (D18's report): the package snapshot's pipelines warmed with the engine's
// set as base, so only its kernels are created.
TEST_F(Check, WarmCostPerStructure) {
  for (Entry& e : entries()) {
    if (e.package->structures().empty() || e.name.rfind("fixture", 0) == 0) continue;
    std::string error;
    const auto base = base_registry({}, false).freeze();
    const auto base_set = Pipelines::warm(*base, *dev_, nullptr, &error);
    ASSERT_TRUE(base_set) << error;
    const auto reg = kernel_registry(e.package);
    const auto t0 = Clock::now();
    const auto set = Pipelines::warm(*reg, *dev_, base_set.get(), &error);
    const double s = since(t0);
    ASSERT_TRUE(set) << error;
    std::printf("{\"warm\": \"%s\", \"executor\": \"%s\", \"structures\": %zu, \"created\": %zu, \"seconds\": %.3f, "
                "\"seconds_per_structure\": %.3f}\n",
                e.name.c_str(), tk::executor().c_str(), e.package->structures().size(), set->created(), s,
                s / double(e.package->structures().size()));
    std::fflush(stdout);
  }
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
