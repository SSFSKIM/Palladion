// pld-exprnodes-check: engine.expr_surface's streams against their formulas, and against themselves however they are made.
// On a GPU it judges each surface's streams, cut out of its group's product where groups.h places them, region by region
// (A, F, I, S, by the layout header) under each evaluator: against the CPU evaluator in binary64 at the parameters the
// kernels read, within the tolerances of reference.h, and, under forced cuts and the fold, word for word against the same
// evaluator's run as production cuts it on the same device. On the trace device (PALLADION_GPU_EXECUTOR=trace-apple /
// trace-vulkan) it runs the node's whole flow and compares nothing (no kernel runs there).
//
// Corpus: the graphs of fixtures.h, one frame per surface at its own steps, plus one package of
// the two output orders of one graph and one frame of many surfaces (many_surfaces); and every KernelGeometry of every
// frame of each package in PLD_EXPRNODES_PACKAGES ("<scene.pldn>[,...]", expr_surface built by the examples script),
// under each shutter-step count of PLD_EXPRNODES_STEPS ("1,8"). PLD_EXPRNODES_EVALUATORS picks the evaluators
// ("tape,kernel"). PLD_EXPRNODES_FRAMES picks the packages' frames:
// - "all" (the default): every frame (run without validation once the covering battery passed);
// - "cover": the covering subset (the validated battery): the first frame, the middle frame and the first frame of each
//   distinct shape signature. A signature is what decides the dispatches `record` makes: per group and surface its units
//   and steps, its kernel and its output order; the evaluator is the arm's.
// Arms, each its own test: the formulas, the forced cut (the finest chunk on every pass), the straddling cut (chunks of 7
// units across a step's main and seam units, its steps and the surfaces), the fold, reuse across frames with the two
// output orders, and one negative control per region (A, F, I, S; Tape), each of which must be seen against the formulas in
// its own region and nowhere else. Lines on stdout, each flushed: per entry, the surfaces and steps judged against what its
// descriptions say, what differs per region, how much the reference decided and the largest distance from it; the first
// mismatches; the validation as the device reads it; the warm cost per structure under Kernel.
// Run through cpp/gpu/testkit/run_battery.sh (one process per executor), as overlay2d's check is.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

#include "fixtures.h"
#include "palladion/gpu/testkit.h"
#include "palladion/scene/frame_program.h"
#include "palladion/shaders/pld_exprnodes_control_shaders.h"
#include "reference.h"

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

