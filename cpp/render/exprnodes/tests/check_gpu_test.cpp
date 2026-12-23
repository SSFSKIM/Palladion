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
// - "cover": the covering subset (the validated battery). Each frame's shape signature is what decides the dispatches
//   `record` makes, computed from its nodes' values and the package's lowering: per node its grid (groups a step and
//   seam groups, as powers of two), its steps, its output order and its finest-chunk counts (powers of two); the
//   evaluator is the arm's. The subset is the first frame,
//   the middle frame and the first frame of each distinct signature; a subset that misses a signature fails.
// Arms, each its own test: identity (uncut; under "cover" the separate form's too), the forced cut (the finest chunk on
// every pass), the straddling cut (chunks of 7 units across a step's main and seam units and its steps), reuse across
// frames, the two output orders, and one negative control per region (A, F, I, S; Tape, fused), each of which must
// differ in its own region and nowhere else. Lines on stdout, each flushed: per entry, the surfaces, steps and regions compared against
// what its descriptions say, and the words that differ per region; the first mismatches; the validation as the device
// reads it; the warm cost per structure under Kernel.
// Run through cpp/gpu/testkit/run_battery.sh (one process per executor), as overlay2d's check is.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <map>
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <sstream>

#include "calibrate_sweep.h"
#include "fixtures.h"
#include "palladion/graph/check/dispatch_timing.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/expr/prepass.h"
#include "palladion/render/expr/tape.h"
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

/// One kernel draw of a frame description as the description holds it, read without the node's decoding (describe,
/// values_of, FrameData): the oracle runs on these fields, and the node's products are matched to them bit for bit.
struct Drawn {
  const scene::Kernel* k = nullptr;
  std::uint32_t steps = 1;  // the leaf block's steps: params / leaf_count, 1 without leaves
};

bool same_draw(const scene::Kernel& a, const scene::Kernel& b) {
  const auto bits = [](std::span<const float> f) {
    std::vector<std::uint32_t> w;
    for (float x : f) w.push_back(std::bit_cast<std::uint32_t>(x));
    return w;
  };
  return a.kernel == b.kernel && a.outputs == b.outputs && a.u_samples == b.u_samples && a.v_samples == b.v_samples &&
         a.leaf_count == b.leaf_count && bits(a.domain) == bits(b.domain) && bits(a.params) == bits(b.params);
}

/// The frame's distinct kernel draws with a non-empty grid (equal bit for bit: one node).
std::vector<Drawn> inventory(const scene::FrameDescription& d) {
  std::vector<Drawn> out;
  if (!d.scene3) return out;
  d.scene3->each_draw([&](std::uint32_t, const scene::Draw3& draw) {
    if (draw.kind != scene::Draw3::Kind::Kernel) return;
    const scene::Kernel& k = draw.kernel;
    if (std::uint64_t(k.u_samples) * k.v_samples == 0) return;
    if (std::any_of(out.begin(), out.end(), [&](const Drawn& x) { return same_draw(*x.k, k); })) return;
    out.push_back({&k, k.leaf_count ? std::uint32_t(k.params.size() / k.leaf_count) : 1u});
  });
  return out;
}

/// Whether node `v`'s parameters are draw `k`'s, bit for bit.
bool node_is(const Values& v, const scene::Kernel& k) {
  const auto bits = [](float x) { return std::bit_cast<std::uint32_t>(x); };
  return v.kernel == k.kernel && v.outputs == outputs_hash(k.outputs) && v.u == k.u_samples && v.v == k.v_samples &&
         v.leaf_count == k.leaf_count && bits(v.domain[0]) == bits(k.domain[0]) && bits(v.domain[1]) == bits(k.domain[1]) &&
         bits(v.domain[2]) == bits(k.domain[2]) && bits(v.domain[3]) == bits(k.domain[3]) &&
         v.leaves == leaves_hash(k.params);
}

/// The registry of an arm: the Tape evaluator, or the entry's package's Kernel evaluator through the hook.
std::shared_ptr<const RegistrySnapshot> registry_for(Evaluator ev, const Entry& e, const Options& o) {
  return ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(e.package, o);
}

/// A frame's shape signature (the file's comment), read from what `record` records on the trace device: every dispatch
/// uncut, in order (pass, its workgroups x by y, a step's units and main units), each node's output order, and the
/// dispatch count per pass under the forced cut.
std::string signature(gpu::Device& trace, const Entry& e, std::uint32_t frame) {
  std::ostringstream out;
  for (bool finest : {false, true}) {
    std::map<int, std::uint64_t> per_pass;
    Options o;
    o.observe = [&](Pass p, const Options::Dispatched& d) {
      if (finest) ++per_pass[int(p)];
      else out << int(p) << 'f' << d.x << 'x' << d.y << '/' << d.push.units_a_step << ':' << d.push.main_units << ',';
    };
    if (finest) o.coefficients = finest_fixture(1000);
    std::vector<std::pair<std::string, std::uint64_t>> tuning;
    if (finest) tuning = {{"dispatch_ns", 1000}};
    FrameSetup f(trace, tape_registry(o), e.frames[frame], e.package, Resources{}, e.steps, Answer::Keep, {}, tuning);
    if (f.error.empty()) {
      f.ctx = std::make_unique<regions::FrameContext>(e.frames[frame], f.settings, e.fn,
                                                      regions::Producers{nullptr, f.data, nullptr});
      f.ic.frame = f.ctx->context();
    }
    const Products got = run_frame(f);
    if (!got.error.empty()) return "error: " + got.error;
    if (!finest)
      for (const FrameData::Node& n : f.data->nodes())
        if (const Surface* s = e.package->find(values_of(n.params).kernel, values_of(n.params).outputs)) {
          out << "o";
          for (std::uint32_t k : s->key.outputs) out << k << "-";
          out << ";";
        }
    for (const auto& [p, n] : per_pass) out << ".c" << p << "=" << n;
  }
  return out.str();
}

bool covering() {
  const char* v = std::getenv("PLD_EXPRNODES_FRAMES");
  const std::string m = v && *v ? v : "all";
  if (m != "all" && m != "cover") ADD_FAILURE() << "PLD_EXPRNODES_FRAMES is all or cover, not " << m;
  return m == "cover";
}

/// The corpus: each fixture a frame of its own at its own steps, the two orders in one package, then each package's
/// frames at each step count (under "cover", their covering subset).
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

