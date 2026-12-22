// The stamp-free calibration sweep's design, execution and fit (calibrate_sweep.h).
#include "calibrate_sweep.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <set>

#include "fixtures.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/exprnodes/package.h"

namespace palladion::render::exprnodes::test {

namespace check = graph::check;

const char* evaluator_name(Evaluator ev) { return ev == Evaluator::Tape ? "tape" : "kernel"; }

const char* pass_name(Pass p) { return p == Pass::Evaluate ? "evaluate" : p == Pass::Fixup ? "fixup" : "flags"; }

namespace {

std::string joined(const std::vector<std::uint64_t>& v) {
  std::string s;
  for (std::uint64_t x : v) s += (s.empty() ? "" : ",") + std::to_string(x);
  return s;
}

bool ours(const std::string& implementation) {
  return implementation == kTapeImplementation || implementation == kKernelImplementation;
}

// The smallest evaluate surface a tape runs, design-only (not a corpus surface): outputs (u, v, u), 5 tape and 2 kernel
// operations a sample (the corpus's least is 6 and 3, S5 E04 and E06). Its 64x2 K = 1 point is where the evaluate fit's
// fixed term has the largest share of its row (the share rule, kFixedShareToAccept): tape prices a depth operation near
// 0.6 us, so its sqrt edge (10 operations) projects a 66% share awake (the coordinator's ruling, 2026-12-16).
constexpr char kPlaneSurface[] = "plane u,v,u";
constexpr const char* kRowsSurfaces[] = {"sqrt edge", "S5 E09", "S5 E15", "epicycles 200 (a loop)", kPlaneSurface};
SurfaceCase plane_case() {
  pe::Builder b;
  const auto u = b.param(0), v = b.param(1);
  return make_case(kPlaneSurface, std::move(b), {u.id, v.id, u.id}, 9, 9, {0, 1, 0, 1}, {0.0f});
}
// The re-sit's grids (the coordinator's design A, widened, 2026-12-16): the units axis to 16,416 a step (1024 x 1024: 16,384
// main groups and 32 seam words) and the seam scan to 2 x 32,768 (513 seam words), the top inside the cap at the
// design's apple_tile scan price. 2 x 65,536 (1,025 seam words) is a candidate today's pricing rejects: the worst-unit
// charge prices its K = 2 flags chunk at 13.48 ms, so chunks_fit drops it at every K. It enters with N3's per-unit
// prefix count.
constexpr std::pair<std::uint32_t, std::uint32_t> kStepsGrids[] = {
    {64, 2},   {64, 8},     {64, 32},     {128, 128},   {256, 256},  {512, 512},
    {1024, 1024}, {2, 1024}, {2, 4096}, {2, 8192}, {2, 16384}, {2, 32768}, {2, 65536}};
constexpr char kStepsSurface[] = "sqrt edge";

}  // namespace

namespace {
std::mutex metal_commit_lock;
// Per form ("fused", "separate": the execution's name ends ".separate"), commits a measured submission -> submissions:
// as the plan's sites count them, and on Metal as the completed submission shows them.
std::map<std::string, std::map<std::size_t, std::size_t>> planned_commit_counts, metal_commit_counts;
std::string form_of_execution(const std::string& name) {
  return name.size() >= 9 && name.compare(name.size() - 9, 9, ".separate") == 0 ? "separate" : "fused";
}
std::string tally_text(const std::map<std::size_t, std::size_t>& t, std::size_t* n, std::size_t* off) {
  std::string counts;
  for (const auto& [c, k] : t) {
    counts += (counts.empty() ? "" : ",") + std::to_string(c) + "x" + std::to_string(k);
    *n += k;
    if (c != kAwakeCommits) *off += k;
  }
  return counts;
}
}  // namespace

void reset_metal_commit_tally() {
  std::lock_guard<std::mutex> g(metal_commit_lock);
  planned_commit_counts.clear();
  metal_commit_counts.clear();
}

std::string metal_commit_line() {
  // dc87d85d9's text, byte for byte (the fused artifacts note it after the preflight), over every form's submissions;
  // the per-form tally is commit_tally's own line.
  std::lock_guard<std::mutex> g(metal_commit_lock);
  if (metal_commit_counts.empty())
    return "calibrate-expr metal-commits none read (not metal, or no keep-awake execution): the planned count is the check";
  std::map<std::size_t, std::size_t> all;
  for (const auto& [form, t] : metal_commit_counts)
    for (const auto& [c, k] : t) all[c] += k;
  std::size_t n = 0, off = 0;
  const std::string counts = tally_text(all, &n, &off);
  return "calibrate-expr metal-commits submissions=" + std::to_string(n) + " counts=" + counts +
         " planned=" + std::to_string(kAwakeCommits) + " off_plan=" + std::to_string(off);
}

CommitTally commit_tally() {
  std::lock_guard<std::mutex> g(metal_commit_lock);
  CommitTally out;
  out.metal_read = !metal_commit_counts.empty();
  std::string line = "calibrate-expr commits";
  for (const auto* tally : {&planned_commit_counts, &metal_commit_counts})
    for (const auto& [form, t] : *tally) {
      std::size_t n = 0, off = 0;
      line += std::string(" ") + (tally == &planned_commit_counts ? "planned." : "metal.") + form + "=" + tally_text(t, &n, &off);
      out.submissions += tally == &planned_commit_counts ? n : 0;
      out.off_plan += off;
    }
  out.line = line + " plan=" + std::to_string(kAwakeCommits) + " cap=" + std::to_string(check::kCalibrationMaxCommits) +
             " off_plan=" + std::to_string(out.off_plan);
  return out;
}

check::RunExecution execute_runs(FrameSetup& f, const std::string& name, const check::KeepAwake* awake,
                                 bool require_handover) {
  check::RunExecution x;
  f.ic.time_each_pass = true;
  f.ic.empty_bracket = true;
  f.ic.handover_bracket = awake != nullptr;
  f.ic.bracket_only = [](const graph::Work& w) { return ours(w.implementation); };
  f.ic.count_dispatches = true;
  // Told from the recording threads, possibly at once for distinct passes.
  auto counts = std::make_shared<std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t>>();
  auto lock = std::make_shared<std::mutex>();
  f.ic.recorded_dispatches = [counts, lock](std::uint32_t unit, std::uint32_t pass, std::uint64_t n) {
    std::lock_guard<std::mutex> g(*lock);
    (*counts)[{unit, pass}] = std::uint32_t(n);
  };
  // On Metal the commits are read from the completed measured submission itself (testkit commitTimes), not only from
  // the plan's sites (run_times' segment_commits): a backend that split it otherwise would show here.
  const bool metal = awake && gpu::testkit::executor() == "metal" && gpu::testkit::runsKernels(f.device);  // not a trace device
  gpu::Serial measured = 0;
  const Products got = run_frame(f, [&](const graph::Instance& in, std::uint32_t ui, const gpu::Recording& rec) {
    std::vector<std::uint32_t> recorded(in.units[ui].passes.size(), 0);
    {
      std::lock_guard<std::mutex> g(*lock);
      for (const auto& [key, n] : *counts)
        if (key.first == ui && key.second < recorded.size()) recorded[key.second] = n;
    }
    x.units.push_back(check::run_times(f.device, in, ui, rec, name, check::RunGranularity::Pass, &recorded));
    const check::RunTimes& t = x.units.back();
    if (!awake || !t.error.empty() || !x.error.empty()) return;
    {
      std::lock_guard<std::mutex> g(metal_commit_lock);
      ++planned_commit_counts[form_of_execution(name)][t.commits.size() == 1 ? t.commits.front() : 0];
    }
    if (t.commits.size() != 1 || t.commits.front() != kAwakeCommits || in.units[ui].empty_bracket != 2) {
      std::string got;
      for (std::uint32_t c : t.commits) got += (got.empty() ? "" : ",") + std::to_string(c);
      x.error = name + ": expected the hand-over pair and " + std::to_string(kAwakeCommits) +
                " commits in one measured submission, unit " + std::to_string(ui) + " made [" + got + "]";
      return;
    }
    if (metal) {
      const std::size_t got = gpu::testkit::commitTimes(f.device, measured).size();
      {
        std::lock_guard<std::mutex> g(metal_commit_lock);
        ++metal_commit_counts[form_of_execution(name)][got];
      }
      if (got != kAwakeCommits) {
        x.error = name + ": the completed measured submission made " + std::to_string(got) +
                  " commits, not the planned " + std::to_string(kAwakeCommits);
        return;
      }
    }
    if (require_handover && !t.handover_ns) x.error = name + ": an unanswered hand-over pair";
  }, awake, &measured);
  if (!got.error.empty()) x.error = got.error;
  return x;
}

Coefficients design_rows(gpu::DeviceClass cls, Evaluator ev) {
  Coefficients c = provisional_coefficients(ev);
  if (cls == gpu::DeviceClass::AppleTile) c.scan_fs = Coefficients::Fs::fs(kDesignAppleScanPs * 1000);
  return c;
}

Coefficients sweep_admission_rows(bool fit, gpu::DeviceClass cls, Evaluator ev) {
  return fit ? design_rows(cls, ev) : coefficients(cls, ev);
}

namespace {
/// The design's options: the fixture row of one microsecond a unit on every pass, in `form`.
Options calibration_options(Form form) {
  Coefficients unit_fixture;
  unit_fixture.name = "calibrate: one microsecond a unit";
  for (int p = 0; p < 3; ++p) unit_fixture.group_fs[p] = Coefficients::Fs::fs(1'000'000'000);
  Options o;
  o.coefficients = unit_fixture;
  o.form = form;
  return o;
}
}  // namespace

CalDesign calibration_design(gpu::Device& dev, const std::vector<Evaluator>& evaluators, TableOf table_of) {
  CalDesign d;
  struct Pick {
    SurfaceCase c;
    std::uint32_t lc = 0;
  };
  std::map<std::string, Pick> picks;
  for (SurfaceCase& c : corpus_cases()) {
    bool wanted = c.name == kStepsSurface;
    for (const char* n : kRowsSurfaces) wanted = wanted || c.name == n;
    if (!wanted) continue;
    const std::uint32_t lc = leaf_count_of(c);
    const std::string n = c.name;
    picks[n] = {std::move(c), lc};
  }
  {
    SurfaceCase c = plane_case();
    const std::uint32_t lc = leaf_count_of(c);
    picks[kPlaneSurface] = {std::move(c), lc};
  }
  for (const char* n : kRowsSurfaces)
    if (!picks.count(n)) d.error += std::string("the design's surface ") + n + " is not in the corpus; ";
  if (picks.count(kStepsSurface) && picks[kStepsSurface].lc == 0)
    d.error += std::string("the steps design's surface ") + kStepsSurface + " holds no leaf: its steps are one; ";
  if (!d.error.empty()) return d;

  const Options o = calibration_options(Form::Fused);

  for (Evaluator ev : evaluators) {
    CalSet set;
    set.ev = ev;
    set.res = std::make_shared<Resources>();
    const Coefficients table = table_of(dev.deviceClass(), ev);
    // A candidate run: its frame's case, steps, layout and chunk units; the cap checked on every pass's chunk.
    struct Candidate {
      CalRun run;
      SurfaceCase c;
    };
    std::vector<Candidate> made;
    const auto chunks_fit = [&](const StreamsLayout& l, std::uint64_t ops, std::uint64_t units, std::uint64_t cap,
                                std::string* why) {
      const auto counts = counts_of(l, ops);
      for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
        const std::uint64_t e = std::min(units, extent(p, l));
        const std::uint64_t s = single_ps(p, table, counts, l, e);
        if (s > cap) {
          *why = std::string(pass_name(p)) + "'s chunk of " + std::to_string(e) + " units is " +
                 std::to_string(double(s) / 1e9) + " ms by the table";
          return false;
        }
      }
      return true;
    };
    // Whether a shape is tiny (kTinyRunPs): its K = 8 run, `units` and `dispatches` a chunk, by the table but the fixed
    // term, each dispatch at kNominalDispatchPs.
    Coefficients unfixed = table;
    for (auto& f : unfixed.dispatch_fs) f = {};
    const auto tiny = [&](Pass p, const StreamsLayout& l8, std::uint64_t ops, std::uint64_t units, std::uint32_t dispatches) {
      const std::uint64_t K = 8;
      const std::uint64_t run =
          K * (single_ps(p, unfixed, counts_of(l8, ops), l8, units) + dispatches * kNominalDispatchPs);
      return run < kTinyRunPs;
    };
    // The surface's operations a sample under `ev`, from a one-off package of it.
    const auto operations = [&](const SurfaceCase& c, std::uint32_t lc) -> std::optional<std::uint64_t> {
      Resources r;
      auto f = frame_of({kernel_draw(c, r, lc)}, steps_of(c));
      auto pkg = Package::open(r.fn(), surfaces_of(std::vector{f}));
      if (!pkg) return std::nullopt;
      const Surface* s = pkg->find(f->scene3->draws[0].kernel.kernel, outputs_hash(f->scene3->draws[0].kernel.outputs));
      if (!s || !s->error.empty()) return std::nullopt;
      return ev == Evaluator::Tape ? s->tape_operations : s->operations;
    };
    // rows: one step of 64 x (K k), chunks of k rows.
    for (const char* n : kRowsSurfaces) {
      const Pick& pk = picks[n];
      const auto ops = operations(pk.c, pk.lc);
      if (!ops) {
        d.error += std::string(n) + ": no package; ";
        continue;
      }
      std::vector<std::uint32_t> feasible;
      std::string dropped;
      for (std::uint32_t k = 1; k <= 256; k *= 2) {
        bool all = true;
        for (std::uint32_t K : kSweepK) {
          std::string why;
          if (!chunks_fit(streams_layout(64, K * k, 1), *ops, k, kRowsCapPs, &why)) {
            dropped += "k " + std::to_string(k) + " K " + std::to_string(K) + ": " + why + "; ";
            all = false;
            break;
          }
        }
        if (all) feasible.push_back(k);
      }
      std::set<std::uint32_t> ks;
      for (std::uint32_t want : {2u, 8u})
        if (std::find(feasible.begin(), feasible.end(), want) != feasible.end()) ks.insert(want);
      if (!feasible.empty()) ks.insert(feasible.back());
      if (ks.empty() && !feasible.empty()) ks.insert(feasible.front());
      // Production's own chunks (kWideRowsK): Kernel's widest surface, each k within the same cap at every K, else
      // dropped by name.
      if (ev == Evaluator::Kernel && std::string(n) == kWideRowsSurface)
        for (std::uint32_t k : kWideRowsK) {
          bool all = true;
          for (std::uint32_t K : kSweepK) {
            std::string why;
            if (!chunks_fit(streams_layout(64, K * k, 1), *ops, k, kRowsCapPs, &why)) {
              dropped += "wide k " + std::to_string(k) + " K " + std::to_string(K) + ": " + why + "; ";
              all = false;
              break;
            }
          }
          if (all) ks.insert(k);
        }
      std::string listed;
      for (std::uint32_t k : ks) listed += (listed.empty() ? "" : ",") + std::to_string(k);
      d.manifest.push_back(std::string("calibrate-expr manifest evaluator=") + evaluator_name(ev) + " design=rows surface=\"" +
                           n + "\" ops=" + std::to_string(*ops) + " k=" + listed + " K=1,2,4,8 dropped=\"" +
                           (feasible.empty() ? "every k: " : "") + dropped + "\"");
      if (ks.empty()) d.error += std::string(evaluator_name(ev)) + " rows " + n + ": no k within the cap; ";
      for (std::uint32_t k : ks)
        for (std::uint32_t K : kSweepK) {
          Candidate cand;
          cand.c = pk.c;
          cand.c.u = 64, cand.c.v = K * k;
          cand.c.leaves = leaves_at(pk.lc, {0.0f});
          CalRun& r = cand.run;
          r.rows = true, r.surface = n, r.u = 64, r.v = K * k, r.steps = 1, r.k = k, r.K = K, r.ops = *ops;
          r.dispatch_ns = std::uint64_t(k) * 1000;
          r.l = streams_layout(r.u, r.v, 1);
          r.table_ps = K * single_ps(Pass::Evaluate, table, counts_of(r.l, *ops), r.l, k);
          const std::string shape = std::string(evaluator_name(ev)) + ".rows." + n + ".64x" + std::to_string(k) + "-rows";
          r.points = {{Pass::Evaluate, shape + ".evaluate", tiny(Pass::Evaluate, streams_layout(64, 8 * k, 1), *ops, k, 1)}};
          r.name = shape + ".K" + std::to_string(K);
          made.push_back(std::move(cand));
        }
    }
    // steps: K steps of one grid, chunks of one step.
    {
      const Pick& pk = picks[kStepsSurface];
      const auto ops = operations(pk.c, pk.lc);
      if (!ops) d.error += std::string(kStepsSurface) + ": no package; ";
      for (const auto [u, v] : kStepsGrids) {
        if (!ops) break;
        std::string dropped;
        bool all = true;
        for (std::uint32_t K : kSweepK) {
          const StreamsLayout l = streams_layout(u, v, K);
          std::string why;
          if (!chunks_fit(l, *ops, extent(Pass::Fixup, l) / K, kStepsCapPs, &why)) {
            dropped = "K " + std::to_string(K) + ": " + why;
            all = false;
            break;
          }
        }
        const StreamsLayout one = streams_layout(u, v, 1);
        d.manifest.push_back(std::string("calibrate-expr manifest evaluator=") + evaluator_name(ev) +
                             " design=steps surface=\"" + kStepsSurface + "\" grid=" + std::to_string(u) + "x" +
                             std::to_string(v) + " seam_words=" + std::to_string(one.seam_words) + " units_a_step=" +
                             std::to_string(extent(Pass::Fixup, one)) + " K=" + (all ? "1,2,4,8" : "") + " dropped=\"" +
                             dropped + "\"");
        if (!all) continue;
        for (std::uint32_t K : kSweepK) {
          Candidate cand;
          cand.c = pk.c;
          cand.c.u = u, cand.c.v = v;
          std::vector<float> times;
          for (std::uint32_t s = 0; s < K; ++s) times.push_back(0.1f * float(s));
          cand.c.leaves = leaves_at(pk.lc, times);
          CalRun& r = cand.run;
          r.rows = false, r.surface = kStepsSurface, r.u = u, r.v = v, r.steps = K, r.k = 0, r.K = K, r.ops = *ops;
          r.l = streams_layout(u, v, K);
          r.dispatch_ns = extent(Pass::Fixup, one) * 1000;
          const std::string shape = std::string(evaluator_name(ev)) + ".steps." + kStepsSurface + "." +
                                    std::to_string(u) + "x" + std::to_string(v);
          const StreamsLayout l8 = streams_layout(u, v, 8);
          const std::uint64_t a_step = extent(Pass::Fixup, one);
          r.points = {{Pass::Fixup, shape + ".fixup", tiny(Pass::Fixup, l8, *ops, a_step, 1)},
                      {Pass::Flags, shape + ".flags", tiny(Pass::Flags, l8, *ops, a_step, 1)}};
          r.name = shape + ".K" + std::to_string(K);
          made.push_back(std::move(cand));
        }
      }
    }
    // One package and one registry for every run of the evaluator.
    std::vector<std::shared_ptr<const scene::FrameDescription>> frames;
    for (Candidate& cand : made) {
      const std::uint32_t lc = picks[cand.run.surface].lc;
      cand.run.frame = frame_of({kernel_draw(cand.c, *set.res, lc)}, cand.run.steps);
      frames.push_back(cand.run.frame);
    }
    set.pkg = Package::open(set.res->fn(), surfaces_of(frames));
    if (!set.pkg) {
      d.error += std::string(evaluator_name(ev)) + ": the package did not open; ";
      continue;
    }
    set.reg = ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(set.pkg, o);
    std::string error;
    set.warmed = graph::Pipelines::warm(*set.reg, dev, nullptr, &error);
    if (!set.warmed) {
      d.error += std::string(evaluator_name(ev)) + ": pipelines: " + error + "; ";
      continue;
    }
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
      std::set<std::string> growing;
      for (const Candidate& cand : made)
        for (const CalRun::Point& pt : cand.run.points)
          if (pt.pass == p && pt.growing) growing.insert(pt.shape);
      std::string listed;
      for (const std::string& g : growing) listed += (listed.empty() ? "" : ",") + g;
      d.manifest.push_back(std::string("calibrate-expr growing evaluator=") + evaluator_name(ev) + " pass=" + pass_name(p) +
                           " shapes=" + listed);
      if (growing.empty())
        d.error += std::string(evaluator_name(ev)) + " " + pass_name(p) + ": no tiny growing shape to read B from; ";
    }
    d.sets.push_back(std::move(set));
    for (Candidate& cand : made) {
      cand.run.set = d.sets.size() - 1;
      d.runs.push_back(std::move(cand.run));
    }
  }
  return d;
}