/// The words of a surface's streams that differ from another run's, per region; with `zeros`, but for the sign of a zero.
Judged compare(const StreamsLayout& l, std::span<const std::uint32_t> got, std::span<const std::uint32_t> want,
               const std::string& what, bool zeros = false) {
  Judged d;
  if (got.size() * 4 != l.bytes() || want.size() * 4 != l.bytes()) {
    d.length = 1;
    d.say(what + ": lengths " + std::to_string(got.size() * 4) + " and " + std::to_string(want.size() * 4) +
          " bytes, the layout's " + std::to_string(l.bytes()));
    return d;
  }
  for (std::size_t w = 0; w < got.size(); ++w) {
    if (got[w] == want[w]) continue;
    const std::uint64_t b = std::uint64_t(w) * 4;
    char region = b < l.draw_bytes() ? 'A' : b < l.index_offset(0) ? 'F' : b < l.seam_offset(0) ? 'I' : 'S';
    if (zeros && region == 'A' && ((got[w] | want[w]) & 0x7FFFFFFFu) == 0) continue;
    ++(region == 'A' ? d.a : region == 'F' ? d.f : region == 'I' ? d.i : d.s);
    char buf[160];
    std::snprintf(buf, sizeof buf, ": region %c word %zu: 0x%08x, and 0x%08x", region, w, got[w], want[w]);
    if (d.first.size() < 4) d.say(what + buf);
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
  std::map<ir::Hash, std::shared_ptr<const eval::Graph>> graphs;  // the reference's, by resource
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::shared_ptr<const Reference>> references;  // by frame and draw
};

std::shared_ptr<const eval::Graph> graph_of(Entry& e, const ir::Hash& h) {
  auto it = e.graphs.find(h);
  if (it != e.graphs.end()) return it->second;
  const auto bytes = e.fn(h);
  std::shared_ptr<const eval::Graph> g;
  eval::TablesByContent tables;
  if (auto read = eval::kernel_graph(bytes, e.fn.bytes(), tables)) g = std::make_shared<const eval::Graph>(std::move(*read));
  return e.graphs[h] = g;
}

/// What the draw's streams must be; null, and the test failed, where it cannot be. Kept for the other evaluator where the
/// entry's picked frames are few (a scene's every frame would take gigabytes).
std::shared_ptr<const Reference> reference_of(Entry& e, std::uint32_t frame, std::uint32_t draw) {
  if (const auto it = e.references.find({frame, draw}); it != e.references.end()) return it->second;
  const scene::Kernel& k = e.frames[frame]->scene3->draw(draw).kernel;
  const auto g = graph_of(e, k.kernel);
  std::string why = "its graph does not read";
  std::shared_ptr<const Reference> held;
  if (g)
    if (auto r = Reference::of(*g, k, why)) held = std::make_shared<const Reference>(std::move(*r));
  if (!held) ADD_FAILURE() << e.name << " frame " << frame << " draw " << draw << ": no reference: " << why;
  if (held && e.pick.size() <= 16) e.references[{frame, draw}] = held;
  return held;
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

/// What an arm's streams are compared with, where it is not their formulas: the same evaluator's run of the frame under
/// these options and tuning.
struct Cut {
  Options o = {};
  std::vector<std::pair<std::string, std::uint64_t>> tuning = {};
};

/// Runs one entry's picked frames under `ev` with `arm` and judges each surface against its formula, or against `other`'s
/// run. Prints the entry's line.
Judged run_entry(gpu::Device& dev, Entry& e, Evaluator ev, const Cut& arm, const char* name_of_arm, const Cut* other) {
  Judged total;
  const bool compared = tk::runsKernels(dev);
  std::string error;
  const auto t0 = Clock::now();
  const auto reg = registry_for(ev, e, arm.o), other_reg = other ? registry_for(ev, e, other->o) : nullptr;
  const auto warmed = Pipelines::warm(*reg, dev, nullptr, &error);
  const auto other_warmed = other && compared ? Pipelines::warm(*other_reg, dev, nullptr, &error) : nullptr;
  const double warm_s = since(t0);
  if (!warmed || (other && compared && !other_warmed)) {
    ADD_FAILURE() << e.name << ": pipelines: " << error;
    return total;
  }
  std::uint64_t surfaces = 0, steps = 0, expected_surfaces = 0, expected_steps = 0, frames = 0;
  double node_s = 0, want_s = 0;
  for (std::uint32_t i : e.pick) {
    const auto& d = e.frames[i];
    const std::string where = e.name + " frame " + std::to_string(i);
    auto t = Clock::now();
    FrameSetup f(dev, reg, d, e.package, e.steps, Answer::Keep, warmed, arm.tuning);
    const Products got = run_frame(f);
    node_s += since(t);
    EXPECT_TRUE(got.error.empty()) << where << " " << name(ev) << " " << name_of_arm << ": " << got.error;
    if (!got.error.empty()) continue;
    ++frames;
    t = Clock::now();
    std::optional<FrameSetup> g;
    Products want;
    if (other && compared) {
      g.emplace(dev, other_reg, d, e.package, e.steps, Answer::Keep, other_warmed, other->tuning);
      want = run_frame(*g);
      EXPECT_TRUE(want.error.empty()) << where << " " << name(ev) << ", the run compared with: " << want.error;
      if (!want.error.empty()) continue;
    }
    // Every draw of a formula that the description holds, each found where the groups place it.
    for (std::uint32_t draw = 0; d->scene3 && draw < d->scene3->draw_count; ++draw) {
      const scene::Kernel& k = d->scene3->draw(draw).kernel;
      if (d->scene3->draw(draw).kind != scene::Draw3::Kind::Kernel || !k.u_samples || !k.v_samples) continue;
      const std::uint64_t of_draw = k.leaf_count ? k.params.size() / k.leaf_count : 1;
      ++expected_surfaces, expected_steps += of_draw;
      const auto placed = std::ranges::find(f.surfaces, draw, &FrameSetup::Placed::draw);
      if (placed == f.surfaces.end()) {
        ADD_FAILURE() << where << ": no node holds draw " << draw;
        continue;
      }
      Judged one;
      if (compared && other) {
        const auto there = std::ranges::find(g->surfaces, draw, &FrameSetup::Placed::draw);
        one = compare(placed->layout, got.of(*placed), want.of(*there), where + " draw " + std::to_string(draw));
      } else if (compared) {
        const auto reference = reference_of(e, i, draw);
        if (!reference) continue;
        one = reference->judge(placed->layout, got.of(*placed), where + " draw " + std::to_string(draw), tk::executor() == "lavapipe");
      }
      total.add(one);
      if (!one.length) ++surfaces, steps += of_draw;
    }
    want_s += since(t);
  }
  const auto n = [](std::uint64_t v) { return (unsigned long long)v; };
  std::printf("{\"arm\": \"%s\", \"entry\": \"%s\", \"evaluator\": \"%s\", \"executor\": \"%s\", \"against\": \"%s\", "
              "\"frames\": %llu, \"surfaces\": %llu, \"expected_surfaces\": %llu, \"steps\": %llu, \"expected_steps\": %llu, "
              "\"differ_a\": %llu, \"differ_f\": %llu, \"differ_i\": %llu, \"differ_s\": %llu, \"differ_length\": %llu",
              name_of_arm, e.name.c_str(), name(ev), tk::executor().c_str(),
              !compared ? "nothing: no kernel runs" : other ? "the evaluator itself" : "the formula", n(frames), n(surfaces),
              n(expected_surfaces), n(steps), n(expected_steps), n(total.a), n(total.f), n(total.i), n(total.s), n(total.length));
  if (compared && !other)
    std::printf(", \"samples\": %llu, \"positions\": %llu, \"normals\": %llu, \"fallbacks\": %llu, \"welded\": %llu, "
                "\"seam_bits\": %llu, \"seam_bits_undecided\": %llu, \"worst_position\": %.3g, \"worst_normal_rad\": %.3g",
                n(total.samples), n(total.positions), n(total.normals), n(total.fallbacks), n(total.welded), n(total.seam_bits),
                n(total.undecided_bits), total.worst_position, total.worst_normal);
  std::printf(", \"warm_s\": %.3f, \"node_s\": %.2f, \"want_s\": %.2f}\n", warm_s, node_s, want_s);
  for (const auto& m : total.first) std::printf("{\"mismatch\": \"%s\"}\n", m.c_str());
  std::fflush(stdout);
  // Coverage is checked against the description's own inventory, not only differences: every drawn surface and step.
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
      tk::drain(dev_);
    }
  }
  std::vector<Entry>& entries() {
    static std::vector<Entry> c = corpus();
    return c;
  }
  std::unique_ptr<gpu::Device> dev_;
  const Cut production_;
};