std::vector<Entry> corpus(gpu::DeviceClass cls) {
  std::vector<Entry> out;
  const auto fixture = [&](std::string name, std::vector<SurfaceCase> cases) {
    out.push_back(fixture_entry(std::move(name), cases));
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
          of[i] = signature(*trace, e, i);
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
  std::uint64_t surfaces = 0, steps = 0, expected_surfaces = 0, expected_steps = 0, frames = 0, bytes = 0;
  double node_s = 0, oracle_s = 0;
  for (std::uint32_t i : e.pick) {
    const auto& d = e.frames[i];
    // What the description says, read on its own: every distinct kernel draw with a non-empty grid, with its steps.
    const std::vector<Drawn> drawn = inventory(*d);
    for (const Drawn& x : drawn) ++expected_surfaces, expected_steps += x.steps;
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
    // Each drawn surface is matched to the one captured node whose parameters are its fields bit for bit; a node no
    // draw names, or a draw no node is, fails.
    std::vector<int> matched(f.data ? f.data->nodes().size() : 0, 0);
    for (const Drawn& x : drawn) {
      std::size_t k = matched.size();
      for (std::size_t j = 0; j < matched.size(); ++j)
        if (node_is(values_of(f.data->nodes()[j].params), *x.k)) {
          EXPECT_EQ(k, matched.size()) << e.name << " frame " << i << ": two nodes are one draw";
          k = j;
        }
      if (k == matched.size()) {
        ADD_FAILURE() << e.name << " frame " << i << ": a kernel draw has no node";
        continue;
      }
      ++matched[k];
      if (!orc) {
        ++surfaces, steps += x.steps;
        continue;
      }
      // Today's Prepass on the draw's own fields: its graph from the package's resources, its outputs, grid and leaves.
      const auto g = graph_of(e, x.k->kernel);
      if (!g) {
        ADD_FAILURE() << e.name << ": no graph for a draw";
        continue;
      }
      expr::Grid grid;
      grid.u = x.k->u_samples, grid.v = x.k->v_samples;
      grid.u0 = x.k->domain[0], grid.u1 = x.k->domain[1], grid.v0 = x.k->domain[2], grid.v1 = x.k->domain[3];
      t = Clock::now();
      std::string why;
      const auto want = orc->run(ev, *g, x.k->outputs, grid, x.k->params, why);
      oracle_s += since(t);
      EXPECT_TRUE(why.empty()) << e.name << " oracle: " << why;
      if (!why.empty()) continue;
      const Diff dd = compare(f.layouts[k], got.words[k], want,
                              e.name + " frame " + std::to_string(i) + " node " + std::to_string(k));
      total.add(dd);
      if (!dd.length) ++surfaces, steps += x.steps, bytes += 4 * std::uint64_t(want.size());
    }
    for (std::size_t j = 0; j < matched.size(); ++j)
      EXPECT_EQ(matched[j], 1) << e.name << " frame " << i << ": node " << j << " is no draw of the frame";
  }
  std::printf("{\"arm\": \"%s\", \"entry\": \"%s\", \"evaluator\": \"%s\", \"executor\": \"%s\", \"frames\": %llu, "
              "\"surfaces\": %llu, \"expected_surfaces\": %llu, \"steps\": %llu, \"expected_steps\": %llu, "
              "\"compared\": %d, \"differ_a\": %llu, \"differ_f\": %llu, \"differ_i\": %llu, \"differ_s\": %llu, "
              "\"differ_length\": %llu, \"bytes_compared\": %llu, \"warm_s\": %.3f, \"node_s\": %.2f, \"oracle_s\": %.2f}\n",
              arm, e.name.c_str(), name(ev), tk::executor().c_str(), (unsigned long long)frames,
              (unsigned long long)surfaces, (unsigned long long)expected_surfaces, (unsigned long long)steps,
              (unsigned long long)expected_steps, orc ? 1 : 0, (unsigned long long)total.a, (unsigned long long)total.f,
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
    static std::vector<Entry> c = corpus(dev_->deviceClass());
    return c;
  }
  std::unique_ptr<gpu::Device> dev_;
  std::uint64_t runs_before_ = 0;
  std::map<std::string, std::uint32_t> exempted_before_;
};

// D19: every node equals today's Prepass, word for word, under each evaluator: the fused form (production), and over
// the covering subset (validated) the separate form too (today's four fix-up and flags pipelines, the re-sit's
// comparison arm, validated before its timed use).
TEST_F(Check, IdentityWithTodaysPrepass) {
  std::vector<Form> forms = {Form::Fused};
  if (covering()) forms.push_back(Form::Separate);
  for (Form form : forms)
    for (Evaluator ev : evaluators())
      for (Entry& e : entries()) {
        Options o;
        o.form = form;
        const Diff d = run_entry(*dev_, e, ev, o, form == Form::Fused ? "identity" : "identity-separate");
        EXPECT_EQ(d.total(), 0u) << e.name << " " << name(ev) << (form == Form::Fused ? "" : " separate");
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

// D21 under the fused form: chunks of 7 units (one microsecond a unit, dispatch_ns 7 us), which straddle a step's main
// and seam units and its step boundaries, give the uncut oracle's bytes; each is one dispatch of its units.
TEST_F(Check, AStraddlingCutGivesTheSameBytes) {
  constexpr std::uint64_t kUnits = 7;
  std::uint64_t dispatched = 0, straddled = 0;
  Options o;
  Coefficients unit;
  unit.name = "one microsecond a unit";
  for (int p = 0; p < 3; ++p) unit.group_fs[p] = Coefficients::Fs::fs(1'000'000'000);
  o.coefficients = unit;
  o.observe = [&](Pass, const Options::Dispatched& d) {
    ++dispatched;
    const ExprPush& q = d.push;
    const bool across_steps = q.unit_base / q.units_a_step != (q.unit_end - 1) / q.units_a_step;
    const bool across_seam = q.unit_base % q.units_a_step < q.main_units && (q.unit_end - 1) % q.units_a_step >= q.main_units;
    straddled += across_steps || across_seam;
  };
  std::printf("{\"arm\": \"straddling-cut\", \"units\": %llu}\n", (unsigned long long)kUnits);
  for (Evaluator ev : evaluators())
    for (Entry& e : entries()) {
      const Diff d = run_entry(*dev_, e, ev, o, "straddling-cut", {{"dispatch_ns", kUnits * 1000}});
      EXPECT_EQ(d.total(), 0u) << e.name << " " << name(ev);
    }
  EXPECT_GT(dispatched, 0u);
  EXPECT_GT(straddled, 0u) << "no chunk straddled a step or a step's main and seam units";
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
      uncut.name = "fold: a picosecond a unit";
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
      EXPECT_EQ(d.total(), 0u);
      EXPECT_EQ(dispatched, 3u) << "one dispatch a pass, uncut";
      EXPECT_EQ(folded, (std::set<int>{int(Pass::Evaluate), int(Pass::Fixup), int(Pass::Flags)}))
          << "every pass's second row partly filled";
    }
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
      regions::ProducerCounts n;
      regions::CounterScope scope(&n);
      const Products got = run_frame(f);
      ASSERT_TRUE(got.error.empty()) << got.error;
      ASSERT_EQ(got.words.size(), 2u);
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
// only the Kernel implementation's are created: its fixed pipelines and one kernel per structure. The fixed ones are
// fix-up's and flags' own: two in the fused form (production), four in the separate form (each pass's main and seam
// pipelines). They are timed on their own, from a package of no structure, and reported apart. The counts hold on every
// device, the trace devices included, and over every entry with a structure (the fixtures too, so that a run without
// packages still checks them); the timing line is the scenes' report.
TEST_F(Check, WarmCostPerStructure) {
  std::uint64_t checked = 0;
  for (Form form : {Form::Fused, Form::Separate}) {
    Options o;
    o.form = form;
    const std::size_t fixed = form == Form::Fused ? 2 : 4;
    const char* form_name = form == Form::Fused ? "fused" : "separate";
    std::string error;
    const auto base = base_registry(o, false).freeze();
    const auto base_set = Pipelines::warm(*base, *dev_, nullptr, &error);
    ASSERT_TRUE(base_set) << error;
    const auto empty = kernel_registry_from(*base, Package::open({}, {}), o);
    auto t0 = Clock::now();
    const auto fixed_set = Pipelines::warm(*empty, *dev_, base_set.get(), &error);
    const double fixed_s = since(t0);
    ASSERT_TRUE(fixed_set) << error;
    EXPECT_EQ(fixed_set->created(), fixed) << "the Kernel implementation's fixed pipelines alone, " << form_name;
    for (Entry& e : entries()) {
      if (e.package->structures().empty()) continue;
      const auto reg = kernel_registry_from(*base, e.package, o);
      t0 = Clock::now();
      const auto set = Pipelines::warm(*reg, *dev_, base_set.get(), &error);
      const double s = since(t0);
      ASSERT_TRUE(set) << error;
      ++checked;
      const std::size_t n = e.package->structures().size();
      EXPECT_EQ(set->created(), fixed + n) << "only the hook's pipelines are created: " << e.name << ", " << form_name;
      if (e.name.rfind("fixture", 0) == 0) continue;
      std::printf("{\"warm\": \"%s\", \"form\": \"%s\", \"executor\": \"%s\", \"structures\": %zu, \"created\": %zu, "
                  "\"seconds\": %.3f, \"fixed_seconds\": %.3f, \"seconds_per_structure\": %.3f}\n",
                  e.name.c_str(), form_name, tk::executor().c_str(), n, set->created(), s, fixed_s,
                  std::max(0.0, s - fixed_s) / double(n));
      std::fflush(stdout);
    }
  }
  EXPECT_GT(checked, 0u) << "no entry with a structure: the per-structure count checked nothing";
}

// ---- The timed sweep (PLD_EXPRNODES_SWEEP=fit|judge; check.sh's `sweep` and `judge` modes, unvalidated, each after
// the validated cover).
//
// The points vary each term of the cost on its own, at least at two values, with chunk sizes set by N3's lowering
// (fit: a fixture row of one microsecond a unit and nothing else, with dispatch_ns at k microseconds; judge: the table's
// rows as declared, under dispatch_ns of 8 ms and 1 ms):
//   operations (evaluate's kEvaluations): one 128 x 128 grid, one step, S5 E09, S5 E15 and epicycles 200 (a loop; the
//     corpus's most operations), two chunk sizes;
//   units and dispatches (every pass's fixed and unit terms): the time-dependent surface of fewest operations on 16 x 16 and 512 x 512,
//     at 1 and 8 steps, two chunk sizes (chunks across steps record up to three rectangles a grid);
//   the seam scan (flags' kSeamScan): the same surface on 2 x 8,192, 2 x 32,768 and 2 x 65,536 (129 to 1,025 seam
//     words a step), two chunk sizes.
// That is 20 points an evaluator, 40 in all. Each point runs 8 times a sweep: the first is a warm-up and is discarded,
// and each dispatch, matched across repeats by (pass, chunk index), is judged by the median of the other 7; the sweep
// runs twice over every point, interleaved, so the second sees another thermal and scheduler state. Every dispatch is
// timed on its own (InstanceContext::time_each_dispatch, graph::check::dispatch_times).
// Per evaluator and pass, a dispatch of d rectangles over k units (and w: the evaluate pass's sample-operations, the
// flags pass's seam words read) is modelled as d * fixed + k * unit + w * coefficient.
//   fit:   least squares over the medians of both sweeps, raised until it is at or above every median of every point in
//          either sweep, then by 10% (the headroom): the row printed, with per point, sweep and pass the largest median
//          over its fitted and envelope values and the largest single sample over the envelope. Diagnostic only: the
//          raw record's sweep_raw lines carry their form; tools/expr_refit.py fits only a fused log, so this sweep's
//          (the separate form's rectangles) is refused there: the rows come from the stamp-free calibration.
//   judge: N3's judgement per sweep and point (medians judge, single samples print): (b), graph::check::
//          judge_dispatches over the per-dispatch brackets, any median over the bound in force; (a), graph::check::
//          judge_runs over an execution of its own with one bracket a pass template (stamp-free), a Calibrated run's
//          median less the bracket constant over its chunks' summed estimates.

struct Timed {
  Pass pass;
  double d, k, w;  // rectangles, units, the pass's count term (sample-operations, seam words read, or 0)
  double ps;       // the median
};

/// Least squares over the columns `use` of (d, k, w), negatives clamped to 0 and refitted without them.
std::array<double, 3> least_squares(const std::vector<Timed>& t, std::array<bool, 3> use) {
  for (int round = 0; round < 3; ++round) {
    std::vector<int> cols;
    for (int j = 0; j < 3; ++j)
      if (use[j]) cols.push_back(j);
    const std::size_t n = cols.size();
    // Each column scaled by its largest value before the elimination (d, k and w differ by many orders), and the
    // solution scaled back.
    double scale[3] = {1, 1, 1};
    for (const Timed& x : t) {
      const double v[3] = {x.d, x.k, x.w};
      for (int j = 0; j < 3; ++j) scale[j] = std::max(scale[j], std::abs(v[j]));
    }
    std::vector<std::vector<double>> a(n, std::vector<double>(n + 1, 0));
    for (const Timed& x : t) {
      const double v[3] = {x.d / scale[0], x.k / scale[1], x.w / scale[2]};
      for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) a[i][j] += v[cols[i]] * v[cols[j]];
        a[i][n] += v[cols[i]] * x.ps;
      }
    }
    for (std::size_t i = 0; i < n; ++i) {  // Gaussian elimination with partial pivoting
      std::size_t best = i;
      for (std::size_t r = i + 1; r < n; ++r)
        if (std::abs(a[r][i]) > std::abs(a[best][i])) best = r;
      std::swap(a[i], a[best]);
      if (std::abs(a[i][i]) < 1e-30) continue;
      for (std::size_t r = 0; r < n; ++r) {
        if (r == i) continue;
        const double f = a[r][i] / a[i][i];
        for (std::size_t c = i; c <= n; ++c) a[r][c] -= f * a[i][c];
      }
    }
    std::array<double, 3> out{0, 0, 0};
    bool negative = false;
    for (std::size_t i = 0; i < n; ++i) {
      out[cols[i]] = std::abs(a[i][i]) < 1e-30 ? 0 : a[i][n] / a[i][i] / scale[cols[i]];
      if (out[cols[i]] < 0) negative = true, use[cols[i]] = false;
    }
    if (!negative) return out;
  }
  return {0, 0, 0};
}

double estimate(const Timed& t, const std::array<double, 3>& c) { return t.d * c[0] + t.k * c[1] + t.w * c[2]; }

double median(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  return v.empty() ? 0 : v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
}

TEST_F(Check, SweepFitsAnUpperEnvelope) {
  const char* m = std::getenv("PLD_EXPRNODES_SWEEP");
  if (!m || !*m) GTEST_SKIP() << "the timed sweep runs only under PLD_EXPRNODES_SWEEP=fit or judge";
  const std::string mode = m;
  if (mode == "calibrate") GTEST_SKIP() << "the stamp-free calibration is CalibrateStampFree's";
  ASSERT_TRUE(mode == "fit" || mode == "judge") << mode;
  ASSERT_TRUE(dev_->facts().timestamps) << "the sweep needs a device that reports timestamps";
  const bool fit = mode == "fit";
  const gpu::DeviceClass cls = dev_->deviceClass();
  // Only Metal's own timings on apple_tile, unvalidated, can calibrate a row or judge one. A trace device fabricates
  // its times: it runs the whole path as a diagnostic, marked ineligible; any other ineligible executor fails.
  const std::string executor = tk::executor();
  const bool eligible =
      executor == "metal" && cls == gpu::DeviceClass::AppleTile && !dev_->validationState().on();
  if (!eligible)
    ASSERT_EQ(executor.rfind("trace", 0), 0u)
        << "the timed sweep runs on metal, apple_tile, without validation (executor " << executor << ", validation "
        << dev_->validationState().on() << ")";
  constexpr unsigned kRuns = 8;    // a warm-up, discarded, then 7 judged by their median
  constexpr unsigned kSweeps = 2;  // two passes over every point
  constexpr double kHeadroom = 1.10;

  // The surfaces. The units and seam-scan points take the time-dependent surface of fewest operations (so steps
  // matter); the operations points, at one step, take three fixtures across the corpus's range of operations, its
  // most included: S5 E09, S5 E15 and epicycles 200 (a loop).
  struct Pick {
    SurfaceCase c;
    std::uint32_t lc = 0;
    std::uint64_t ops = 0, tape_ops = 0;
  };
  std::vector<Pick> pool;
  for (SurfaceCase& c : corpus_cases()) {
    std::string e;
    auto l = expr::lower(c.graph, c.outputs, 2, e);
    if (!l) continue;
    auto t = expr::compile_tape(*l, e);
    pool.push_back({std::move(c), l->leaf_count, operations_of(*l), t ? tape_operations(t->words) : 0});
  }
  ASSERT_FALSE(pool.empty());
  std::sort(pool.begin(), pool.end(), [](const Pick& a, const Pick& b) { return a.ops < b.ops; });
  const Pick* fewest = nullptr;
  for (const Pick& p : pool)
    if (p.lc && !fewest) fewest = &p;
  const auto named = [&](const std::string& n) -> const Pick* {
    for (const Pick& p : pool)
      if (p.c.name == n) return &p;
    return nullptr;
  };
  const Pick* const e09 = named("S5 E09");
  const Pick* const e15 = named("S5 E15");
  const Pick* const s200 = named("epicycles 200 (a loop)");
  const Pick* const cylinder = named("seam cylinder, u");  // closed in U: a long seam with 3 or more U samples
  ASSERT_TRUE(fewest && e09 && e15 && s200 && cylinder) << "the sweep's surfaces are missing from the corpus";
  for (const Pick* p : {fewest, e09, e15, s200, cylinder})
    std::printf("{\"sweep_surface\": \"%s\", \"tape_operations\": %llu, \"kernel_operations\": %llu}\n",
                p->c.name.c_str(), (unsigned long long)p->tape_ops, (unsigned long long)p->ops);

  Options o;
  // The per-dispatch sweep reads the separate form's rectangles (its coverage and its dispatch columns are rects'); the
  // evaluate pass is one fused dispatch a chunk in both forms.
  o.form = Form::Separate;
  Coefficients unit_fixture;
  unit_fixture.name = "sweep: one microsecond a unit";
  for (int p = 0; p < 3; ++p) unit_fixture.group_fs[p] = Coefficients::Fs::fs(1'000'000'000);
  if (fit) o.coefficients = unit_fixture;
  std::printf("{\"sweep\": \"%s\", \"eligible\": %s, \"executor\": \"%s\", \"class\": \"%s\", \"coefficients\": "
              "\"%s\", \"runs\": %u, \"discarded\": 1, \"sweeps\": %u, \"headroom\": %.2f}\n",
              mode.c_str(), eligible ? "true" : "false", executor.c_str(), gpu::className(cls),
              fit ? unit_fixture.name : "the table's (coefficients())", kRuns, kSweeps, kHeadroom);

  struct Point {
    std::string name;
    Evaluator ev;
    std::shared_ptr<const scene::FrameDescription> frame;
    std::shared_ptr<const Package> pkg;
    std::shared_ptr<Resources> res;
    std::shared_ptr<const RegistrySnapshot> reg;
    std::shared_ptr<const Pipelines> warmed;
    StreamsLayout l;
    std::uint32_t steps = 1;
    std::uint64_t ops = 0;          // the evaluator's operations a sample
    std::uint64_t dispatch_ns = 0;  // the bound that sets its chunks
    std::uint32_t u = 0, v = 0;
    std::string coverage;  // a chunk shape the point must record (Shape::coverage)
  };
  struct Shape {
    const Pick* pick;
    std::uint32_t u, v, steps;
    const char* term;
    std::vector<std::uint64_t> ks = {};  // fit: the chunk sizes, in units (none: about a quarter and a 32nd)
    std::string coverage = {};           // a chunk shape the point must record, on fix-up and flags
    bool one_size = false;               // two sizes are not promised (both clip to the 6 ms cap)
  };
  // split-steps: 16 x 16 x 8 has 4 main groups and 1 seam group a step; a chunk of 11 units, [11, 22), records a main
  // tail, a whole main row, a main head and a two-step seam rectangle. long-seam: 5 x 8,192 on a cylinder closed in U
  // has 640 main groups and 129 seam groups; chunks of 64 and 128 units leave whole seam-only chunks ([640, 704),
  // [640, 768)) with the decision and the closed-seam copy active.
  const std::vector<Shape> shapes = {
      {e09, 128, 128, 1, "operations"},     {e15, 128, 128, 1, "operations"},   {s200, 128, 128, 1, "operations"},
      {fewest, 16, 16, 1, "units"},         {fewest, 16, 16, 8, "units"},       {fewest, 512, 512, 1, "units"},
      {fewest, 512, 512, 8, "units"},       {fewest, 2, 8192, 1, "seam scan"},  {fewest, 2, 32768, 1, "seam scan"},
      {fewest, 2, 65536, 1, "seam scan", {}, {}, true},
      {fewest, 16, 16, 8, "split steps", {11, 7}, "split-steps"},
      {cylinder, 5, 8192, 1, "long seam", {64, 128}, "seam-only"}};
  std::vector<Point> points;
  std::string error;
  for (Evaluator ev : evaluators()) {
    // One package and one registry per evaluator; every shape's frame shares them.
    auto res = std::make_shared<Resources>();
    std::vector<std::shared_ptr<const scene::FrameDescription>> frames;
    for (const Shape& sh : shapes) {
      SurfaceCase c = sh.pick->c;
      c.u = sh.u, c.v = sh.v;
      std::vector<float> times;
      for (std::uint32_t k = 0; k < sh.steps; ++k) times.push_back(0.1f * float(k));
      c.leaves = leaves_at(sh.pick->lc, times);
      frames.push_back(frame_of({kernel_draw(c, *res, sh.pick->lc)}, sh.steps));
    }
    auto pkg = Package::open(res->fn(), surfaces_of(frames));
    auto reg = ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(pkg, o);
    auto warmed = Pipelines::warm(*reg, *dev_, nullptr, &error);
    ASSERT_TRUE(warmed) << error;
    // fit's admission and preflights read the provisional rows, judge's the table (sweep_admission_rows).
    const Coefficients table = sweep_admission_rows(fit, cls, ev);
    for (std::size_t i = 0; i < shapes.size(); ++i) {
      const Shape& sh = shapes[i];
      const StreamsLayout l = streams_layout(sh.u, sh.v, sh.steps);
      const Surface* surface = pkg->find(frames[i]->scene3->draw(0).kernel.kernel,
                                         outputs_hash(frames[i]->scene3->draw(0).kernel.outputs));
      ASSERT_TRUE(surface && surface->error.empty());
      const std::uint64_t ops = ev == Evaluator::Tape ? surface->tape_operations : surface->operations;
      const auto counts = counts_of(l, ops);
      // The most units one chunk may hold on every pass within 6 ms by the table's estimate (a deep tape's one
      // dispatch is about 4.3 ms of depth alone).
      std::uint64_t most_units = UINT64_MAX;
      for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
        std::uint64_t lo = 0, hi = extent(p, l);
        while (lo < hi) {
          const std::uint64_t k = lo + (hi - lo + 1) / 2;
          if (single_ps(p, table, counts, l, k) <= 6'000'000'000ull) lo = k;
          else hi = k - 1;
        }
        most_units = std::min(most_units, lo);
      }
      const std::uint64_t whole = extent(Pass::Fixup, l);
      const std::string base = std::string(name(ev)) + " " + sh.term + " " + sh.pick->c.name + " " +
                               std::to_string(sh.u) + "x" + std::to_string(sh.v) + " steps " + std::to_string(sh.steps);
      std::vector<std::uint64_t> bounds;
      std::string dropped;  // what the manifest names as not run, and why
      if (fit) {
        std::set<std::uint64_t> ks;
        if (!sh.ks.empty()) {
          for (std::uint64_t k : sh.ks) {
            ASSERT_LE(k, most_units) << base << ": a forced chunk of " << k << " units is over 6 ms by the table";
            ks.insert(k);
          }
        } else {
          for (std::uint64_t parts : {4u, 32u})
            ks.insert(std::min(most_units, std::max<std::uint64_t>(1, (whole + parts - 1) / parts)));
        }
        for (std::uint64_t k : ks)
          if (k && (whole + k - 1) / k <= 256) bounds.push_back(k * 1000);
          else dropped += "k " + std::to_string(k) + ": none, or more than 256 chunks; ";
        if (bounds.size() < 2 && !sh.one_size)
          ADD_FAILURE() << base << ": two chunk sizes are promised, " << bounds.size() << " are feasible (" << dropped
                        << "both clip to " << most_units << " units)";
      } else {
        for (std::uint64_t b : {8'000'000ull, 1'000'000ull}) {
          std::uint64_t chunks = 0;
          for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
            std::uint64_t lo = 0, hi = extent(p, l);
            while (lo < hi) {
              const std::uint64_t k = lo + (hi - lo + 1) / 2;
              if (single_ps(p, table, counts, l, k) <= b * 1000) lo = k;
              else hi = k - 1;
            }
            chunks = std::max(chunks, lo ? (extent(p, l) + lo - 1) / lo : UINT64_MAX);
          }
          if (chunks <= 256) bounds.push_back(b);
          else dropped += "dispatch_ns " + std::to_string(b) + ": more than 256 chunks; ";
        }
      }
      std::string listed;
      for (std::uint64_t b : bounds) listed += (listed.empty() ? "" : ", ") + std::to_string(b);
      std::printf("{\"sweep_manifest\": \"%s\", \"dispatch_ns\": [%s], \"one_size_named\": %s, \"dropped\": \"%s\"}\n",
                  base.c_str(), listed.c_str(), sh.one_size ? "true" : "false", dropped.c_str());
      // Every shape has a feasible point, in fit and in judge alike (no exception is declared): a shape the table makes
      // infeasible at both bounds, or past 256 chunks, fails by name rather than leaving the judge on other points.
      ASSERT_FALSE(bounds.empty()) << base << ": no feasible point (" << dropped << ")";
      for (std::uint64_t b : bounds) {
        if (fit && std::string(sh.term) == "operations") {
          // No timed dispatch may hold the GPU past apple_tile's 8 ms: the longest evaluate chunk at 320 ps a
          // sample-operation (Tape's provisional figure, for either evaluator) plus the table's fixed and unit terms
          // must be under it before the point runs.
          Coefficients at = table;
          at.operation_fs = Coefficients::Fs::fs(320'000);
          const std::uint64_t k = b / 1000;
          const double longest_ms = double(single_ps(Pass::Evaluate, at, counts, l, k)) / 1e9;
          std::printf("{\"sweep_operations_point\": \"%s\", \"dispatch_ns\": %llu, \"units\": %llu, "
                      "\"operations\": %llu, \"longest_dispatch_ms_at_320ps\": %.2f}\n",
                      base.c_str(), (unsigned long long)b, (unsigned long long)k, (unsigned long long)ops, longest_ms);
          ASSERT_LT(longest_ms, 8.0) << base << ": a chunk would hold the GPU past 8 ms";
        }
        if (fit && !sh.coverage.empty()) {
          // The table's longest fix-up and flags dispatch at this chunk size, under 8 ms before the point runs.
          const std::uint64_t k = b / 1000;
          const double fixup_ms = double(single_ps(Pass::Fixup, table, counts, l, k)) / 1e9,
                       flags_ms = double(single_ps(Pass::Flags, table, counts, l, k)) / 1e9;
          std::printf("{\"sweep_coverage_point\": \"%s\", \"dispatch_ns\": %llu, \"units\": %llu, \"seam_words\": %llu, "
                      "\"longest_fixup_ms\": %.3f, \"longest_flags_ms\": %.3f}\n",
                      base.c_str(), (unsigned long long)b, (unsigned long long)k, (unsigned long long)l.seam_words,
                      fixup_ms, flags_ms);
          ASSERT_LT(std::max(fixup_ms, flags_ms), 8.0) << base << ": a chunk would hold the GPU past 8 ms";
        }
        points.push_back({base + " dispatch_ns " + std::to_string(b), ev, frames[i], pkg, res, reg, warmed, l, sh.steps,
                          ops, b, sh.u, sh.v, sh.coverage});
      }
    }
  }
  std::printf("{\"sweep_points\": %zu}\n", points.size());
  std::fflush(stdout);

  // samples[sweep][point][(pass, chunk index)] -> the judged runs' times, and the dispatch's shape and estimate.
  struct Seen {
    Pass pass;
    double d = 0, k = 0, w = 0;
    std::uint64_t estimate_ps = 0;
    std::vector<double> ps;
  };
  std::vector<std::vector<std::map<std::pair<int, std::uint32_t>, Seen>>> samples(
      kSweeps, std::vector<std::map<std::pair<int, std::uint32_t>, Seen>>(points.size()));
  // The manifest's chunk keys per point: every (pass, chunk index) the lowering cut, read from the first warm-up's
  // instance; every sweep must time every one of them 7 times.
  std::vector<std::set<std::pair<int, std::uint32_t>>> expected(points.size());
  std::vector<bool> covered(points.size(), false);
  // executions[sweep][point][run]: the node's dispatches as each execution measured them.
  std::vector<std::vector<std::vector<std::vector<check::DispatchTime>>>> executions(
      kSweeps, std::vector<std::vector<std::vector<check::DispatchTime>>>(points.size()));
  // runs[sweep][point][run]: judge's (a), each execution's per-pass brackets (every unit's runs, the empty ones with
  // them), from an execution of its own beside the per-dispatch one.
  std::vector<std::vector<std::vector<std::vector<check::RunTime>>>> runs(
      kSweeps, std::vector<std::vector<std::vector<check::RunTime>>>(points.size()));
  std::size_t unanswered = 0;
  for (unsigned sweep = 0; sweep < kSweeps; ++sweep)
    for (unsigned run = 0; run < kRuns; ++run)
      for (std::size_t pi = 0; pi < points.size(); ++pi) {
        const Point& pt = points[pi];
        if (!fit) {
          FrameSetup g(*dev_, pt.reg, pt.frame, pt.pkg, *pt.res, pt.steps, Answer::Keep, pt.warmed,
                       {{"dispatch_ns", pt.dispatch_ns}});
          ASSERT_TRUE(g.error.empty()) << pt.name << ": " << g.error;
          const check::RunExecution x = execute_runs(g, pt.name);
          EXPECT_EQ(x.error, "") << pt.name;
          runs[sweep][pi].emplace_back();
          for (const check::RunTimes& u : x.units) {
            EXPECT_EQ(u.error, "") << pt.name;
            runs[sweep][pi].back().insert(runs[sweep][pi].back().end(), u.runs.begin(), u.runs.end());
          }
        }
        FrameSetup f(*dev_, pt.reg, pt.frame, pt.pkg, *pt.res, pt.steps, Answer::Keep, pt.warmed,
                     {{"dispatch_ns", pt.dispatch_ns}});
        ASSERT_TRUE(f.error.empty()) << pt.name << ": " << f.error;
        f.ic.time_each_dispatch = true;
        const Products got = run_frame(f, [&](const Instance& in, std::uint32_t ui, const gpu::Recording& rec) {
          const Unit& u = in.units[ui];
          const check::DispatchTimes t = check::dispatch_times(*dev_, in, ui, rec, pt.name);
          EXPECT_EQ(t.error, "") << pt.name;
          if (fit) unanswered += t.unanswered;  // judge: N3 counts the judged executions' own, after the warm-up
          // The node's record calls of this execution, for N3's judgement (judge_dispatches discards the warm-up).
          if (ui == 0) executions[sweep][pi].emplace_back();
          for (const check::DispatchTime& x : t.dispatches)
            if (x.label.rfind(std::string(kKind) + "#", 0) == 0) executions[sweep][pi].back().push_back(x);
          if (run == 0) {  // the warm-up: the manifest's keys and the coverage the point promises
            if (sweep != 0) return;
            std::map<int, int> fixup_flags;  // pass -> chunks recording the promised shape
            for (std::uint32_t pi2 = 0; pi2 < u.passes.size(); ++pi2) {
              const PassSite& site = u.passes[pi2];
              if (site.kind != PassSite::Kind::Work || pi2 >= u.labels.passes.size() ||
                  u.labels.passes[pi2].rfind(std::string(kKind) + "#", 0) != 0)
                continue;
              const Pass p = Pass(site.tmpl);
              expected[pi].insert({int(p), site.chunk.index});
              if (p == Pass::Evaluate) continue;
              const std::uint64_t end = site.chunk.end ? site.chunk.end : extent(p, pt.l);
              const auto rs = rects(p, pt.l, site.chunk.begin, end);
              std::size_t mains = 0, seams = 0, seam_steps = 0;
              for (const Rect& rc : rs) (rc.seam ? seams : mains) += 1, seam_steps += rc.seam ? rc.steps : 0;
              if (pt.coverage == "split-steps" && mains == 3 && seams == 1 && seam_steps == 2) ++fixup_flags[int(p)];
              if (pt.coverage == "seam-only" && mains == 0 && seams >= 1) ++fixup_flags[int(p)];
            }
            covered[pi] = fixup_flags[int(Pass::Fixup)] > 0 && fixup_flags[int(Pass::Flags)] > 0;
            return;
          }
          for (const check::DispatchTime& x : t.dispatches) {
            if (!x.measured_ns || x.label.rfind(std::string(kKind) + "#", 0) != 0) continue;
            const PassSite& site = u.passes[x.pass];
            const Pass p = Pass(site.tmpl);
            const std::uint64_t end = site.chunk.end ? site.chunk.end : extent(p, pt.l);
            const auto rs = rects(p, pt.l, site.chunk.begin, end);
            double w = 0;
            for (const Rect& rc : rs) {
              if (p == Pass::Evaluate && !rc.seam)
                w += double(rc.steps) *
                     double(std::min<std::uint64_t>(pt.l.count, std::uint64_t(rc.group + rc.groups) * 64) -
                            std::uint64_t(rc.group) * 64) *
                     double(pt.ops);
              if (p == Pass::Flags && rc.seam) w += double(rc.steps) * double(rc.groups) * 64.0 * double(pt.l.seam_words);
            }
            Seen& seen = samples[sweep][pi][{int(p), site.chunk.index}];
            seen.pass = p, seen.d = p == Pass::Evaluate ? 1.0 : double(rs.size()), seen.k = double(end - site.chunk.begin);
            seen.w = w;
            seen.estimate_ps = x.estimate_ps ? *x.estimate_ps : 0;
            seen.ps.push_back(double(*x.measured_ns) * 1000);
          }
        });
        EXPECT_TRUE(got.error.empty()) << pt.name << ": " << got.error;
      }
  EXPECT_EQ(unanswered, 0u) << "the device did not answer every bracket";
  // The manifest, fail closed (fit: the record a refit reads): every point timed on every expected key in every sweep,
  // each 7 times, and each promised chunk shape recorded (split-steps by the size of 11 units, seam-only by both).
  // Judge leaves the judged executions' validation to N3's judgement, which discards the warm-up first.
  std::size_t expected_keys = 0;
  for (std::size_t pi = 0; pi < points.size(); ++pi) {
    std::set<int> passes;
    for (const auto& k : expected[pi]) passes.insert(k.first);
    if (fit) EXPECT_EQ(passes.size(), 3u) << points[pi].name << ": the warm-up recorded " << passes.size() << " passes";
    expected_keys += expected[pi].size();
    for (unsigned sweep = 0; sweep < kSweeps && fit; ++sweep) {
      std::set<std::pair<int, std::uint32_t>> seen_keys;
      for (const auto& [key, seen] : samples[sweep][pi]) seen_keys.insert(key);
      EXPECT_EQ(seen_keys, expected[pi]) << points[pi].name << ": sweep " << sweep << " timed " << seen_keys.size()
                                          << " of " << expected[pi].size() << " expected chunks";
    }
    // The forced cuts are fit's; judge checks the cuts the table produces (printed, not required).
    const bool must = fit && (points[pi].coverage == "seam-only" ||
                              (points[pi].coverage == "split-steps" && points[pi].dispatch_ns == 11'000));
    if (must) EXPECT_TRUE(covered[pi]) << points[pi].name << ": the promised " << points[pi].coverage
                                       << " chunk was not recorded on fix-up and flags";
    if (!points[pi].coverage.empty())
      std::printf("{\"sweep_coverage\": \"%s\", \"shape\": \"%s\", \"recorded\": %s}\n", points[pi].name.c_str(),
                  points[pi].coverage.c_str(), covered[pi] ? "true" : "false");
  }
  std::printf("{\"sweep_manifest_keys\": %zu, \"points\": %zu}\n", expected_keys, points.size());
  // The raw record: one line per (sweep, point, pass, chunk) with every judged sample, tagged with the form it was
  // recorded in (tools/expr_refit.py fits only a fused log and refuses this separate one by name).
  std::size_t raw = 0;
  for (unsigned sweep = 0; sweep < kSweeps; ++sweep)
    for (std::size_t pi = 0; pi < points.size(); ++pi)
      for (const auto& [key, seen] : samples[sweep][pi]) {
        std::string ps;
        for (double x : seen.ps) ps += (ps.empty() ? "" : ", ") + std::to_string(std::uint64_t(x));
        std::printf("{\"sweep_raw\": \"%s\", \"eligible\": %s, \"form\": \"%s\", \"evaluator\": \"%s\", \"u\": %u, \"v\": %u, \"steps\": %u, "
                    "\"seam_words\": %llu, \"operations\": %llu, \"dispatch_ns\": %llu, \"sweep\": %u, "
                    "\"pass\": %d, \"chunk\": %u, \"d\": %.0f, \"k\": %.0f, \"w\": %.0f, \"estimate_ps\": %llu, "
                    "\"samples_ps\": [%s], \"n\": %zu, \"median_ps\": %.0f}\n",
                    points[pi].name.c_str(), eligible ? "true" : "false", o.form == Form::Fused ? "fused" : "separate",
                    name(points[pi].ev), points[pi].u,
                    points[pi].v, points[pi].steps, (unsigned long long)points[pi].l.seam_words,
                    (unsigned long long)points[pi].ops, (unsigned long long)points[pi].dispatch_ns, sweep,
                    key.first, key.second, seen.d, seen.k, seen.w, (unsigned long long)seen.estimate_ps, ps.c_str(),
                    seen.ps.size(), median(seen.ps));
        ++raw;
        if (fit) EXPECT_EQ(seen.ps.size(), kRuns - 1) << points[pi].name << " pass " << key.first << " chunk " << key.second;
      }
  std::printf("{\"sweep_raw_lines\": %zu}\n", raw);
  std::fflush(stdout);

  if (!fit) {
    // N3's judgement, per sweep and point. (b), graph::check::judge_dispatches, over every record call bracketed on its
    // own: its median against the one-dispatch bound. No per-dispatch intervals are passed: a call of n > 1 dispatches
    // over the bound fails by name under N3's rule. (a), graph::check::judge_runs, stamp-free: each pass template's
    // run, bracketed once, its median less the empty bracket against the sum of its chunks' estimates; a Calibrated run
    // (apple_tile's fix-up and flags) gets no verdict, by name, until N3's out-of-range bound lands, and a Provisional
    // one over its sum is a finding.
    std::size_t judged = 0, bound = 0, findings = 0, errors = 0, runs_judged = 0, envelope = 0, run_findings = 0,
                no_verdicts = 0;
    for (unsigned sweep = 0; sweep < kSweeps; ++sweep)
      for (std::size_t pi = 0; pi < points.size(); ++pi) {
        const check::DispatchJudgement j = check::judge_dispatches(*dev_, points[pi].name, executions[sweep][pi]);
        EXPECT_EQ(j.error, "") << points[pi].name << " sweep " << sweep;
        EXPECT_TRUE(j.judged || !eligible) << points[pi].name << ": " << (j.lines.empty() ? "" : j.lines[0]);
        EXPECT_EQ(j.unanswered, 0u) << points[pi].name << " sweep " << sweep;
        judged += j.compared, bound += j.bound_failures.size();
        findings += j.calibration_findings.size(), errors += !j.error.empty();
        for (const auto& l : j.bound_failures) std::printf("%s\n", l.c_str());
        for (const auto& l : j.calibration_findings) std::printf("%s\n", l.c_str());
        const check::RunJudgement r =
            check::judge_runs(*dev_, points[pi].name, runs[sweep][pi], check::RunGranularity::Pass, {});
        EXPECT_EQ(r.error, "") << points[pi].name << " sweep " << sweep;
        EXPECT_EQ(r.unanswered, 0u) << points[pi].name << " sweep " << sweep;
        EXPECT_EQ(r.runs.size(), 3u) << points[pi].name << ": one run a pass template";
        runs_judged += r.compared, envelope += r.envelope_failures.size();
        run_findings += r.calibration_findings.size(), no_verdicts += r.no_verdicts.size(), errors += !r.error.empty();
        for (const auto& l : r.lines) std::printf("%s\n", l.c_str());
        for (const auto& l : r.envelope_failures) std::printf("%s\n", l.c_str());
        for (const auto& l : r.calibration_findings) std::printf("%s\n", l.c_str());
        // No B is supplied (N3's line names that): apple_tile's calibrated fix-up and flags rows hold only inside their
        // sitting's swept ranges, and these points reach past them, so they get no verdict until N3's out-of-range
        // bound lands; supplying B with that check is a row of its own.
        for (const auto& l : r.no_verdicts)
          std::printf("%s; no verdict until the out-of-range bound lands (N3)\n", l.c_str());
        if (!eligible) continue;
        EXPECT_FALSE(j.failed()) << points[pi].name << " sweep " << sweep;
        EXPECT_FALSE(r.failed()) << points[pi].name << " sweep " << sweep;
      }
    std::printf("{\"judge\": \"%s\", \"eligible\": %s, \"judged\": %zu, \"bound_failures\": %zu, "
                "\"calibration_findings\": %zu, \"runs_judged\": %zu, \"envelope_failures\": %zu, "
                "\"run_findings\": %zu, \"no_verdicts\": %zu, \"errors\": %zu}\n",
                gpu::className(cls), eligible ? "true" : "false", judged, bound, findings, runs_judged, envelope,
                run_findings, no_verdicts, errors);
    std::fflush(stdout);
    EXPECT_GT(judged, 0u);
    EXPECT_GT(runs_judged, 0u);
    return;
  }

  for (Evaluator ev : evaluators()) {
    Coefficients row;
    double worst = 0, worst_sample = 0;
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
      std::vector<Timed> t;
      for (unsigned sweep = 0; sweep < kSweeps; ++sweep)
        for (std::size_t pi = 0; pi < points.size(); ++pi)
          if (points[pi].ev == ev)
            for (const auto& [key, seen] : samples[sweep][pi])
              if (seen.pass == p) t.push_back({p, seen.d, seen.k, seen.w, median(seen.ps)});
      ASSERT_FALSE(t.empty()) << name(ev) << " pass " << int(p);
      const std::array<double, 3> fitted = least_squares(t, {true, true, p != Pass::Fixup});
      double scale = 0;
      for (const Timed& x : t) scale = std::max(scale, x.ps / std::max(1.0, estimate(x, fitted)));
      std::array<double, 3> env = fitted;
      for (double& v : env) v *= scale * kHeadroom;
      // The envelope is in picoseconds; the row holds femtoseconds, each rounded up once.
      const auto fs = [](double ps) { return Coefficients::Fs::fs(std::uint64_t(std::ceil(ps * 1000))); };
      row.dispatch_fs[int(p)] = fs(env[0]);
      row.group_fs[int(p)] = fs(env[1]);
      if (p == Pass::Evaluate) row.operation_fs = fs(env[2]);
      if (p == Pass::Flags) row.scan_fs = fs(env[2]);
      // Per point and sweep: the median furthest over its fitted value, and the largest single sample over the envelope.
      for (unsigned sweep = 0; sweep < kSweeps; ++sweep)
        for (std::size_t pi = 0; pi < points.size(); ++pi) {
          if (points[pi].ev != ev) continue;
          double med = 0, fit_v = 1, env_v = 1, over = -1, sample_over = 0;
          for (const auto& [key, seen] : samples[sweep][pi]) {
            if (seen.pass != p) continue;
            const Timed x{p, seen.d, seen.k, seen.w, median(seen.ps)};
            const double fv = std::max(1.0, estimate(x, fitted)), ev_ = std::max(1.0, estimate(x, env));
            if (x.ps / fv > over) over = x.ps / fv, med = x.ps, fit_v = fv, env_v = ev_;
            sample_over = std::max(sample_over, *std::max_element(seen.ps.begin(), seen.ps.end()) / ev_);
            worst = std::max(worst, x.ps / ev_);
            worst_sample = std::max(worst_sample, *std::max_element(seen.ps.begin(), seen.ps.end()) / ev_);
          }
          if (over < 0) continue;
          std::printf("{\"sweep_line\": \"%s\", \"sweep\": %u, \"pass\": %d, \"median_ns\": %.1f, \"fitted_ns\": %.1f, "
                      "\"envelope_ns\": %.1f, \"largest_sample_over_envelope\": %.3f}\n",
                      points[pi].name.c_str(), sweep, int(p), med / 1000, fit_v / 1000, env_v / 1000, sample_over);
        }
    }
    // Diagnostic only: this fit has no depth term (kDepth) and is not N3's charged form. The rows come from
    // tools/expr_refit.py over the raw record above; nothing printed here is a calibration.
    std::printf("{\"row\": \"%s %s\", \"eligible\": %s, \"provenance\": \"diagnostic (rows come from "
                "tools/expr_refit.py)\", "
                "\"dispatch_fs\": [%llu, %llu, %llu], \"group_fs\": [%llu, %llu, %llu], "
                "\"operation_fs\": %llu, \"scan_fs\": %llu, \"headroom\": %.2f, \"largest_median_over_envelope\": %.3f, "
                "\"largest_sample_over_envelope\": %.3f}\n",
                gpu::className(cls), name(ev), eligible ? "true" : "false",
                (unsigned long long)row.dispatch_fs[0].value(),
                (unsigned long long)row.dispatch_fs[1].value(), (unsigned long long)row.dispatch_fs[2].value(),
                (unsigned long long)row.group_fs[0].value(), (unsigned long long)row.group_fs[1].value(),
                (unsigned long long)row.group_fs[2].value(), (unsigned long long)row.operation_fs.value(),
                (unsigned long long)row.scan_fs.value(), kHeadroom, worst, worst_sample);
    std::fflush(stdout);
    EXPECT_LE(worst, 1.0 / kHeadroom + 1e-9) << name(ev) << ": a median over the envelope";
  }
}

// ---- The stamp-free calibration (PLD_EXPRNODES_SWEEP=calibrate; check.sh's `calibrate` mode, unvalidated, after the
// validated cover). calibrate_sweep.h holds the design: growing shapes only, rows for the evaluate pass and steps for
// fix-up and flags, two passes over the sweep, each run's 8 executions (a warm-up discarded, 7 judged) shared by its
// templates' points. N3's calibrate_cost fits each evaluator's and pass's row; the lines carry every point, fit and
// row, for the coordinator's read, and nothing is written to cost.cpp from here: every point goes to the six artifacts
// in PLD_EXPRNODES_ARTIFACT_DIR, which pld-exprnodes-refit refits on the CPU. PLD_EXPRNODES_RUN_ID names the run.
TEST_F(Check, CalibrateStampFree) {
  const char* m = std::getenv("PLD_EXPRNODES_SWEEP");
  if (!m || std::string(m) != "calibrate") GTEST_SKIP() << "the calibration runs only under PLD_EXPRNODES_SWEEP=calibrate";
  ASSERT_TRUE(dev_->facts().timestamps) << "the calibration needs a device that reports timestamps";
  const gpu::DeviceClass cls = dev_->deviceClass();
  const std::string executor = tk::executor();
  const bool eligible = executor == "metal" && cls == gpu::DeviceClass::AppleTile && !dev_->validationState().on();
  if (!eligible)
    ASSERT_EQ(executor.rfind("trace", 0), 0u)
        << "the calibration runs on metal, apple_tile, without validation (executor " << executor << ", validation "
        << dev_->validationState().on() << "); a trace device runs it as a diagnostic";
  const char* id = std::getenv("PLD_EXPRNODES_RUN_ID");
  const std::string run_id = id && *id ? id : "unnamed";
  std::printf("calibrate-expr device class=%s executor=%s eligible=%d run=%s\n", gpu::className(cls), executor.c_str(),
              eligible ? 1 : 0, run_id.c_str());
  CalDesign d = calibration_design(*dev_, evaluators());
  ASSERT_EQ(d.error, "");
  // The separate form's pipelines for the occupancy pair, made before the warm-up so that no compile sits between the
  // sweep and the pair.
  ASSERT_EQ(add_separate_form(*dev_, d), "");
  for (const std::string& l : d.manifest) std::printf("%s\n", l.c_str());
  std::printf("calibrate-expr runs=%zu\n", d.runs.size());
  std::fflush(stdout);
  // The six artifacts (calibrate_fit.h), every point written as it is measured: the record a refit reads
  // (pld-exprnodes-refit), and the only source of a Calibrated row.
  // Both forms are swept (the coordinator's both-forms sitting, 2026-12-16): the fused six exactly as a fused-only
  // sitting writes them, the separate form's six in kSeparateArtifactDir beside them (calibrate_sweep.h).
  const char* dir = std::getenv("PLD_EXPRNODES_ARTIFACT_DIR");
  CalArtifacts artifacts, separate_artifacts;
  std::string artifact_error, separate_error;
  bool separate_opened = false;  // the separate six's own: an unopened set is printed, never the battery's failure
  const bool writing = dir && *dir;
  const std::string separate_dir = writing ? std::string(dir) + "/" + kSeparateArtifactDir : std::string();
  if (writing) {
    ASSERT_TRUE(artifacts.open(dir, run_id, cls, &artifact_error)) << artifact_error;
    std::filesystem::create_directories(separate_dir);
    separate_opened = separate_artifacts.open(separate_dir, run_id, cls, &separate_error, Form::Separate);
    if (!separate_opened) std::printf("calibrate-expr separate-artifacts not opened: %s\n", separate_error.c_str());
  }
  std::printf("calibrate-expr artifacts dir=%s separate=%s\n", writing ? dir : "none (PLD_EXPRNODES_ARTIFACT_DIR unset)",
              writing ? separate_dir.c_str() : "none");
  // The separate six never decide the battery (the fused six's record and the job's status are a fused-only sitting's):
  // a write that fails there is counted and printed, and check.sh's readback of the separate six fails the job only
  // where they do not read whole.
  std::size_t separate_unwritten = writing && !separate_opened ? 1 : 0;
  const auto separate_note = [&](const std::string& line) {
    separate_error.clear();
    if (!separate_artifacts.note(line, &separate_error)) {
      ++separate_unwritten;
      std::printf("calibrate-expr separate-artifacts note not written: %s\n", separate_error.c_str());
    }
  };
  if (writing)
    separate_note(
        "the separate form: each fit declares kSeparateDispatches (6 a fix-up or flags chunk) while a chunk records 2 "
        "(main and seam; each point's dispatches are its recorded ones), so a verdict here charging the fixed term 6 "
        "times a chunk reads refused on the over-charge: a cost-shape question, not a fault of the measurement");
  // A line of the sitting's own, printed and kept in every artifact of both forms as a note (read back, never fitted).
  const auto say = [&](const std::string& line) {
    std::printf("%s\n", line.c_str());
    std::fflush(stdout);
    if (writing) EXPECT_TRUE(artifacts.note(line, &artifact_error)) << artifact_error;
    if (writing) separate_note(line);
  };
  // A rehearsal (PLD_REHEARSAL=1, the wrapper's environment) is said in the log and in every artifact's notes: printed,
  // changing nothing measured; a rehearsal's artifacts are never offered or refit into a row.
  {
    const char* rh = std::getenv("PLD_REHEARSAL");
    say(std::string("calibrate-expr rehearsal=") + (rh && std::string(rh) == "1" ? "1" : "0"));
  }
  reset_metal_commit_tally();
  // N3's keep-awake queue form (keep_awake.h, the coordinator's ruling) on apple_tile: every execution of the sitting
  // (warm-up, preflight, sweep, occupancy pair) is one measured submission behind an unbracketed filler, the hand-over
  // pair before the empty pair, kAwakeCommits commits. vulkan_core has no filler yet and runs the plain form.
  std::optional<check::KeepAwake> awake;
  if (cls == gpu::DeviceClass::AppleTile) awake.emplace(*dev_);
  const check::KeepAwake* aw = awake ? &*awake : nullptr;
  std::printf("calibrate-expr queue form=%s commits=%u cap=%u\n", aw ? "keep-awake" : "plain", aw ? kAwakeCommits : 9u,
              check::kCalibrationMaxCommits);
  std::vector<std::uint64_t> handovers, separate_handovers;  // per form: the fused record reads the fused form's alone
  const auto exec = [&](const CalRun& r, Form f) {
    check::RunExecution x = execute_run(*dev_, d, r, f, aw);
    for (const check::RunTimes& u : x.units)
      if (u.handover_ns) (f == Form::Fused ? handovers : separate_handovers).push_back(*u.handover_ns);
    return x;
  };
  const ExecuteRun fused = [&](const CalRun& r) { return exec(r, Form::Fused); };
  // The warm-up (calibrate_sweep.h): the heaviest run until two successive medians agree, before the first judged
  // point; not steady within the bound is said by name in the log, and the sitting goes on.
  const WarmUp warm = warm_device(*dev_, d, fused);
  ASSERT_EQ(warm.error, "");
  if (writing) {  // the rounds as notes: in the record, never fit points
    std::string note = "warm-up " + std::string(warm.steady ? "steady" : "not steady (the bound reached)") + " medians_ps=";
    for (std::size_t i = 0; i < warm.medians_ps.size(); ++i)
      note += (i ? "," : "") + std::to_string(warm.medians_ps[i]);
    ASSERT_TRUE(artifacts.note(note, &artifact_error)) << artifact_error;
  }
  if (aw) {
    // The filler alone (recording, submission, wait and release), against its 3 to 4 ms target: a finding, not a veto.
    std::vector<std::uint64_t> costs;
    std::string error;
    std::uint64_t filler_waits = 0;
    for (std::size_t i = 0; i < check::kTimingRepeats && error.empty(); ++i)
      costs.push_back(aw->filler_wall_ns(error, &filler_waits));
    ASSERT_EQ(error, "");
    ASSERT_EQ(filler_waits, 0u) << "a filler that waited for room was timed: the median is void";
    std::sort(costs.begin(), costs.end());
    const std::uint64_t cost = costs[costs.size() / 2];
    std::string all;
    for (std::uint64_t c : costs) all += (all.empty() ? "" : ",") + std::to_string(c);
    say("calibrate-expr preflight filler_rounds=" + std::to_string(aw->rounds()) + " wall_median_ns=" +
        std::to_string(cost) + " wall_samples_ns=" + all +
        " finding=" + (cost < 3'000'000 || cost > 4'000'000 ? "filler-outside-3-4-ms" : "none"));
    // The preflight (calibrate_sweep.h): a failing verdict refuses the sitting before its first point, the artifacts
    // closed with the refused line, nothing fitted.
    const AwakePreflight pre = awake_preflight(d, [&](const CalRun& r) { return execute_run(*dev_, d, r, Form::Fused, aw, false); });
    for (const std::string& l : pre.lines) say(l);
    say(metal_commit_line() + " (the warm-up and the preflight)");
    ASSERT_EQ(pre.error, "");
    if (pre.verdict.verdict != "pass") {
      say(handover_line(handovers));
      if (writing) {
        EXPECT_TRUE(artifacts.close(&artifact_error, check::ArtifactRefusal{"after", "preflight", pre.verdict.verdict}))
            << artifact_error;
        if (!separate_artifacts.close(&separate_error,
                                      check::ArtifactRefusal{"after", "preflight", pre.verdict.verdict}))
          std::printf("calibrate-expr separate-artifacts not sealed: %s\n", separate_error.c_str());
      }
      say("calibrate-expr measurement valid=no preflight=" + pre.verdict.verdict + " (refused before the sweep)");
      FAIL() << "calibrate-expr: refused after the preflight: " << pre.verdict.verdict << "; nothing measured or fitted";
    }
  }
  handovers.clear();  // the sweep's alone below
  separate_handovers.clear();
  std::optional<double> handover_median_ns, separate_handover_median_ns;
  std::size_t unwritten = 0;
  const std::vector<CalPoint> all_points = measure_design_forms(*dev_, d, 2, exec, true, [&](const CalPoint& p) {
    if (!writing) return;
    if (p.form == Form::Fused) {
      if (!artifacts.add(p, &artifact_error)) ++unwritten;
    } else if (separate_error.clear(); !separate_artifacts.add(p, &separate_error)) {
      ++separate_unwritten;
      std::printf("calibrate-expr separate-artifacts point not written: %s\n", separate_error.c_str());
    }
  });
  std::vector<CalPoint> points, separate_points;  // the fused form's (today's), the separate form's
  for (const CalPoint& p : all_points) (p.form == Form::Fused ? points : separate_points).push_back(p);
  EXPECT_EQ(separate_points.size(), points.size());
  // The hand-over line and median per form: the fused six's from the fused executions alone (as a fused-only
  // sitting's), the separate six's from the separate ones, on a line of its own.
  const auto median_of = [](std::vector<std::uint64_t> h) -> std::optional<double> {
    if (h.empty()) return std::nullopt;
    std::sort(h.begin(), h.end());
    return (double(h[(h.size() - 1) / 2]) + double(h[h.size() / 2])) / 2;
  };
  if (aw) {
    const std::string fused_line = handover_line(handovers);
    std::printf("%s\n", fused_line.c_str());
    if (writing) EXPECT_TRUE(artifacts.note(fused_line, &artifact_error)) << artifact_error;
    std::string separate_line = handover_line(separate_handovers);
    const std::string prefix = "calibrate-expr hand-over";
    if (separate_line.rfind(prefix, 0) == 0) separate_line.insert(prefix.size(), " form=separate");
    std::printf("%s\n", separate_line.c_str());
    std::fflush(stdout);
    if (writing) separate_note(separate_line);
  }
  handover_median_ns = median_of(handovers);
  separate_handover_median_ns = median_of(separate_handovers);
  {
    std::vector<check::SweepPoint> all;
    for (const CalPoint& p : points) all.push_back(p.point);
    say(largest_single_line(largest_single_dispatch(all)));
  }
  bool sealed = false, separate_sealed = false;
  if (writing) {
    EXPECT_EQ(unwritten, 0u) << artifact_error;
    sealed = artifacts.close(&artifact_error);  // version 3: sealed, its verdict pending
    EXPECT_TRUE(sealed) << artifact_error;
    separate_error.clear();
    separate_sealed = separate_opened && separate_artifacts.close(&separate_error);
    if (!separate_sealed) std::printf("calibrate-expr separate-artifacts not sealed: %s\n", separate_error.c_str());
  }
  std::size_t refused = 0, separate_refused = 0;
  for (const CalPoint& p : points) refused += !p.point.refusal.empty();
  for (const CalPoint& p : separate_points) separate_refused += !p.point.refusal.empty();
  EXPECT_EQ(refused, 0u) << "points not measured (their lines name why)";
  // The occupancy pair (calibrate_sweep.h), in the same sitting after the sweep: read and reported, never fitted.
  const std::vector<OccupancyArm> occupancy = occupancy_pair(d, exec);
  std::size_t occupancy_refused = 0;
  for (const OccupancyArm& a : occupancy) occupancy_refused += !a.refusal.empty();
  EXPECT_EQ(occupancy_refused, 0u) << "occupancy arms not measured (their lines name why)";
  if (aw)  // N3's submission pair behind the filler: two tiny segments queued apart and together. Reported, never fitted.
    for (bool separate : {true, false}) {
      std::string error;
      const check::SubmissionArm a = aw->submission_arm(separate, error);
      EXPECT_EQ(error, "") << "the submission pair";
      EXPECT_EQ(a.waits, 0u) << "the submission pair's filler waited for room: its figures are void";
      if (a.waits) continue;
      std::printf("calibrate-expr submission-pair segments=2 submissions=%u waits=%llu wall_including_filler_ns=%llu "
                  "handover_sum_ns=%llu empty_sum_ns=%llu work_sum_ns=%llu (reported, never fitted)\n",
                  a.submissions, (unsigned long long)a.waits, (unsigned long long)a.wall_ns,
                  (unsigned long long)a.sums.handover_ns, (unsigned long long)a.sums.empty_ns,
                  (unsigned long long)a.sums.work_ns);
    }
  std::printf("%s (the whole sitting)\n", metal_commit_line().c_str());
  // The measurement's validity (the coordinator's ruling: a sitting is a measurement; fits and verdicts are derived
  // from it). The preflight passed (or the plain form has none), every measured submission made its planned commits
  // (the plan's count, and Metal's own on Metal), and every point and occupancy arm was measured and written. The
  // guard's two reads are the wrapper's (check.sh's closing line). Only an eligible sitting (metal, apple_tile, no
  // validation) is a measurement.
  {
    const CommitTally commits = commit_tally();
    std::printf("%s\n", commits.line.c_str());
    const bool valid = eligible && commits.off_plan == 0 && refused == 0 && separate_refused == 0 &&
                       occupancy_refused == 0 && unwritten == 0 && separate_unwritten == 0 &&
                       (!writing || (sealed && separate_sealed));  // a trace sitting is a diagnostic, never a measurement
    std::printf("calibrate-expr measurement valid=%s preflight=%s commits=%s submissions=%zu metal_read=%d "
                "points=%zu (fused %zu, separate %zu) points_refused=%zu separate_points_refused=%zu "
                "occupancy_refused=%zu unwritten=%zu separate_unwritten=%zu separate_sealed=%d eligible=%d\n",
                valid ? "yes" : "no", aw ? "pass" : "none (the plain form)", commits.off_plan ? "off-plan" : "on-plan",
                commits.submissions, commits.metal_read ? 1 : 0, all_points.size(), points.size(),
                separate_points.size(), refused, separate_refused, occupancy_refused, unwritten, separate_unwritten,
                separate_sealed ? 1 : 0, eligible ? 1 : 0);
    std::fflush(stdout);
  }
  const std::vector<CalFit> fits = fit_design(points, cls, run_id);
  // The verdicts (calibrate_sweep.h, record_verdicts): per fit covers=overcharge, the chain owed; a trace sitting's are
  // refused as not measured. Each artifact's state follows.
  if (sealed) {
    const SittingVerdicts v = record_verdicts(artifacts, dir, cls, eligible, handover_median_ns);
    for (const std::string& l : v.lines) std::printf("%s\n", l.c_str());
    std::printf("calibrate-expr verdicts passed=%zu refused=%zu\n", v.passed, v.refused);
    std::fflush(stdout);
    EXPECT_EQ(v.error, "");
  }
  if (separate_sealed) {  // the separate form's six, their over-charge lowered in the separate form
    // Diagnostic only: an error here is printed, never the battery's; check.sh's readback of the separate six fails
    // the job only where they do not read whole.
    const SittingVerdicts v = record_verdicts(separate_artifacts, separate_dir, cls, eligible,
                                              separate_handover_median_ns, {}, Form::Separate);
    for (const std::string& l : v.lines) std::printf("separate %s\n", l.c_str());
    std::printf("calibrate-expr verdicts form=separate passed=%zu refused=%zu error=\"%s\"\n", v.passed, v.refused,
                v.error.c_str());
    std::fflush(stdout);
  }
  EXPECT_EQ(fits.size(), 3 * evaluators().size());
  for (const CalFit& f : fits) {
    if (!eligible) continue;  // a trace device's points are ineligible: calibrate_cost refuses them by name
    EXPECT_FALSE(f.c.refused) << evaluator_name(f.ev) << " " << pass_name(f.pass) << ": " << f.c.refusal;
    for (const auto& t : f.c.fit)
      EXPECT_TRUE(t.fitted) << evaluator_name(f.ev) << " " << pass_name(f.pass) << ": term " << t.name << " " << t.note;
    // Whether a determining point accepts the fixed term (80% fixed or more) is the fit's verdict's to record
    // (record_verdicts: refused by name, every fit alike), not this test's: fixed_determination's lines name each.
  }
  std::printf("calibrate-expr done points=%zu (fused %zu, separate %zu) refused=%zu separate_refused=%zu eligible=%d\n",
              all_points.size(), points.size(), separate_points.size(), refused, separate_refused, eligible ? 1 : 0);
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