check::RunExecution execute_run(gpu::Device& dev, const CalDesign& d, const CalRun& r) {
  return execute_run(dev, d, r, Form::Fused);
}

check::RunExecution execute_run(gpu::Device& dev, const CalDesign& d, const CalRun& r, Form form,
                                const check::KeepAwake* awake, bool require_handover) {
  const CalSet& s = d.sets[r.set];
  const bool fused = form == Form::Fused;
  if (!fused && !s.reg_separate) {
    check::RunExecution x;
    x.error = "the separate form's registry is not made (add_separate_form)";
    return x;
  }
  FrameSetup f(dev, fused ? s.reg : s.reg_separate, r.frame, s.pkg, *s.res, r.steps, graph::Answer::Keep,
               fused ? s.warmed : s.warmed_separate, {{"dispatch_ns", r.dispatch_ns}});
  if (!f.error.empty()) {
    check::RunExecution x;
    x.error = f.error;
    return x;
  }
  return execute_runs(f, "calibrate-expr." + r.name + (fused ? "" : ".separate"), awake, require_handover);
}

std::string add_separate_form(gpu::Device& dev, CalDesign& d) {
  const Options o = calibration_options(Form::Separate);
  for (CalSet& s : d.sets) {
    s.reg_separate = s.ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(s.pkg, o);
    std::string error;
    s.warmed_separate = graph::Pipelines::warm(*s.reg_separate, dev, nullptr, &error);
    if (!s.warmed_separate) return std::string(evaluator_name(s.ev)) + ": separate pipelines: " + error;
  }
  return "";
}