// D19: every surface's streams are its formula's, under each evaluator.
TEST_F(Check, EverySurfaceIsItsFormulas) {
  Judged all;
  // Least shares of an entry's samples whose position and whose normal the reference decides, where it is not all but 5 %.
  const std::map<std::string, double> least = {
      {"fixture op Sampled", 0.2},  // coarse tables, whose slopes a kernel mixes: "op Sampled-fine" has the normals
      {"fixture sphere", 0.94},     // the row at pi, where the tangent along u is a rounding of 0
      {"fixture seam sphere, u with both poles", 0.94},
      {"fixture many surfaces in two nodes", 0.92}};  // folded ones among them
  for (Evaluator ev : evaluators())
    for (Entry& e : entries()) {
      const Judged d = run_entry(*dev_, e, ev, production_, "formula", nullptr);
      EXPECT_EQ(d.faults(), 0u) << e.name << " " << name(ev);
      if (tk::runsKernels(*dev_)) {
        // What is left undecided is what a rounding may decide: more of it than that would hide a fault.
        const auto it = least.find(e.name);
        const double share = (it == least.end() ? 0.95 : it->second) * double(d.samples);
        EXPECT_GE(double(d.positions + d.welded), share) << e.name << " " << name(ev);
        // On a fold the surface's own normal is undecided, and no triangle asks for it; the sides' are judged.
        if (e.name.starts_with("fixture folds")) EXPECT_TRUE(d.sides > 0 || e.name.find("smooth") != std::string::npos || e.name.find("between the lines") != std::string::npos) << e.name;
        else EXPECT_GE(double(d.normals), share) << e.name << " " << name(ev);
      }
      all.add(d);
    }
  if (!tk::runsKernels(*dev_)) return;
  EXPECT_GT(all.seam_bits, all.undecided_bits * 10);
  EXPECT_GT(all.fallbacks, 0u);
}

// Each operation being rounded by itself, a surface's own kernel gives the interpreter's bytes: a preview's surface is the
// finished video's. Only a zero's sign may differ: the kernel has +0 for a tangent that is zero by the formula's form, and
// the interpreter works it out.
TEST_F(Check, TheKernelsGiveTheInterpretersBytes) {
  if (!tk::runsKernels(*dev_)) GTEST_SKIP() << "the trace device runs no kernel";
  for (Entry& e : entries()) {
    std::string error;
    const auto tape = registry_for(Evaluator::Tape, e, {}), kernel = registry_for(Evaluator::Kernel, e, {});
    const auto of_tape = Pipelines::warm(*tape, *dev_, nullptr, &error), of_kernel = Pipelines::warm(*kernel, *dev_, nullptr, &error);
    ASSERT_TRUE(of_tape && of_kernel) << error;
    Judged total;
    std::uint64_t words = 0;
    for (std::uint32_t i : e.pick) {
      FrameSetup a(*dev_, kernel, e.frames[i], e.package, e.steps, Answer::Keep, of_kernel, {}), b(*dev_, tape, e.frames[i], e.package, e.steps, Answer::Keep, of_tape, {});
      const Products got = run_frame(a), want = run_frame(b);
      ASSERT_TRUE(got.error.empty() && want.error.empty()) << e.name << ": " << got.error << want.error;
      ASSERT_EQ(a.surfaces.size(), b.surfaces.size());
      for (std::size_t k = 0; k < a.surfaces.size(); ++k) {
        total.add(compare(a.surfaces[k].layout, got.of(a.surfaces[k]), want.of(b.surfaces[k]), e.name + " frame " + std::to_string(i) + " surface " + std::to_string(k), true));
        words += got.of(a.surfaces[k]).size();
      }
    }
    std::printf("{\"kernel against tape\": \"%s\", \"words\": %llu, \"differ\": %llu}\n", e.name.c_str(), (unsigned long long)words, (unsigned long long)total.faults());
    for (const auto& s : total.first) std::printf("{\"mismatch\": \"%s\"}\n", s.c_str());
    EXPECT_EQ(total.faults(), 0u) << e.name;
  }
}

// D21: the finest chunk on every pass, cut by N3's lowering under a fixture row (finest_fixture) and dispatch_ns,
// gives production's bytes; every dispatch recorded is one workgroup of one step.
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
      const Judged d = run_entry(*dev_, e, ev, {o, {{"dispatch_ns", kBoundNs}}}, "forced-cut", &production_);
      EXPECT_EQ(d.faults(), 0u) << e.name << " " << name(ev);
    }
  EXPECT_GT(dispatched, 0u);
  EXPECT_EQ(wide, 0u) << "a dispatch of more than one workgroup of one step under the finest cut";
}

// D21: chunks of 7 units (one microsecond a unit, dispatch_ns 7 us), which straddle a step's main and seam units, its
// step boundaries and, in the frame of many, the surfaces, give production's bytes.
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
      const Judged d = run_entry(*dev_, e, ev, {o, {{"dispatch_ns", kUnits * 1000}}}, "straddling-cut", &production_);
      EXPECT_EQ(d.faults(), 0u) << e.name << " " << name(ev);
    }
  EXPECT_GT(whole, 0u);
  EXPECT_EQ(over, 0u);
  EXPECT_GT(across, 0u) << "no dispatch held units of two surfaces";
}