std::vector<OccupancyArm> occupancy_pair(const CalDesign& d, const ExecuteForm& execute) {
  std::vector<OccupancyArm> out;
  const Form forms[] = {Form::Fused, Form::Separate};
  const auto form_name = [](Form f) { return f == Form::Fused ? "fused" : "separate"; };
  for (const char* name : kOccupancyRuns) {
    const CalRun* r = nullptr;
    for (const CalRun& x : d.runs)
      if (x.name == name) r = &x;
    std::vector<OccupancyArm> arms;
    for (Form f : forms)
      for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
        OccupancyArm a;
        a.run = name, a.form = f, a.pass = p;
        if (!r) a.refusal = "the run is not in the design";
        arms.push_back(std::move(a));
      }
    if (r)
      for (std::size_t e = 0; e < kOccupancyWarmups + kOccupancyJudged; ++e)
        for (std::size_t fi = 0; fi < 2; ++fi) {
          const check::RunExecution x = execute(*r, forms[fi]);
          if (e < kOccupancyWarmups) continue;
          for (std::size_t pi = 0; pi < 3; ++pi) {
            OccupancyArm& a = arms[fi * 3 + pi];
            if (!a.refusal.empty()) continue;
            if (!x.error.empty()) {
              a.refusal = "execution " + std::to_string(e) + ": " + x.error;
              continue;
            }
            std::optional<std::uint64_t> ns;
            std::size_t found = 0;
            for (const check::RunTimes& u : x.units)
              for (const check::RunTime& t : u.runs)
                if (!t.empty && t.pass == std::uint32_t(a.pass) && ours(t.implementation)) ++found, ns = t.measured_ns;
            if (found != 1 || !ns)
              a.refusal = "execution " + std::to_string(e) + ": " + std::to_string(found) +
                          " brackets of the template" + (found == 1 ? ", unanswered" : "");
            else
              a.samples_ns.push_back(*ns);
          }
        }
    for (OccupancyArm& a : arms) {
      if (a.refusal.empty()) a.median_ps = check::median_of_ns(a.samples_ns);
      std::printf("calibrate-expr occupancy run=%s form=%s template=%s median_ps=%s samples_ns=%s refusal=%s\n",
                  a.run.c_str(), form_name(a.form), pass_name(a.pass),
                  a.median_ps ? std::to_string(*a.median_ps).c_str() : "na", joined(a.samples_ns).c_str(),
                  a.refusal.empty() ? "none" : a.refusal.c_str());
    }
    for (std::size_t pi = 0; pi < 3; ++pi) {
      const OccupancyArm &fu = arms[pi], &se = arms[3 + pi];
      if (fu.median_ps && se.median_ps && *fu.median_ps)
        std::printf("calibrate-expr occupancy run=%s template=%s separate_over_fused=%.4f\n", name,
                    pass_name(Pass(pi)), double(*se.median_ps) / double(*fu.median_ps));
    }
    for (OccupancyArm& a : arms) out.push_back(std::move(a));
  }
  std::fflush(stdout);
  return out;
}

bool CalArtifacts::open(const std::string& dir, const std::string& run_id, std::optional<gpu::DeviceClass> cls,
                        std::string* error, Form form) {
  writers_.clear();
  form_ = form;
  std::vector<check::NamedSpec> specs = calibration_specs(run_id, cls);
  if (form == Form::Separate)
    for (check::NamedSpec& n : specs)
      for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel})
        for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags})
          if (calibration_fit_name(ev, p) == n.name) n.spec.dispatches = dispatches_of(p, Form::Separate);
  for (const check::NamedSpec& n : specs) {
    auto w = std::make_unique<check::CalibrationArtifactWriter>();
    std::string e;
    const std::string path = dir + "/" + calibration_artifact_file(n.name);
    if (!w->open(path, std::span<const check::NamedSpec>(&n, 1), &e)) {
      if (error) *error = path + ": " + e;
      return false;
    }
    writers_.emplace_back(n.name, std::move(w));
  }
  return true;
}

bool CalArtifacts::add(const CalPoint& p, std::string* error) {
  if (p.form != form_) {
    if (error) *error = "a point of the other form: " + p.point.shape;
    return false;
  }
  const std::string name = calibration_fit_name(p.ev, p.pass);
  for (auto& [n, w] : writers_)
    if (n == name) return w->add(p.point, error);
  if (error) *error = "no artifact for the fit " + name;
  return false;
}

bool CalArtifacts::note(const std::string& text, std::string* error) {
  bool ok = true;
  for (auto& [n, w] : writers_) {
    std::string e;
    if (!w->note(text, &e)) {
      ok = false;
      if (error) *error += n + ": " + e + "; ";
    }
  }
  return ok;
}