// D21's fold on a GPU: a torus of 1024 x 520 samples at 4 steps, uncut, is past kFold groups a chunk on every pass
// (evaluate 33,280 units, fix-up and flags 33,380), so each pass's one dispatch is two rows of kFold workgroups, the
// second partly filled (its padding, ids at or past unit_end, returns before it reads or writes). Under both evaluators
// it gives the bytes of the same frame in chunks of 10,007 units (a prime), none of which folds; and again with a full row of padding added to every dispatch (Options::pad_rows): those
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
  constexpr std::uint64_t kUnits = 10'007;
  static_assert(kUnits < kFold);
  Coefficients unit;
  for (int p = 0; p < 3; ++p) unit.group_fs[p] = Coefficients::Fs::fs(1'000'000'000);
  Cut flat{{}, {{"dispatch_ns", kUnits * 1000}}};
  flat.o.coefficients = unit;
  flat.o.observe = [](Pass, const Options::Dispatched& d) { EXPECT_EQ(d.y, 1u); };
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
      const Judged d = run_entry(*dev_, fold, ev, {o}, pad ? "fold-padded" : "fold", &flat);
      EXPECT_EQ(d.faults(), 0u);
      EXPECT_EQ(dispatched, 3u) << "one dispatch a pass, uncut";
      EXPECT_EQ(folded, (std::set<int>{int(Pass::Evaluate), int(Pass::Fixup), int(Pass::Flags)}))
          << "every pass's second row partly filled";
    }
}

// D19: two orders of one graph in one package differ, each its own formula's (the formulas' arm), and a later frame that reads their product from the store gets a fresh evaluation's bytes, evaluating nothing.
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
      if (frame == 0 && tk::runsKernels(*dev_))
        EXPECT_FALSE(std::ranges::equal(got.of(f.surfaces[0]), got.of(f.surfaces[1])));
    }
  }
}

// What a fold is for, without a word on how it is drawn: where every entry of a surface's tables lies on a line of its grid,
// each corner that a triangle names has the normal of the triangle's own cell. The surfaces are straight across their folds
// from line to line, and what is round along the other way turns by less than a cell of it. The same surface drawn without
// sides has cells that are lit by their neighbours.
TEST_F(Check, ACellIsLitByItsOwnSideOfAFold) {
  if (!tk::runsKernels(*dev_)) GTEST_SKIP() << "the trace device runs no kernel";
  std::vector<SurfaceCase> cases = folded_surfaces();
  cases.resize(kFoldedOnLines);
  for (Evaluator ev : evaluators())
    for (const SurfaceCase& c : cases) {
      std::uint64_t wrong[2] = {0, 0}, corners = 0;
      for (const bool sides : {true, false}) {
        Entry e = fixture_entry(c.name, {c});
        if (!sides) {
          scene::Draw3 d = kernel_draw(c, *e.res, leaf_count_of(c));
          d.kernel.folds = 0;
          e.frames[0] = frame_of({d});
        }
        FrameSetup f(*dev_, registry_for(ev, e, {}), e.frames[0], e.package, 1, Answer::Keep, nullptr, {});
        const Products got = run_frame(f);
        ASSERT_TRUE(got.error.empty()) << got.error;
        const StreamsLayout& l = f.surfaces.at(0).layout;
        const auto words = got.of(f.surfaces[0]);
        using V3 = std::array<double, 3>;
        const auto at = [&](std::uint32_t corner, std::uint32_t word) {
          const std::uint32_t* w = &words[l.draw_offset(0) / 4 + 6ull * corner + word];
          return V3{std::bit_cast<float>(w[0]), std::bit_cast<float>(w[1]), std::bit_cast<float>(w[2])};
        };
        for (std::uint32_t t = 0; t < 2 * l.cells; ++t) {
          const std::uint32_t* i = &words[l.index_offset(0) / 4 + 3ull * t];
          for (int k = 0; k < 3; ++k) ASSERT_LT(i[k], l.reach());
          const V3 a = at(i[0], 0), b = at(i[1], 0), d = at(i[2], 0);
          const V3 p{b[0] - a[0], b[1] - a[1], b[2] - a[2]}, q{d[0] - a[0], d[1] - a[1], d[2] - a[2]};
          const V3 n{p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0]};
          const double size = std::hypot(n[0], n[1], n[2]);
          if (size < 1e-6) continue;
          for (int k = 0; k < 3; ++k) {
            const V3 is = at(i[k], 3);
            if (sides) ++corners;
            wrong[!sides] += (is[0] * n[0] + is[1] * n[1] + is[2] * n[2]) / size < std::cos(kTau / 40);
          }
        }
      }
      EXPECT_GT(corners, 100u) << c.name;
      EXPECT_EQ(wrong[0], 0u) << c.name << " " << name(ev) << " of " << corners;
      EXPECT_GT(wrong[1], corners / 20) << c.name << " " << name(ev) << ", without sides";
    }
}