bool CalArtifacts::close(std::string* error, const std::optional<check::ArtifactRefusal>& refusal) {
  bool ok = true;
  for (auto& [n, w] : writers_) {
    std::string e;
    if (!w->close(&e, refusal)) {
      ok = false;
      if (error) *error += n + ": " + e + "; ";
    }
  }
  return ok;
}

AwakePreflight awake_preflight(const CalDesign& d, const ExecuteRun& execute) {
  AwakePreflight out;
  const CalRun* r = nullptr;
  for (const CalRun& x : d.runs)
    if (x.name == kPreflightRun) r = &x;
  if (!r) {
    out.error = std::string("the preflight's run ") + kPreflightRun + " is not in the design";
    return out;
  }
  constexpr std::uint32_t tmpl = std::uint32_t(Pass::Evaluate);
  const auto ns = [](std::optional<std::uint64_t> v) { return v ? std::to_string(*v) : std::string("na"); };
  std::vector<check::AwakeSample> samples;
  for (std::size_t i = 0; i < check::kPreflightExecutions; ++i) {
    const check::RunExecution x = execute(*r);
    if (!x.error.empty() || x.units.size() != 1) {
      out.error = "preflight execution " + std::to_string(i) + ": " + (x.error.empty() ? "not one unit" : x.error);
      return out;
    }
    const check::RunTimes& t = x.units.front();
    std::optional<std::uint64_t> empty, work;
    std::size_t works = 0;
    for (const check::RunTime& b : t.runs) {
      if (b.empty) empty = b.measured_ns;
      else if (b.pass == tmpl && ours(b.implementation)) ++works, work = b.measured_ns;
    }
    if (works != 1) {
      out.error = "preflight execution " + std::to_string(i) + ": " + std::to_string(works) + " evaluate brackets";
      return out;
    }
    char line[256];
    std::snprintf(line, sizeof line, "calibrate-expr preflight sample=%zu handover_ns=%s empty_ns=%s work_ns=%s", i,
                  ns(t.handover_ns).c_str(), ns(empty).c_str(), ns(work).c_str());
    out.lines.push_back(line);
    if (t.handover_ns && empty && work) samples.push_back({*t.handover_ns, *empty, *work});
  }
  out.verdict = check::judge_preflight(samples);
  char line[384];
  if (samples.size() != check::kPreflightExecutions)
    std::snprintf(line, sizeof line, "calibrate-expr preflight verdict=sample-count run=%s answered=%zu/%zu", kPreflightRun,
                  samples.size(), check::kPreflightExecutions);
  else
    std::snprintf(line, sizeof line,
                  "calibrate-expr preflight verdict=%s run=%s floor_ns=%llu within_20us=%zu/%zu required=95%% "
                  "empty_median_ns=%.1f required_lt_ns=10000",
                  out.verdict.verdict.c_str(), kPreflightRun, (unsigned long long)out.verdict.floor_ns, out.verdict.within,
                  samples.size(), out.verdict.empty_median_ns);
  out.lines.push_back(line);
  return out;
}

std::string handover_line(std::vector<std::uint64_t> samples_ns) {
  if (samples_ns.empty()) return "calibrate-expr hand-over samples=0 median_ns=na min_ns=na max_ns=na";
  std::sort(samples_ns.begin(), samples_ns.end());
  const std::size_t n = samples_ns.size();
  char line[256];
  std::snprintf(line, sizeof line,
                "calibrate-expr hand-over samples=%zu median_ns=%.1f min_ns=%llu max_ns=%llu (reported, never fitted)", n,
                (double(samples_ns[(n - 1) / 2]) + double(samples_ns[n / 2])) / 2, (unsigned long long)samples_ns.front(),
                (unsigned long long)samples_ns.back());
  return line;
}

bool CalArtifacts::verdict(const std::string& fit_name, const graph::Cost& row, const std::string& failure,
                           std::string* error) {
  for (auto& [n, w] : writers_)
    if (n == fit_name) return w->verdict(fit_name, row, failure, std::nullopt, error);
  if (error) *error = "no artifact for the fit " + fit_name;
  return false;
}

namespace {
std::string u128_text(unsigned __int128 v) {
  if (!v) return "0";
  std::string s;
  for (; v; v /= 10) s.insert(s.begin(), char('0' + int(v % 10)));
  return s;
}
}  // namespace

namespace {
/// A lowered frame's partition of one pass of our work: each chunk's extent, in its index order.
struct Partition {
  std::vector<std::uint64_t> extents;
  const graph::PassCut* cut = nullptr;
  std::string error;
};
Partition partition_of(const graph::Instance& in, Pass p) {
  Partition out;
  std::optional<std::uint32_t> work;  // the work units record the pass of (a unit's works; never an inactive one)
  std::vector<std::pair<std::uint32_t, std::uint64_t>> chunks;
  for (const graph::Unit& u : in.units)
    for (const graph::PassSite& s : u.passes) {
      if (s.kind != graph::PassSite::Kind::Work || s.tmpl != std::uint32_t(p) || s.work >= in.works.size()) continue;
      const graph::Work& w = in.works[s.work];
      if (!ours(w.implementation) || int(p) >= int(w.cuts.size())) continue;
      if (work && *work != s.work) {
        out.error = "more than one work of ours records the pass";
        return out;
      }
      work = s.work, out.cut = &w.cuts[int(p)];
      const std::uint64_t end = s.chunk.end ? s.chunk.end : out.cut->extent;
      chunks.emplace_back(s.chunk.index, end - s.chunk.begin);
    }
  std::sort(chunks.begin(), chunks.end());
  for (const auto& [index, e] : chunks) out.extents.push_back(e);
  if (out.extents.empty()) out.error = "the lowering emits no chunk of the pass";
  return out;
}

std::string extents_text(const std::vector<std::uint64_t>& v) {
  std::string s;
  for (std::uint64_t x : v) s += (s.empty() ? "" : ",") + std::to_string(x);
  return s.empty() ? "none" : s;
}
}  // namespace