// The negative controls: one bounded perturbation per region, each a fault against the formula in its own region alone, so
// the reference sees each region and attributes a difference to the right one.
TEST_F(Check, EachNegativeControlFailsItsOwnRegionOnly) {
  if (!tk::runsKernels(*dev_)) GTEST_SKIP() << "the trace device runs no kernel";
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
    const Judged d = run_entry(*dev_, *torus, Evaluator::Tape, {o}, (std::string("control ") + c.region).c_str(), nullptr);
    EXPECT_EQ(d.a != 0, c.region == 'A') << c.region;
    EXPECT_EQ(d.f != 0, c.region == 'F') << c.region;
    EXPECT_EQ(d.i != 0, c.region == 'I') << c.region;
    EXPECT_EQ(d.s != 0, c.region == 'S') << c.region;
    EXPECT_EQ(d.length, 0u);
  }
}

// The faults that no control module makes, put into the words read back: a flag that is missing where the formula has no
// value or no finite slope, and a word of the draw stream that is NaN or infinite, flagged or not.
TEST_F(Check, AMissingFlagAndANonFiniteWordAreSeen) {
  if (!tk::runsKernels(*dev_)) GTEST_SKIP() << "the trace device runs no kernel";
  namespace abi = expr::abi;
  const auto entry = [&](const char* name) {
    for (Entry& e : entries())
      if (e.name == name) return &e;
    return static_cast<Entry*>(nullptr);
  };
  struct Fault {
    const char* fixture;
    std::uint32_t clear;                // the flag taken from sample 0
    std::uint32_t word;                 // of sample 0 in the draw stream
    std::optional<std::uint32_t> bits;  // what is put there
    char region;
  };
  const Fault faults[] = {{"fixture sqrt edge", abi::kFlagDerivative, 0, {}, 'F'},
                          {"fixture sqrt edge", abi::kFlagNormalFallback, 0, {}, 'F'},
                          {"fixture hemisphere", abi::kFlagPosition, 0, {}, 'F'},
                          {"fixture hemisphere", 0, 2, 0x7fc00000u, 'A'},
                          {"fixture hemisphere", abi::kFlagPosition, 2, 0x7fc00000u, 'A'},
                          {"fixture sqrt edge", 0, 3, 0x7f800000u, 'A'}};
  for (const Fault& x : faults) {
    SCOPED_TRACE(std::string(x.fixture) + " region " + x.region);
    Entry* e = entry(x.fixture);
    ASSERT_NE(e, nullptr);
    FrameSetup f(*dev_, registry_for(Evaluator::Tape, *e, {}), e->frames[0], e->package, 1, Answer::Keep, nullptr, {});
    const Products got = run_frame(f);
    ASSERT_TRUE(got.error.empty()) << got.error;
    const auto& placed = f.surfaces.at(0);
    const auto words = got.of(placed);
    std::vector<std::uint32_t> changed(words.begin(), words.end());
    const auto reference = reference_of(*e, 0, placed.draw);
    ASSERT_TRUE(reference);
    const bool loose = tk::executor() == "lavapipe";
    EXPECT_EQ(reference->judge(placed.layout, changed, "as made", loose).faults(), 0u);
    std::uint32_t& flags = changed[placed.layout.flags_offset(0) / 4];
    ASSERT_EQ(flags & x.clear, x.clear) << "sample 0 has the flag";
    flags &= ~x.clear;
    if (x.bits) changed[placed.layout.draw_offset(0) / 4 + x.word] = *x.bits;
    const Judged d = reference->judge(placed.layout, changed, "changed", loose);
    EXPECT_GT(x.region == 'F' ? d.f : d.a, 0u);
    for (const auto& m : d.first) std::printf("{\"seen\": \"%s: %s\"}\n", x.fixture, m.c_str());
  }
}

// A driver may compile a busy pipeline again while it runs, and what comes of it then must be the bytes it gave before
// (tools/shaders/CMakeLists.txt, NO_CONTRACT). NVIDIA's does so after 5 to 12 seconds, so this takes PLD_EXPRNODES_SOAK
// seconds for each evaluator, and is skipped where that isn't set.
TEST_F(Check, ItsBytesAreTheSameHoweverLongItRuns) {
  const char* v = std::getenv("PLD_EXPRNODES_SOAK");
  const double seconds = v ? std::atof(v) : 0;
  if (seconds <= 0) GTEST_SKIP() << "PLD_EXPRNODES_SOAK gives no seconds";
  for (Evaluator ev : evaluators()) {
    Entry e = fixture_entry("busy surfaces", busy_surfaces(ev == Evaluator::Tape ? 60 : 3000));  // some 40 ms a frame on an L4
    const auto reg = registry_for(ev, e, {});
    std::string error;
    const auto warmed = Pipelines::warm(*reg, *dev_, nullptr, &error);
    ASSERT_TRUE(warmed) << error;
    std::vector<std::vector<std::uint32_t>> first;
    std::uint64_t frames = 0, differ = 0, most = 0;
    double from = 0;
    const auto t0 = Clock::now();
    for (; since(t0) < seconds; ++frames) {
      FrameSetup f(*dev_, reg, e.frames[0], e.package, e.steps, Answer::Keep, warmed, {});
      const Products got = run_frame(f);
      ASSERT_TRUE(got.error.empty()) << got.error;
      if (!frames) first = got.words;
      if (got.words == first) continue;
      std::uint64_t words = 0;
      for (std::size_t g = 0; g < got.words.size(); ++g)
        for (std::size_t w = 0; w < got.words[g].size(); ++w) words += got.words[g][w] != first[g][w];
      if (!differ++) from = since(t0);
      most = std::max(most, words);
    }
    std::printf("{\"soak\": \"%s\", \"executor\": \"%s\", \"seconds\": %.1f, \"frames\": %llu, \"frames_differ\": %llu, \"from_s\": %.1f, "
                "\"words_differ\": %llu}\n",
                name(ev), tk::executor().c_str(), since(t0), (unsigned long long)frames, (unsigned long long)differ, from, (unsigned long long)most);
    EXPECT_EQ(differ, 0u) << name(ev) << ": from " << from << " s on, up to " << most << " words";
  }
  std::fflush(stdout);
}

// The warm cost per structure under Kernel (D18's report), as the package hook pays it: the package's snapshot is made
// from the engine's (Registry(base)) and warmed with the engine's set as base, so the engine's pipelines are shared and
// only one kernel per structure is created: fix-up and flags are the engine's own, which a set makes once for all that
// declare them. A package of no structure is timed on its own and reported apart. The counts hold on every device, the
// trace devices included, and over every entry with a structure (the fixtures too, so that a run without packages still
// checks them); the timing line is the scenes' report.
TEST_F(Check, WarmCostPerStructure) {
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
  EXPECT_EQ(fixed_set->created(), 0u) << "fix-up and flags are the engine's";
  for (Entry& e : entries()) {
    const std::size_t n = e.package->structures().size();
    if (n == 0) continue;
    const auto reg = kernel_registry_from(*base, e.package);
    t0 = Clock::now();
    const auto set = Pipelines::warm(*reg, *dev_, base_set.get(), &error);
    const double s = since(t0);
    ASSERT_TRUE(set) << error;
    ++checked;
    EXPECT_EQ(set->created(), n) << "only the hook's pipelines are created: " << e.name;
    if (e.name.rfind("fixture", 0) == 0) continue;
    std::printf("{\"warm\": \"%s\", \"executor\": \"%s\", \"structures\": %zu, \"created\": %zu, "
                "\"seconds\": %.3f, \"fixed_seconds\": %.3f, \"seconds_per_structure\": %.3f}\n",
                e.name.c_str(), tk::executor().c_str(), n, set->created(), s, fixed_s,
                std::max(0.0, s - fixed_s) / double(n));
    std::fflush(stdout);
  }
  EXPECT_GT(checked, 0u) << "no entry with a structure: the per-structure count checked nothing";
}