Overcharge overcharge_at_tight_points(gpu::DeviceClass cls, Evaluator ev, Pass p, const check::CostCalibration& c,
                                      std::span<const check::SweepPoint> points, Form form,
                                      const OverchargeForcing& forcing) {
  Overcharge out;
  const std::string fit = calibration_fit_name(ev, p);
  const auto fail = [&](const std::string& why) {
    if (out.failure.empty()) out.failure = why;
  };
  if (c.charges.size() != c.tight.size()) {
    fail("the fit's tight points and their charges differ in number");
    return out;
  }
  if (c.charges.empty()) {
    fail("no tight point to charge");
    return out;
  }
  // The fit's row as the pass's coefficients, priced as the row (Provisional: no swept ranges, no provisional maximum).
  Coefficients row = provisional_coefficients(ev);
  row.name = "the sitting's fitted row";
  row.dispatch_fs[int(p)] = c.envelope.fixed, row.group_fs[int(p)] = c.envelope.unit;
  for (const graph::Cost::CountPrice& q : c.envelope.counts) {
    if (q.name == kEvaluations) row.operation_fs = q.price;
    else if (q.name == kDepth) row.latency_fs = q.price;
    else if (q.name == kSeamScan) row.scan_fs = q.price;
    else fail("the row prices a count the pass does not declare: " + q.name);
  }
  for (auto& pr : row.provenance) pr = graph::Cost::Provenance::Provisional;
  Options o;
  o.form = form;
  o.coefficients = row;
  auto dev = gpu::trace::TraceDevice::running(cls);
  const CalDesign d = calibration_design(*dev, {ev});
  if (!d.error.empty()) {
    fail("the design: " + d.error);
    return out;
  }
  // The candidate's registry (production's lowering of the row: its cut, and the diagnostic's own partition) and the
  // sweep's (the fixture row of one microsecond a unit, which with dispatch_ns forces the measured chunks).
  const auto reg = ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(d.sets.front().pkg, o);
  const Options forced_o = calibration_options(form);
  const auto forced_reg = ev == Evaluator::Tape ? tape_registry(forced_o) : kernel_registry(d.sets.front().pkg, forced_o);
  // The fit's swept ranges by term name (CostCalibration::swept: "fixed", "unit", each count, over its points'
  // one-dispatch columns, PassCut::single's), and the candidate cut's term names in its charged columns' order.
  std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> swept;
  for (const check::SweptRange& r : c.swept) swept[r.name] = {r.min, r.max};
  std::vector<std::string> names = {"fixed", "unit"};
  for (const graph::Cost::CountPrice& q : cost_of(p, row, form).counts) names.push_back(q.name);
  std::map<std::string, std::uint64_t> excess;  // per term, the largest excess over its swept maximum
  std::size_t production_chunks = 0, production_outside = 0;
  for (std::size_t i = 0; i < c.charges.size(); ++i) {
    const check::TightCharge& q = c.charges[i];
    if (q.input >= points.size()) {
      fail(c.tight[i] + ": no such point");
      continue;
    }
    const check::SweepPoint& pt = points[q.input];
    const std::string fused = fused_shape(pt.shape);
    const std::string run = fused.substr(0, fused.rfind('.')) + ".K" + std::to_string(pt.chunks);
    const CalRun* r = nullptr;
    for (const CalRun& x : d.runs)
      if (x.name == run) r = &x;
    if (!r) {
      fail(c.tight[i] + ": the design holds no run " + run);
      continue;
    }
    const CalSet& set = d.sets[r->set];
    std::size_t unit_at = 0;
    while (unit_at < pt.columns.size() && pt.columns[unit_at].first != "unit") ++unit_at;
    if (unit_at == pt.columns.size()) {
      fail(c.tight[i] + ": no unit column");
      continue;
    }
    std::vector<std::uint64_t> measured;
    for (const std::vector<std::uint64_t>& chunk : pt.chunk_columns)
      measured.push_back(unit_at < chunk.size() ? chunk[unit_at] : 0);
    // Form C: the point's frame through the production lowering, its chunks forced as the sweep forced them.
    const std::uint64_t forced_ns = forcing.dispatch_ns ? forcing.dispatch_ns(*r) : r->dispatch_ns;
    FrameSetup ffs(*dev, forced_reg, r->frame, set.pkg, *set.res, r->steps, graph::Answer::Keep, {},
                   {{"dispatch_ns", forced_ns}});
    if (!ffs.error.empty()) {
      fail(c.tight[i] + ": the forced lowering: " + ffs.error);
      continue;
    }
    const graph::Instantiated forced_in = graph::instantiate(ffs.ic);
    if (!forced_in.instance) {
      fail(c.tight[i] + ": the forced lowering is not instantiated: " + forced_in.error);
      continue;
    }
    const Partition emitted = partition_of(*forced_in.instance, p);
    // The candidate's own lowering: its PassCut prices the emitted chunks; its own partition is the diagnostic's.
    FrameSetup fs(*dev, reg, r->frame, set.pkg, *set.res, r->steps);
    if (!fs.error.empty()) {
      fail(c.tight[i] + ": " + fs.error);
      continue;
    }
    const graph::Instantiated in = graph::instantiate(fs.ic);
    if (!in.instance) {
      fail(c.tight[i] + ": not instantiated: " + in.error);
      continue;
    }
    const Partition production = partition_of(*in.instance, p);
    const graph::PassCut* cut = production.cut;
    if (!emitted.error.empty() || !cut) {
      fail(c.tight[i] + ": " + (emitted.error.empty() ? "no cut of the pass" : "the forced lowering: " + emitted.error));
      continue;
    }
    unsigned __int128 plan = 0;
    for (std::uint64_t e : emitted.extents) plan += cut->at_fs(e);
    ++out.judged;
    const long double headroom = 1 + q.headroom, tight = 1 + check::kTightWithin;
    const long double ratio = q.target_ps ? (long double)plan / (1000.L * q.target_ps) : 0;
    const long double rounding = q.fitted_ps > 0 ? (long double)q.envelope_fs / (1000 * q.fitted_ps * headroom) : 0;
    std::string why;
    if (emitted.extents != measured)
      why = "the lowering emits a partition the sweep did not measure (" + std::to_string(emitted.extents.size()) +
            " chunks " + extents_text(emitted.extents) + " against " + std::to_string(measured.size()) + " measured " +
            extents_text(measured) + ")";
    if (plan != q.envelope_fs)
      why += std::string(why.empty() ? "" : "; ") + "the lowered plan's charge is not the fit's";
    // ratio over headroom x rounding x tight, cross-multiplied after cancelling the headroom (N3's form: the band edge
    // inclusive without a floating-point tolerance).
    if (q.target_ps && q.fitted_ps > 0 && plan * q.fitted_ps > q.envelope_fs * (q.target_ps * tight))
      why += std::string(why.empty() ? "" : "; ") + "above the over-charge bound";
    if (!q.target_ps && plan) why += std::string(why.empty() ? "" : "; ") + "a charge against no work";
    char line[1024];
    std::snprintf(line, sizeof line,
                  "calibrate-expr overcharge %s point=\"%s\" K=%u emitted=%zu:%s measured=%zu:%s partition=%s plan_fs=%s "
                  "row_fs=%s target_ns=%.3f estimate_over_target=%.6Lf bound=%.6Lf rounding=%.6Lf%s%s",
                  fit.c_str(), pt.shape.c_str(), pt.chunks, emitted.extents.size(), extents_text(emitted.extents).c_str(),
                  measured.size(), extents_text(measured).c_str(), emitted.extents == measured ? "same" : "MISMATCH",
                  u128_text(plan).c_str(), u128_text(q.envelope_fs).c_str(), double(q.target_ps) / 1000, ratio,
                  headroom * rounding * tight, rounding, why.empty() ? "" : " FAILS: ", why.c_str());
    out.lines.push_back(line);
    if (!why.empty()) fail(c.tight[i] + ": " + why);
    // The diagnostic (never judged): production's own partition of the frame under the candidate at the class's bound,
    // each chunk's one-dispatch columns against the fit's swept ranges.
    std::string outside;
    if (production.error.empty()) {
      for (std::uint64_t e : production.extents) {
        const std::vector<std::uint64_t> cols = cut->charged(e, 1);  // at one dispatch, as the ranges were swept
        ++production_chunks;
        bool any = false;
        for (std::size_t t = 0; t < cols.size() && t < names.size(); ++t) {
          const auto it = swept.find(names[t]);
          if (it == swept.end() || cols[t] <= it->second.second) continue;
          any = true;
          std::uint64_t& x = excess[names[t]];
          x = std::max(x, cols[t] - it->second.second);
          outside += " " + names[t] + "=" + std::to_string(cols[t]) + ">" + std::to_string(it->second.second);
        }
        production_outside += any;
      }
    }
    std::snprintf(line, sizeof line, "calibrate-expr production %s point=\"%s\" K=%u chunks=%zu:%s%s%s (never judged)",
                  fit.c_str(), pt.shape.c_str(), pt.chunks, production.extents.size(),
                  extents_text(production.extents).c_str(), production.error.empty() ? "" : " error=",
                  production.error.c_str());
    out.lines.push_back(std::string(line) + (outside.empty() ? " inside_swept" : " outside_swept:" + outside));
  }
  std::string terms;
  for (const auto& [name, x] : excess) terms += " " + name + "=+" + std::to_string(x);
  out.lines.push_back("calibrate-expr production_outside_swept " + fit + " chunks=" + std::to_string(production_outside) +
                      " of " + std::to_string(production_chunks) + (terms.empty() ? " (none)" : " largest_excess:" + terms) +
                      " (a diagnostic of the candidate's own cuts, never judged)");
  return out;
}