// What the GPU takes for a surface of 2^20 samples, by pass: with a smooth table, folded along v, and along both; at one step and
// at four that all differ. With PLD_EXPRNODES_TIMES the number of rounds, on a GPU that nobody else uses (tools/measure).
TEST_F(Check, WhatAFoldTakes) {
  const char* rounds = std::getenv("PLD_EXPRNODES_TIMES");
  if (!rounds) GTEST_SKIP() << "timed where PLD_EXPRNODES_TIMES says how often";
  using E = pe::Builder::E;
  std::vector<double> bumps;
  for (int k = 0; k <= 341; ++k) bumps.push_back(.1 * std::sin(k * 1.7));
  const auto sheet = [&](const char* name, int folded, const std::vector<float>& times) {
    return folded_case(name, 1024, 1024, {0, 341, 0, 341}, [&](auto& b, E u, E v) {
      const E z = b.sampled(folded_table(bumps, folded < 1), 0, v) + b.sampled(folded_table(bumps, folded < 2), 1, u);
      return std::array{u, v, times.empty() ? z : z * pe::cos(b.time())};
    }, times);
  };
  for (const auto& [at, times] : {std::pair{"1 step", std::vector<float>{}}, {"4 steps", {0.f, .1f, .2f, .3f}}})
    for (const Evaluator ev : evaluators())
      for (const auto& [form, folded] : {std::pair{"smooth", 0}, {"folded along v", 1}, {"folded along both", 2}}) {
        const Entry e = fixture_entry(form, {sheet(form, folded, times)});
        FrameSetup f(*dev_, registry_for(ev, e, {}), e.frames[0], e.package, std::max<std::uint32_t>(1, std::uint32_t(times.size())), Answer::Keep, nullptr, {});
        ASSERT_TRUE(f.error.empty()) << f.error;
        f.ic.time_each_pass = true;
        std::map<std::string, std::vector<std::uint64_t>> passes;
        for (int round = 0; round <= std::atoi(rounds); ++round) {
          const graph::Instantiated in = graph::instantiate(f.ic);
          ASSERT_TRUE(in.instance) << in.error;
          std::map<std::string, std::uint64_t> took;
          for (std::uint32_t ui = 0; ui < in.instance->units.size(); ++ui) {
            const graph::Unit& u = in.instance->units[ui];
            auto a = dev_->admit(dev_->frameBudget(), u.reservation);
            ASSERT_TRUE(a.frame) << a.what;
            std::string error;
            ASSERT_TRUE(graph::prepare(*in.instance, ui, *a.frame, f.ic, &error)) << error;
            auto rec = dev_->record(a.frame, u.graph, u.bindings, u.labels);
            ASSERT_TRUE(graph::record(*in.instance, ui, *rec, *dev_, f.ic, &error)) << error;
            std::vector<gpu::SegmentRef> segments;
            for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) segments.push_back({rec, s});
            ASSERT_EQ(dev_->wait(dev_->submit(segments)).outcome, gpu::Outcome::Completed);
            std::uint64_t last = 0;
            bool open = false;
            std::string pass;
            for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
              const graph::PassSite& s = u.passes[p];
              if (s.kind == graph::PassSite::Kind::Work) pass = in.instance->works[s.work].fragment->passes.at(s.tmpl).name;
              if (s.kind != graph::PassSite::Kind::Timestamp) continue;
              const auto t = rec->timestamp(p);
              ASSERT_TRUE(t && *t && *t != gpu::kTimestampNotYet);
              if (open) took[pass] += *t - last;
              last = *t, open = !open;
            }
            a.frame->release();
          }
          if (round) for (const auto& [pass, ns] : took) passes[pass].push_back(ns);  // the first one warms up
        }
        std::printf("[folds] %-8s %-6s %-18s %6.1f MB", at, name(ev), form, double(f.surfaces.at(0).layout.bytes()) * 1e-6);
        for (auto& [pass, ns] : passes) std::ranges::sort(ns), std::printf("  %s %.3f ms", pass.c_str(), double(ns[ns.size() / 2]) * 1e-6);
        std::printf("\n");
      }
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