SittingVerdicts record_verdicts(CalArtifacts& artifacts, const std::string& dir, gpu::DeviceClass cls, bool measured,
                                std::optional<double> handover_median_ns,
                                const std::function<void(const std::string&, check::CostCalibration&)>& before_check,
                                Form form) {
  SittingVerdicts out;
  const std::vector<std::string> paths = calibration_artifact_paths(dir);
  std::string e;
  std::vector<SittingFit> fits = refit_sitting(paths, &e, /*before_verdict=*/true);
  if (before_check)
    for (SittingFit& f : fits) before_check(f.name, f.c);
  if (!e.empty()) {
    out.error = e;
    return out;
  }
  for (const SittingFit& f : fits) {
    std::string failure;
    if (!measured) {
      failure = "not measured";
    } else if (f.c.refused) {
      failure = "the fit is refused: " + f.c.refusal;
    } else if (f.c.provenance != graph::Cost::Provenance::Calibrated) {
      failure = "the fit is not Calibrated" + (f.c.refusal.empty() ? std::string() : ": " + f.c.refusal);
    } else {
      const FixedDetermination fixed = fixed_determination(f.name, f.art.points, f.c);
      if (!fixed.accepted) failure = "its fixed term is not identified: " + fixed.refusal;
      const Overcharge oc = overcharge_at_tight_points(cls, f.ev, f.pass, f.c, f.art.points, form);
      out.lines.insert(out.lines.end(), oc.lines.begin(), oc.lines.end());
      if (!oc.failure.empty()) failure += std::string(failure.empty() ? "" : "; ") + "over-charge: " + oc.failure;
    }
    std::string we;
    if (!artifacts.verdict(f.name, f.c.envelope, failure, &we)) {
      out.error += f.name + ": " + we + "; ";
      continue;
    }
    ++(failure.empty() ? out.passed : out.refused);
    if (f.pass == Pass::Evaluate) {
      std::optional<double> fixed_ns;
      for (const check::TermFit& t : f.c.fit)
        if (t.name == "fixed" && t.fitted) fixed_ns = t.fitted_ps / 1000;
      char line[384];
      std::snprintf(line, sizeof line,
                    "calibrate-expr evaluate-handover %s fixed_fitted_ns=%s handover_median_ns=%s threshold_ns=%llu "
                    "finding=%s",
                    f.name.c_str(), fixed_ns ? std::to_string(*fixed_ns).c_str() : "na",
                    handover_median_ns ? std::to_string(*handover_median_ns).c_str() : "na",
                    (unsigned long long)kHandoverFindingNs,
                    !fixed_ns || !handover_median_ns ? "unread"
                    : std::abs(*fixed_ns - *handover_median_ns) <= double(kHandoverFindingNs)
                        ? "yes (the fixed term is within the threshold of the hand-over: for the coordinator)"
                        : "no");
      out.lines.push_back(line);
    }
    out.lines.push_back("calibrate-expr verdict " + f.name + " covers=overcharge chain=owed status=" +
                        (failure.empty() ? "passed" : "refused reason=\"" + failure + "\""));
  }
  for (const std::string& path : paths) {
    const check::CalibrationStatus st = check::calibration_status(path);
    out.lines.push_back("calibrate-expr status " + std::filesystem::path(path).filename().string() + " " + st.line() +
                        " state=\"" + calibration_state_phrase(st.state) + "\"");
  }
  return out;
}

std::string separate_shape(const std::string& shape) {
  const auto a = shape.find('.');
  const auto b = a == std::string::npos ? std::string::npos : shape.find('.', a + 1);
  if (b == std::string::npos) return shape + "-separate";
  return shape.substr(0, b) + "-separate" + shape.substr(b);
}

std::string fused_shape(const std::string& shape) {
  const auto at = shape.find("-separate.");
  return at == std::string::npos ? shape : shape.substr(0, at) + shape.substr(at + 9);
}

std::vector<CalPoint> measure_design(const gpu::Device& dev, const CalDesign& d, std::uint32_t passes,
                                     const ExecuteRun& execute, const std::function<void(const CalPoint&)>& on_point) {
  return measure_design_forms(dev, d, passes, [&](const CalRun& r, Form) { return execute(r); }, false, on_point);
}

std::vector<CalPoint> measure_design_forms(const gpu::Device& dev, const CalDesign& d, std::uint32_t passes,
                                           const ExecuteForm& execute, bool both,
                                           const std::function<void(const CalPoint&)>& on_point) {
  std::vector<CalPoint> out;
  std::vector<Form> forms = {Form::Fused};
  if (both) forms.push_back(Form::Separate);
  for (std::uint32_t pass = 0; pass < passes; ++pass)
    for (const CalRun& r : d.runs) {
      // One set of executions a form serves every template the run is a point of; the forms alternate execution by
      // execution, fused first.
      std::vector<std::vector<check::RunExecution>> xs(forms.size());
      for (std::size_t e = 0; e < check::kTimingWarmups + check::kTimingRepeats; ++e)
        for (std::size_t fi = 0; fi < forms.size(); ++fi) xs[fi].push_back(execute(r, forms[fi]));
      for (std::size_t fi = 0; fi < forms.size(); ++fi)
        for (const auto& [p, fused_name, growing] : r.points) {
          const std::string shape = forms[fi] == Form::Fused ? fused_name : separate_shape(fused_name);
          std::size_t next = 0;
          const std::uint32_t tmpl = std::uint32_t(p);
          const std::vector<check::RunExecution>& mine = xs[fi];
          CalPoint cp;
          cp.ev = d.sets[r.set].ev, cp.pass = p, cp.run = r.name, cp.form = forms[fi];
          cp.point = check::measure_point(
              dev, [&]() { return next < mine.size() ? mine[next++] : check::RunExecution{{}, "no execution left"}; },
              extent(p, r.l), r.K, pass,
              check::PointShape{shape, growing, check::RunGranularity::Pass,
                                [tmpl](const check::RunTime& t) { return t.pass == tmpl && ours(t.implementation); }});
          const check::SweepPoint& sp = cp.point;
          std::string cols;
          for (const auto& [name, v] : sp.columns) cols += (cols.empty() ? "" : ",") + name + "=" + std::to_string(v);
          std::printf("calibrate-expr point shape=%s growing=%d K=%u pass=%u template=%s grid=%ux%u steps=%u ops=%llu median_ps=%s "
                      "empty_median_ps=%s samples_ns=%s empty_samples_ns=%s dispatches=%s columns=%s eligible=%d refusal=%s\n",
                      shape.c_str(), growing ? 1 : 0, r.K, pass, pass_name(p), r.u, r.v, r.steps, (unsigned long long)r.ops,
                      sp.median_ps ? std::to_string(*sp.median_ps).c_str() : "na",
                      sp.empty_median_ps ? std::to_string(*sp.empty_median_ps).c_str() : "na",
                      joined(sp.samples_ns).c_str(), joined(sp.empty_samples_ns).c_str(),
                      joined(std::vector<std::uint64_t>(sp.chunk_dispatches.begin(), sp.chunk_dispatches.end())).c_str(),
                      cols.c_str(), sp.eligible ? 1 : 0, sp.refusal.empty() ? "none" : sp.refusal.c_str());
          if (on_point) on_point(cp);
          out.push_back(std::move(cp));
        }
    }
  std::fflush(stdout);
  return out;
}

WarmUp warm_until_steady(const std::function<std::optional<std::uint64_t>(std::uint32_t, std::string*)>& round,
                         std::uint32_t max_rounds, double agreement) {
  WarmUp w;
  for (std::uint32_t i = 1; i <= max_rounds; ++i) {
    std::string e;
    const std::optional<std::uint64_t> m = round(i, &e);
    if (!m) {
      w.error = "warm-up round " + std::to_string(i) + " measured nothing: " + (e.empty() ? "no median" : e);
      std::printf("calibrate-expr warm-up round=%u median_ps=na error=\"%s\"\n", i, w.error.c_str());
      break;
    }
    w.medians_ps.push_back(*m);
    bool agrees = false;
    if (w.medians_ps.size() >= 2) {
      const double a = double(w.medians_ps[w.medians_ps.size() - 2]), b = double(*m);
      agrees = std::abs(a - b) <= agreement * std::min(a, b);
    }
    std::printf("calibrate-expr warm-up round=%u median_ps=%llu agrees_with_previous=%d\n", i, (unsigned long long)*m,
                agrees ? 1 : 0);
    if (agrees) {
      w.steady = true;
      break;
    }
  }
  if (w.steady)
    std::printf("calibrate-expr warm-up steady after %zu rounds\n", w.medians_ps.size());
  else if (w.error.empty())
    std::printf("calibrate-expr warm-up not steady: the bound of %u rounds was reached without two successive medians "
                "within %.0f%%\n",
                max_rounds, agreement * 100);
  std::fflush(stdout);
  return w;
}

const CalRun* heaviest_run(const CalDesign& d) {
  bool tape = false;
  for (const CalRun& r : d.runs) tape = tape || (r.rows && d.sets[r.set].ev == Evaluator::Tape);
  const CalRun* best = nullptr;
  const auto weight = [](const CalRun& r) { return r.table_ps; };
  for (const CalRun& r : d.runs) {
    if (!r.rows || (tape && d.sets[r.set].ev != Evaluator::Tape)) continue;
    if (!best || weight(r) > weight(*best)) best = &r;
  }
  return best;
}

WarmUp warm_device(const gpu::Device& dev, const CalDesign& d, const ExecuteRun& execute) {
  const CalRun* r = heaviest_run(d);
  if (!r) {
    WarmUp w;
    w.error = "the design holds no rows run to warm the device with";
    std::printf("calibrate-expr warm-up error=\"%s\"\n", w.error.c_str());
    return w;
  }
  std::printf("calibrate-expr warm-up run=%s agreement=%.2f max_rounds=%u\n", r->name.c_str(), kWarmAgreement,
              kWarmMaxRounds);
  constexpr std::uint32_t tmpl = std::uint32_t(Pass::Evaluate);
  return warm_until_steady([&](std::uint32_t, std::string* e) -> std::optional<std::uint64_t> {
    const check::SweepPoint sp = check::measure_point(
        dev, [&]() { return execute(*r); }, extent(Pass::Evaluate, r->l), r->K, 0,
        check::PointShape{r->name + ".warm-up", false, check::RunGranularity::Pass,
                          [](const check::RunTime& t) { return t.pass == tmpl && ours(t.implementation); }});
    if (!sp.refusal.empty() || !sp.median_ps) {
      *e = sp.refusal.empty() ? "no median" : sp.refusal;
      return std::nullopt;
    }
    return *sp.median_ps;
  });
}

std::vector<CalFit> fit_design(const std::vector<CalPoint>& points, gpu::DeviceClass cls, const std::string& run_id) {
  std::vector<CalFit> out;
  std::set<Evaluator> evs;
  for (const CalPoint& p : points) evs.insert(p.ev);
  for (Evaluator ev : evs)
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
      std::vector<check::SweepPoint> mine;
      for (const CalPoint& cp : points)
        if (cp.ev == ev && cp.pass == p) mine.push_back(cp.point);
      if (mine.empty()) continue;
      CalFit f;
      f.ev = ev, f.pass = p;
      const check::NamedSpec spec = calibration_spec(ev, p, run_id, cls);
      f.terms = spec.spec.terms;
      f.c = check::calibrate_cost(mine, spec.spec);
      print_calibration_fit(spec.name, mine.size(), f.c);
      f.fixed = fixed_determination(spec.name, mine, f.c);
      for (const std::string& l : f.fixed.lines) std::printf("%s\n", l.c_str());
      out.push_back(std::move(f));
    }
  std::fflush(stdout);
  return out;
}

}  // namespace palladion::render::exprnodes::test
