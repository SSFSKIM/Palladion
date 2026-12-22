// pld-overlay2d-sweep: the overlay resolve's calibration sitting on N3's stamp-free form (graph/check/calibrate.h) and
// its judge. Run through cpp/gpu/testkit/run_battery.sh by the n4-2d-sweep and n4-2d-judge jobs (check.sh's sweep and
// judge harnesses), Metal only on the mini; on the trace devices it lowers, records and reads its brackets (answered by
// the trace device), so nothing there is a measurement and every fit is refused by name.
//
// Overlay2dSweep: the boundary cut's sitting (ResolveForm::Boundary: a pass a list, a row a list), over the plan of
// tests/calibrate_plan.h (its header and pld_overlay2d_test's Overlay2dCalibratePlan say what each shape varies and
// check each row's rank). Each plan point gives a point a list it holds groups of (sitting_points; the list's name in
// its shape), each point one run: its list's chunks cut by the instance's own time rule (a fixture Cost a row, a
// STAND-IN never taken by production: 1 ns a group, so dispatch_ns = g cuts each list's chunks of g groups;
// production's counts at 0 ps, so a run's columns carry them), each template's chunks bracketed once as a run
// (InstanceContext::time_each_pass, nothing stamped inside), beside the unit's empty pair (empty_bracket), the resolve
// alone bracketed (bracket_only: commits_of's commits a submission, within kCalibrationMaxCommits), its dispatches
// counted per chunk (recorded_dispatches). Each plan point's frame is set up and instantiated once and serves every
// execution of every pass and both its rows (1 + 7 a point and pass, measure_point); a timed line says what its setup
// and its executions took on the host.
// - Validated: every point executed twice, validated: its run read whole (one run of its K chunks over its list's
//   groups, within the commit cap), its recorded counts equal across the two and to the CPU's (each chunk one
//   dispatch), its run-sum columns equal to the CPU's.
// - Timed: PLD_OVERLAY2D_SWEEP_PASSES passes (2) over the plan, unvalidated (PALLADION_GPU_NO_VALIDATION; refused under
//   validation). No chunk is timed above 6 ms: a tiled shape's and a split frame's chunks share one content, so the mean
//   chunk of a run (less the empty bracket) decides, and where it reads above the cap in the first pass the shape is
//   dropped from that K up in every pass; any other point's whole run decides. Only the tiny-chunk shapes are growing (their
//   intercept reads B). Every point prints one line with all an offline check needs (its row, columns, per-chunk
//   dispatches and columns, samples and empty samples, medians, its brackets and the empty brackets read beside them,
//   the device). Every point handed to a fit is also written, as it is measured, to its row's artifact
//   (graph/check/calibrate_io.h; PLD_OVERLAY2D_SWEEP_ARTIFACT, else $PALLADION_GPU_ARTIFACTS/n4-2d-sweep-points.txt,
//   with -simple and -complex before the extension). Then, a row at a time, calibrate_cost fits the specs of
//   overlay_calibration_specs (the row's terms, and its no-depth comparison) and prints each fit (calibrate_fit.h: B
//   with each intercept's standard error, the single check's form, the swept ranges, the rounding report, the slack),
//   the plan's charge at the row's tight points against its own template (plan_charge.h), and the commands line with
//   the with-commands fit. Report only, never fitted: the comparison pair (fused, separate and boundary on five
//   frames, each node bracketed whole). It commits no row: cost.cpp's are committed only from pld-overlay2d-refit over
//   the artifacts, after the coordinator's read.
//
// Overlay2dJudge: production's rows over the corpus (check_corpus.h: the fixtures, PLD_OVERLAY2D_PACKAGES, the W-math
// capture; PLD_OVERLAY2D_FRAMES picks every frame or the covering subset), at the production width (64), each frame set
// up once and executed 1 + 7 times with the resolve's chunks bracketed once as a run (as the sweep's), judged by
// judge_runs ((a), on a Calibrated row with kOverlay2dBracketNs) and, per run, the bound at run level (run_bound): no
// per-chunk bracket is taken on a production frame.
// - Validated: each frame once, validated: the run read whole.
// - Timed: unvalidated; every frame's runs judged.
#include <tuple>

#include "calibrate_fit.h"
#include "calibrate_plan.h"
#include "check_corpus.h"
#include "frame_admit.h"  // graph/check: HeldOthers, the room-waits line
#include "harness.h"      // graph/check: timed_waits
#include "plan_charge.h"
#include "palladion/graph/check/calibrate.h"
#include "palladion/graph/check/calibrate_io.h"
#include "palladion/graph/check/dispatch_timing.h"
#include "palladion/graph/check/keep_awake.h"
#include "palladion/graph/registry.h"
#include "palladion/render/tier0/pattern.h"
#include "sweep_patterns.h"
#include "take.h"  // graph/check: one timed sample, taken whole

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;
namespace tk = gpu::testkit;

constexpr std::uint32_t kWarmups = check::kTimingWarmups, kRepeats = check::kTimingRepeats;
constexpr std::uint64_t kChunkCapPs = 6'000'000'000;  // no chunk is timed above 6 ms

/// The synthetic frames read no resource (their paths are generated).
const Resources kNoResources = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };

const char* class_name(gpu::DeviceClass c) { return c == gpu::DeviceClass::AppleTile ? "apple_tile" : "vulkan_core"; }

std::uint32_t env_count(const char* name, std::uint32_t fallback) {
  const char* v = std::getenv(name);
  return v && *v ? std::uint32_t(std::stoul(v)) : fallback;
}



/// Per layer of `crossing` at n layers, on one interior pixel of the standard sample pattern: the fragments it cuts
/// that find a free slot (splits) and that find none (merges), following Fragments::applyMask's non-opaque path
/// (tier0_resolve_common.slang:162-186) on the samples alone.
struct Cuts {
  std::uint32_t splits = 0, merges = 0;
};
std::vector<Cuts> crossing_cuts(std::uint32_t n) {
  constexpr std::uint32_t kFragments = 6;  // KF
  const tier0::SamplePattern& sp = tier0::standard_pattern();
  std::vector<std::uint64_t> fm(kFragments, 0);
  fm[0] = ~std::uint64_t(0);
  std::vector<Cuts> out;
  for (std::uint32_t i = 0; i < n; ++i) {
    const float lo = float(crossing_shift(i)) / 8.f, hi = lo + 0.5f;
    std::uint64_t m = 0;
    for (int k = 0; k < tier0::kSamples; ++k) {
      const float v = i % 2 ? sp.x[std::size_t(k)] : sp.y[std::size_t(k)];
      if (v >= lo && v < hi) m |= std::uint64_t(1) << k;
    }
    Cuts c;
    std::uint32_t taken = 0;
    for (std::uint32_t f = 0; f < kFragments; ++f) taken |= (fm[f] ? 1u : 0u) << f;
    const std::uint32_t occupied = taken;
    for (std::uint32_t f = 0; f < kFragments; ++f) {
      if (!((occupied >> f) & 1u)) continue;
      const std::uint64_t in = fm[f] & m, rest = fm[f] & ~m;
      if (!in || !rest) continue;  // missed, or covered whole: no cut
      std::uint32_t g = 0;
      while (g < kFragments && ((taken >> g) & 1u)) ++g;
      if (g < kFragments) {
        taken |= 1u << g;
        fm[g] = in;
        fm[f] = rest;
        ++c.splits;
      } else {
        ++c.merges;
      }
    }
    out.push_back(c);
  }
  return out;
}


bool is_resolve_work(const graph::Work& w) {
  if (!w.fragment) return false;
  for (const PassTemplate& p : w.fragment->passes)
    if (is_resolve_pass(p.name)) return true;
  return false;
}

/// One resolve template's cut in a rig: its index in the work's fragment (RunTime::pass), its groups, chunks, and its
/// largest chunk's site estimate and single figure.
struct TemplateCut {
  std::uint32_t tmpl = 0;
  std::uint64_t extent = 0, most = 0;
  std::uint32_t chunks = 0;  // its sites in the unit (today's lowering gives an empty list one)
  std::uint64_t largest_estimate_ps = 0, largest_single_ps = 0;
};

/// One frame set up and instantiated once for all its executions: the resolve's chunks bracketed beside the unit's
/// empty pair (on apple_tile behind N3's hand-over pair: InstanceContext::handover_bracket, keep_awake.h), each record
/// call's dispatches counted. A sitting's rig brackets each resolve template's chunks as one run (time_each_pass:
/// RunGranularity::Pass), so the boundary cut's two lists are two runs, a run a row; a pair's rig brackets the whole
/// node once (the `timed` tuning: RunGranularity::Node), so its three forms are measured alike.
struct Rig {
  std::unique_ptr<FrameSetup> f;
  Instantiated in;
  std::shared_ptr<std::vector<std::uint32_t>> recorded = std::make_shared<std::vector<std::uint32_t>>();
  std::string error;
  check::RunGranularity granularity = check::RunGranularity::Pass;
  std::map<std::string, TemplateCut> cuts;  // by template name
  std::uint32_t brackets = 0;               // the run brackets one execution takes (the empty pair apart)
  std::uint64_t extent = 0;  // the resolve's groups, every template's
  std::uint32_t chunks = 0;  // its chunks, every template's
  std::uint64_t largest_estimate_ps = 0, largest_single_ps = 0;  // over every template
  const Instance& inst() const { return *in.instance; }
  const TemplateCut* cut(Row r) const {
    const auto it = cuts.find(row_pass(r));
    return it == cuts.end() ? nullptr : &it->second;
  }
};

std::unique_ptr<Rig> rig(gpu::Device& dev, const std::shared_ptr<const RegistrySnapshot>& reg,
                         const std::shared_ptr<const graph::Pipelines>& warmed,
                         const std::shared_ptr<const scene::FrameDescription>& d, const Resources& resources,
                         std::uint32_t steps, std::uint32_t width, std::uint32_t height, int wide_w,
                         std::vector<std::pair<std::string, std::uint64_t>> tuning, bool handover = false,
                         check::RunGranularity granularity = check::RunGranularity::Pass) {
  auto r = std::make_unique<Rig>();
  r->granularity = granularity;
  const bool per_pass = granularity == check::RunGranularity::Pass;
  if (!per_pass) tuning.push_back({"timed", 1});  // a bracket around the node (`timed`), the resolve's alone
  r->f = std::make_unique<FrameSetup>(dev, reg, d, resources, true, Answer::Keep, steps, width, height, std::move(tuning),
                                      warmed, wide_w);
  if (!r->f->error.empty()) return r->error = r->f->error, std::move(r);
  InstanceContext& ic = r->f->ic;
  ic.time_each_pass = per_pass;
  ic.empty_bracket = true;
  ic.handover_bracket = handover;
  ic.bracket_only = is_resolve_work;
  ic.count_dispatches = true;
  const auto counts = r->recorded;
  ic.recorded_dispatches = [counts](std::uint32_t u, std::uint32_t p, std::uint64_t n) {
    if (u == 0 && p < counts->size()) (*counts)[p] = std::uint32_t(n);
  };
  r->in = instantiate(ic);
  if (!r->in.instance) return r->error = "not instantiated: " + r->in.error, std::move(r);
  const Instance& inst = r->inst();
  if (inst.units.size() != 1) return r->error = "expected one unit", std::move(r);
  if (handover && inst.units[0].graph.segments.size() != 1)
    return r->error = "keep-awake requires one measured submission per unit", std::move(r);
  const Unit& u = inst.units[0];
  counts->assign(u.passes.size(), 0);
  for (const graph::Work& w : inst.works) {
    if (!is_resolve_work(w)) continue;
    for (std::size_t t = 0; t < w.fragment->passes.size(); ++t) {
      if (!is_resolve_pass(w.fragment->passes[t].name) || t >= w.cuts.size()) continue;
      const PassCut& c = w.cuts[t];
      TemplateCut& tc = r->cuts[w.fragment->passes[t].name];
      tc.tmpl = std::uint32_t(t);
      tc.extent = c.extent;
      tc.most = c.most;
      if (c.estimated) {
        tc.largest_estimate_ps = c.at(std::min(c.most, c.extent));
        tc.largest_single_ps = c.single(std::min(c.most, c.extent));
      }
      r->extent += c.extent;
      r->largest_estimate_ps = std::max(r->largest_estimate_ps, tc.largest_estimate_ps);
      r->largest_single_ps = std::max(r->largest_single_ps, tc.largest_single_ps);
    }
  }
  // Each template's chunks as the unit holds them (its sites), so a lowering that gives an empty list none counts none.
  for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
    const PassSite& s = u.passes[p];
    if (s.kind != PassSite::Kind::Work || !inst.works[s.work].fragment) continue;
    const std::string& name = inst.works[s.work].fragment->passes[s.tmpl].name;
    if (!is_resolve_pass(name) || !is_resolve_work(inst.works[s.work])) continue;
    ++r->cuts[name].chunks;
    ++r->chunks;
  }
  for (const auto& [name, tc] : r->cuts) r->brackets += per_pass && tc.chunks > 0;
  if (!per_pass) r->brackets = 1;
  if (!r->chunks) return r->error = "no resolve chunk", std::move(r);
  return r;
}

/// The commits one measured submission makes: one more than its stamps, the empty pair's and each run bracket's (one
/// run: 4 stamps, 5 commits; the boundary cut's two runs: 6 stamps, 7), and behind N3's filler the hand-over pair before
/// them too (7 and 9), within kCalibrationMaxCommits.
constexpr std::uint32_t commits_of(std::uint32_t brackets, bool awake) { return 1 + 2 + 2 * brackets + (awake ? 2 : 0); }
static_assert(commits_of(2, true) <= check::kCalibrationMaxCommits);

/// One attempt at an execution of the rig's instance: admitted, prepared, recorded, submitted and waited on, then its
/// runs read (an invalid bracket is the execution's error, named by run_times). With
/// `awake` (apple_tile), the one measured segment is submitted behind N3's unbracketed filler on the same queue
/// (KeepAwake::execute, which waits on it), and the unit's hand-over pair is read apart from its runs.
/// `committed`, where given: on Metal, the commits the measured submission made as the device reports them after it
/// completed (testkit::commitTimes on its own serial, the filler's apart); unset elsewhere. `waits` gains the rounds the
/// filler waited for room.
check::RunExecution attempt(gpu::Device& dev, Rig& r, const std::string& name, const check::KeepAwake* awake,
                            std::optional<std::size_t>* committed, std::uint64_t& waits) {
  check::RunExecution x;
  const Instance& inst = r.inst();
  const Unit& u = inst.units[0];
  std::fill(r.recorded->begin(), r.recorded->end(), 0u);
  auto a = dev.admit(dev.frameBudget(), u.reservation);
  if (!a.frame) return x.error = "not admitted: " + a.what, x;
  std::string e;
  if (!prepare(inst, 0, *a.frame, r.f->ic, &e)) return a.frame->release(), x.error = e, x;
  auto rec = dev.record(a.frame, u.graph, u.bindings, u.labels);
  if (rec->state() != gpu::RecordingState::Recording) return a.frame->release(), x.error = "refused: " + rec->refusal(), x;
  if (!record(inst, 0, *rec, dev, r.f->ic, &e)) return a.frame->release(), x.error = e, x;
  gpu::Serial last = 0;
  if (awake) {
    const gpu::SegmentRef seg{rec, 0};
    if (u.graph.segments.size() != 1) x.error = "keep-awake requires one measured submission per unit";
    else if (!(last = awake->execute({&seg, 1}, check::HeldOthers{1, a.frame->reserved()}, e, &waits))) x.error = e;
  } else {
    for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
      const gpu::SegmentRef seg{rec, s};
      last = dev.submit({&seg, 1});
      if (!last) x.error = "submit refused: " + rec->refusal();
    }
    try {
      const gpu::Completion done = dev.wait(last);
      if (done.outcome != gpu::Outcome::Completed) x.error = "not completed: " + done.what;
    } catch (const std::exception& ex) {
      x.error = std::string("not completed: ") + ex.what();
    }
  }
  if (x.error.empty())
    x.units.push_back(check::run_times(dev, inst, 0, *rec, name, r.granularity, r.recorded.get()));
  if (x.error.empty()) x.error = x.units[0].error;
  if (committed && x.error.empty() && tk::executor() == "metal") *committed = tk::commitTimes(dev, last).size();
  a.frame->release();
  return x;
}

/// One execution, taken whole and never again (N3's take.h): a failed one is the execution's error by name, and so is
/// one whose filler waited for room, on a device that runs without validation (harness.h, timed_waits).
check::RunExecution execute(gpu::Device& dev, Rig& r, const std::string& name, const check::KeepAwake* awake = nullptr,
                            std::optional<std::size_t>* committed = nullptr) {
  check::Taken<check::RunExecution> t = check::take<check::RunExecution>(name, [&](std::uint64_t& waits) {
    std::uint64_t waited = 0;
    check::RunExecution x = attempt(dev, r, name, awake, committed, waited);
    waits = check::timed_waits(dev, waited);
    if (!x.error.empty()) return check::Measured<check::RunExecution>::failed(x.error);
    return check::Measured<check::RunExecution>::ok(std::move(x));
  });
  if (t.value) return std::move(*t.value);
  check::RunExecution failed;
  failed.error = t.error;
  return failed;
}

/// The one run of an execution that `select` takes (never the empty pair); null where there is not exactly one.
const check::RunTime* the_run(const check::RunExecution& x, const std::function<bool(const check::RunTime&)>& select) {
  const check::RunTime* out = nullptr;
  for (const check::RunTimes& u : x.units)
    for (const check::RunTime& r : u.runs)
      if (!r.empty && select(r)) {
        if (out) return nullptr;
        out = &r;
      }
  return out;
}
/// Any run but the empty pair: a node bracket, or the only run.
bool any_run(const check::RunTime& r) { return !r.empty; }
/// A row's run in a sitting's rig: its template's bracket (RunTime::pass is the template's index in its fragment).
std::function<bool(const check::RunTime&)> row_run(const Rig& r, Row row) {
  const TemplateCut* c = r.cut(row);
  const std::uint32_t t = c ? c->tmpl : check::RunTime::kNone;
  return [t](const check::RunTime& x) { return !x.empty && x.pass == t; };
}

std::string joined(const std::vector<std::uint64_t>& v) {
  std::string s;
  for (std::uint64_t x : v) s += (s.empty() ? "" : ", ") + std::to_string(x);
  return s;
}
std::string joined32(const std::vector<std::uint32_t>& v) { return joined(std::vector<std::uint64_t>(v.begin(), v.end())); }
std::string opt(const std::optional<std::uint64_t>& v) { return v ? std::to_string(*v) : "null"; }
std::vector<std::uint64_t> column_values(const std::vector<std::pair<std::string, std::uint64_t>>& c) {
  std::vector<std::uint64_t> out;
  for (const auto& [_, v] : c) out.push_back(v);
  return out;
}

std::string run_id() {
  const char* v = std::getenv("PLD_OVERLAY2D_RUN_ID");
  return v && *v ? v : "local";
}

/// A row's artifact: the sitting's path (PLD_OVERLAY2D_SWEEP_ARTIFACT, else $PALLADION_GPU_ARTIFACTS/n4-2d-sweep-points.txt)
/// with the row's name before its extension (n4-2d-sweep-points-simple.txt, -complex.txt).
std::string row_artifact(const std::string& base, Row row) {
  const std::size_t slash = base.rfind('/'), dot = base.rfind('.');
  const bool ext = dot != std::string::npos && (slash == std::string::npos || dot > slash);
  return (ext ? base.substr(0, dot) : base) + "-" + row_name(row) + (ext ? base.substr(dot) : "");
}
constexpr std::size_t row_index(Row r) { return r == Row::Complex ? 1 : 0; }  // kListRows' order

/// The sitting, of the boundary cut (ResolveForm::Boundary): every point validated twice, or `timed` over its passes with
/// a fit a row. Each plan point gives one point a list it holds groups of (sitting_points: a mixed frame two, both
/// read from one rig whose templates are bracketed apart, a list's run its point, the list's name in its shape). On
/// apple_tile every measured execution goes behind N3's keep-awake filler with the hand-over pair (keep_awake.h), the
/// hand-over read apart and never fitted; before the first pass N3's preflight judges 50 executions of the tight point
/// depth.solid.n1.w64.g64 K1 (its simple run), and a failed verdict ends the sitting with both artifacts marked
/// refused (`preflight`).
void sweep(bool timed) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const auto reg = harness_registry(sweep_costs());
  std::string error;
  const auto warmed = graph::Pipelines::warm(*reg, *d, nullptr, &error);
  ASSERT_TRUE(warmed) << error;
  const std::uint32_t passes = timed ? env_count("PLD_OVERLAY2D_SWEEP_PASSES", 2) : 1;
  const char* cls = class_name(d->deviceClass());
  const auto start = Clock::now();
  const gpu::ValidationState validation = d->validationState();
  const bool diagnostic = d->deviceClass() != gpu::DeviceClass::AppleTile || tk::executor() != "metal";
  if (timed) ASSERT_FALSE(validation.on()) << "the timed sweep runs unvalidated (PALLADION_GPU_NO_VALIDATION): "
                                           << validation.detail;
  const std::vector<CalPoint> plan = calibration_plan();
  const std::vector<SitPoint> sits = sitting_points(plan, ResolveForm::Boundary, &error);
  ASSERT_EQ(error, "") << "the sitting's points";
  ASSERT_FALSE(sits.empty());
  // N3's queue form on apple_tile (trace-apple too: its structure, nothing measured): the filler ahead of each measured
  // submission on the same queue, the hand-over pair before the empty pair.
  std::optional<check::KeepAwake> keep_awake;
  if (d->deviceClass() == gpu::DeviceClass::AppleTile) keep_awake.emplace(*d);
  const check::KeepAwake* awake = keep_awake ? &*keep_awake : nullptr;
  // Per row (kListRows' order): its K = 1 points recording one dispatch (the single check's reading), and those of a
  // frame holding both lists.
  std::uint64_t one_dispatch_k1[2] = {}, mixed_k1[2] = {}, max_commits = 0;
  // The commits Metal reported for each completed measured submission (testkit::commitTimes): their least and most, and
  // how many submissions reported (none off Metal).
  std::uint64_t device_commits_min = ~0ull, device_commits_max = 0, device_reports = 0;
  std::vector<std::uint64_t> handovers;
  // One execution as measure_point calls it: exactly one measured submission of the commits its brackets make
  // (commits_of), its hand-over pair measured.
  const auto run_once = [&](Rig& rr, const std::string& name) {
    std::optional<std::size_t> committed;
    check::RunExecution x = execute(*d, rr, name, awake, &committed);
    if (!x.error.empty() || x.units.size() != 1) return x;
    const check::RunTimes& t = x.units[0];
    for (std::uint32_t c : t.commits) max_commits = std::max<std::uint64_t>(max_commits, c);
    if (committed) {
      max_commits = std::max<std::uint64_t>(max_commits, *committed);
      device_commits_min = std::min<std::uint64_t>(device_commits_min, *committed);
      device_commits_max = std::max<std::uint64_t>(device_commits_max, *committed);
      ++device_reports;
    }
    const std::uint32_t want = commits_of(rr.brackets, awake != nullptr);
    // The plan's topology (segment_commits, every executor, trace included) and, on Metal, what the completed
    // submission committed.
    if (t.commits != std::vector<std::uint32_t>{want} || (awake && rr.inst().units[0].empty_bracket != 2))
      x.error = name + ": expected one measured submission of " + std::to_string(want) + " commits" +
                (awake ? " (the hand-over, empty and run pairs)" : "") + ", got [" + joined32(t.commits) + "]";
    else if (committed && *committed != want)
      x.error = name + ": Metal reports " + std::to_string(*committed) + " commits for the measured submission, not " +
                std::to_string(want);
    else if (awake && t.handover_ns) handovers.push_back(*t.handover_ns);
    else if (awake) x.error = name + ": the device reports no timestamps: no hand-over measured";
    return x;
  };
  // The 6 ms cap, decided in the first pass and kept in every later one, so every pass holds the same points: a tiled
  // shape from the K whose mean chunk passed it (its larger K too; its smaller ones stay), any other point alone.
  std::map<std::string, std::uint32_t> capped_from;  // tiled shape (a row's) -> its least capped K
  std::set<std::string> capped;                      // other points, by key
  std::vector<check::SweepPoint> points[2];           // per row
  // The sitting's artifacts (graph/check/calibrate_io.h), one a row: every point handed to its row's fit, written as it
  // is measured (flushed), under the specs the fit and pld-overlay2d-refit share (overlay_calibration_specs), so a fit
  // refused or wrong here costs a CPU refit, never a second sitting. What the sitting says beside its points (the
  // warm-up, the preflight, the hand-over, the largest single dispatch, the comparison arms) goes into both as notes,
  // never fitted.
  const std::string run = run_id();
  std::vector<check::NamedSpec> specs[2];
  for (Row r : kListRows) specs[row_index(r)] = overlay_calibration_specs(run, d->deviceClass(), ResolveForm::Boundary, r);
  check::CalibrationArtifactWriter artifact[2];
  std::string artifact_path[2];
  bool ended = false;
  const auto note = [&](const std::string& line) {
    std::printf("%s\n", line.c_str());
    std::fflush(stdout);
    for (std::size_t a = 0; a < 2; ++a) {
      std::string e;
      if ((artifact[a].is_open() && !artifact[a].failed() && !artifact[a].note(line, &e)) ||
          (ended && !check::append_calibration_note(artifact_path[a], line, &e)))
        ADD_FAILURE() << "the artifact " << artifact_path[a] << ": " << e;
    }
  };
  if (timed) {
    const char* a = std::getenv("PLD_OVERLAY2D_SWEEP_ARTIFACT");
    const char* dir = std::getenv("PALLADION_GPU_ARTIFACTS");
    const std::string base = a && *a ? a : dir && *dir ? std::string(dir) + "/n4-2d-sweep-points.txt" : "";
    ASSERT_FALSE(base.empty()) << "the timed sitting writes its artifacts: set PLD_OVERLAY2D_SWEEP_ARTIFACT";
    for (Row r : kListRows) {
      const std::size_t ri = row_index(r);
      artifact_path[ri] = row_artifact(base, r);
      std::string e;
      ASSERT_TRUE(artifact[ri].open(artifact_path[ri], specs[ri], publishable_candidates(specs[ri]), &e))
          << artifact_path[ri] << ": " << e;
      std::printf("{\"calibrate\": \"artifact\", \"row\": \"%s\", \"path\": \"%s\", \"run_id\": \"%s\"}\n", row_name(r),
                  artifact_path[ri].c_str(), run.c_str());
    }
  }
  // Each plan point's frame (its strips, uploads' sources and lowering, and its instance) is set up once and serves
  // every execution of every pass and both its rows: the brackets time GPU work only, so no measured figure moves, and
  // the per-execution consistency measure_point checks holds by construction.
  std::vector<std::unique_ptr<Rig>> rigs(plan.size());
  double setup_s = 0, executions_s = 0;
  const auto set_up = [&](std::size_t i) {  // plan point i's rig, once; its setup's milliseconds (0 when already set up)
    if (rigs[i]) return 0.0;
    const CalPoint& pt = plan[i];
    const auto t0 = Clock::now();
    rigs[i] = rig(*d, reg, warmed, point_frame(pt), kNoResources, 1, pt.width, pt.height, pt.wide_w,
                  {{"dispatch_ns", pt.chunk_groups * kSweepUnitPs / 1000}}, awake != nullptr);
    const double ms = since(t0) * 1000;
    setup_s += ms / 1000;
    return ms;
  };
  const auto index_of = [&](const std::string& shape, std::uint32_t k) {  // a sitting point by its (row's) shape and K
    for (std::size_t j = 0; j < sits.size(); ++j)
      if (sits[j].shape == shape && sits[j].cpu.chunks == k) return j;
    return sits.size();
  };
  // The report-only submission pair (N3's KeepAwake::submission_arm): two tiny bracketed segments queued separately and
  // together behind the filler. Never fitted.
  const auto pairs = [&] {
    if (!awake) return;
    for (bool separate : {true, false}) {
      const check::Taken<check::SubmissionArm> taken =
          check::take<check::SubmissionArm>("the submission pair", [&](std::uint64_t& waits) {
            std::string e;
            const check::SubmissionArm arm = awake->submission_arm(separate, e);
            waits = check::timed_waits(*d, arm.waits);
            if (!e.empty()) return check::Measured<check::SubmissionArm>::failed(e);
            return check::Measured<check::SubmissionArm>::ok(arm);
          });
      EXPECT_EQ(taken.error, "") << "the submission pair";
      if (!taken.value) return;
      const check::SubmissionArm& arm = *taken.value;
      char line[512];
      std::snprintf(line, sizeof line, "{\"calibrate\": \"submission_pair\", \"segments\": 2, \"submissions\": %u, "
                    "\"wall_including_filler_ns\": %llu, \"handover_sum_ns\": %llu, \"empty_sum_ns\": %llu, "
                    "\"work_sum_ns\": %llu, \"fitted\": false}",
                    arm.submissions, (unsigned long long)arm.wall_ns, (unsigned long long)arm.sums.handover_ns,
                    (unsigned long long)arm.sums.empty_ns, (unsigned long long)arm.sums.work_ns);
      note(line);
    }
  };
  // The warm-up (calibrate_plan.h's warm_up): the heaviest point (most groups, then most chunks), measured a round at a
  // time until two successive medians agree, before any measured point; each round said, an unsettled end by name.
  double warm_up_s = 0;
  std::size_t warm_rounds = 0;
  bool warm_settled = false;
  if (timed) {
    std::size_t h = 0;
    for (std::size_t j = 1; j < sits.size(); ++j)
      if (std::tie(sits[j].cpu.extent, sits[j].cpu.chunks) > std::tie(sits[h].cpu.extent, sits[h].cpu.chunks)) h = j;
    const SitPoint& hs = sits[h];
    const auto t_warm = Clock::now();
    set_up(hs.plan);
    ASSERT_EQ(rigs[hs.plan]->error, "") << hs.shape << ": the warm-up's rig";
    Rig& wr = *rigs[hs.plan];
    const std::string wname = hs.shape + " warm-up";
    const std::function<check::RunExecution()> once = [&]() { return run_once(wr, wname); };
    const WarmUp w = warm_up(
        [&]() -> std::optional<double> {
          const check::SweepPoint p = check::measure_point(
              *d, once, hs.cpu.extent, hs.cpu.chunks, 0,
              check::PointShape{hs.shape, false, check::RunGranularity::Pass, row_run(wr, hs.row)});
          if (!p.median_ps) {
            std::printf("%s: no median: %s\n", wname.c_str(), p.refusal.c_str());
            return std::nullopt;
          }
          return double(*p.median_ps);
        },
        [&](std::uint32_t r, const WarmUp& s) {
          const std::optional<double>& m = s.medians_ps.back();
          char line[512];
          std::snprintf(line, sizeof line, "{\"calibrate\": \"warm_up\", \"round\": %u, \"shape\": \"%s\", \"k\": %u, "
                        "\"groups\": %llu, \"median_ps\": %s, \"settled\": %s, \"seconds\": %.2f}",
                        r, hs.shape.c_str(), hs.cpu.chunks, (unsigned long long)hs.cpu.extent,
                        m ? std::to_string((unsigned long long)*m).c_str() : "null", s.settled ? "true" : "false",
                        since(t_warm));
          note(line);
        });
    warm_up_s = since(t_warm);
    warm_rounds = w.medians_ps.size();
    warm_settled = w.settled;
    if (!w.settled)
      note("{\"calibrate\": \"warm_up_unsettled\", \"rounds\": " + std::to_string(warm_rounds) +
           ", \"why\": \"the warm-up's last two medians did not agree within " +
           std::to_string(int(kWarmUpAgreement * 100)) + "% in " + std::to_string(kWarmUpMaxRounds) +
           " rounds; the sitting goes on, its first points possibly cold\"}");
  }
  const auto report_handovers = [&] {
    if (!awake) return;
    std::vector<std::uint64_t> h = handovers;
    std::sort(h.begin(), h.end());
    if (h.empty()) {
      note("{\"calibrate\": \"hand_over\", \"samples\": 0, \"fitted\": false}");
      return;
    }
    const std::size_t n = h.size();
    char line[256];
    std::snprintf(line, sizeof line, "{\"calibrate\": \"hand_over\", \"samples\": %zu, \"median_ns\": %.1f, \"min_ns\": %llu, "
                  "\"max_ns\": %llu, \"fitted\": false}",
                  n, (double(h[(n - 1) / 2]) + double(h[n / 2])) / 2, (unsigned long long)h.front(), (unsigned long long)h.back());
    note(line);
  };
  // The preflight's empty-bracket spread (max less min of its empty brackets): the bracket line's tolerance between the
  // two rows' B.
  std::optional<std::uint64_t> preflight_empty_spread;
  // The between-pass band's width (calibrate_fit.h preflight_band_ns: the preflight's measured work spread, N3's rule):
  // 0, the relative bar alone, where no preflight ran.
  std::uint64_t preflight_band = 0;
  // N3's preflight (keep_awake.h's judge_preflight), timed on apple_tile alone: the filler's own wall time, then 50
  // executions of the tight point, each its hand-over, empty and work brackets; a verdict other than pass ends the
  // sitting, both artifacts closed with the refusal (no refit fits them), nothing more measured.
  if (timed && awake) {
    std::vector<std::uint64_t> costs;
    std::string e;
    for (std::size_t i = 0; i < check::kTimingRepeats && e.empty(); ++i) {
      const check::Taken<std::uint64_t> w = check::take<std::uint64_t>("the filler alone", [&](std::uint64_t& waits) {
        std::string why;
        const std::uint64_t ns = awake->filler_wall_ns(why, &waits);
        if (!why.empty()) return check::Measured<std::uint64_t>::failed(why);
        if (!ns) return check::Measured<std::uint64_t>::failed("no wall time");
        return check::Measured<std::uint64_t>::ok(ns);
      });
      if (w.value) costs.push_back(*w.value);
      e = w.error;
    }
    ASSERT_EQ(e, "") << "the filler alone";
    std::sort(costs.begin(), costs.end());
    const std::uint64_t cost = costs[costs.size() / 2];
    note("{\"calibrate\": \"preflight_filler\", \"rounds\": " + std::to_string(awake->rounds()) + ", \"wall_median_ns\": " +
         std::to_string(cost) + ", \"wall_samples_ns\": [" + joined(costs) + "], \"finding\": \"" +
         (cost < 3'000'000 || cost > 4'000'000 ? "filler-outside-3-4-ms" : "none") + "\"}");
    const std::string tight = row_shape("depth.solid.n1.w64.g64", Row::Simple);
    const std::size_t at = index_of(tight, 1);
    ASSERT_LT(at, sits.size()) << "the preflight's point " << tight << " K1 is not in the sitting";
    set_up(sits[at].plan);
    Rig& pr = *rigs[sits[at].plan];
    ASSERT_EQ(pr.error, "") << tight << ": the preflight's rig";
    std::vector<check::AwakeSample> samples;
    std::uint64_t preflight_min = 0, preflight_max = 0;
    std::string why;
    for (std::size_t i = 0; i < check::kPreflightExecutions; ++i) {
      const check::RunExecution x = run_once(pr, tight + " preflight");
      if (!x.error.empty() || x.units.size() != 1) {
        why = x.error.empty() ? "expected one unit" : x.error;
        break;
      }
      const check::RunTimes& t = x.units[0];
      const check::RunTime* work = the_run(x, row_run(pr, Row::Simple));
      if (t.runs.empty() || !t.runs[0].empty || !work) {
        why = "missing the empty or the simple list's bracket";
        break;
      }
      const auto& h = t.handover_ns;
      const auto& empty = t.runs[0].measured_ns;
      const auto& run_ns = work->measured_ns;
      note("{\"calibrate\": \"preflight_sample\", \"sample\": " + std::to_string(i) + ", \"handover_ns\": " + opt(h) +
           ", \"empty_ns\": " + opt(empty) + ", \"work_ns\": " + opt(run_ns) + "}");
      if (h && empty && run_ns) samples.push_back({*h, *empty, *run_ns});
      if (empty) {
        const std::uint64_t lo = preflight_empty_spread ? preflight_min : *empty;
        preflight_min = std::min(lo, *empty), preflight_max = std::max(preflight_max, *empty);
        preflight_empty_spread = preflight_max - preflight_min;
      }
    }
    const check::Preflight v = check::judge_preflight(samples);
    preflight_band = preflight_band_ns(samples);
    char line[512];
    std::snprintf(line, sizeof line, "{\"calibrate\": \"preflight\", \"verdict\": \"%s\", \"shape\": \"%s\", \"k\": 1, "
                  "\"answered\": %zu, \"of\": %zu, \"floor_ns\": %llu, \"within_20us\": %zu, \"required\": \"95%%\", "
                  "\"empty_median_ns\": %.1f, \"required_lt_ns\": 10000}",
                  v.verdict.c_str(), tight.c_str(), samples.size(), check::kPreflightExecutions,
                  (unsigned long long)v.floor_ns, v.within, v.empty_median_ns);
    note(line);
    if (!why.empty() || v.verdict != "pass") {
      report_handovers();
      for (std::size_t a = 0; a < 2; ++a) {
        std::string ce;
        EXPECT_TRUE(artifact[a].close(&ce, check::ArtifactRefusal{"after", "preflight", why.empty() ? v.verdict : why}))
            << "the artifact " << artifact_path[a] << ": " << ce;
      }
      ADD_FAILURE() << "the sitting is refused after its preflight: " << (why.empty() ? v.verdict : why)
                    << "; nothing is measured or fitted";
      return;
    }
  }
  // The largest measured single dispatch (a K = 1 point: one chunk, one dispatch), for the coordinator's read.
  std::string largest_name;
  std::uint64_t largest_median_ps = 0, largest_max_ns = 0;
  for (std::uint32_t pass = 0; pass < passes; ++pass)
    for (std::size_t j = 0; j < sits.size(); ++j) {
      const SitPoint& sp = sits[j];
      const std::size_t ri = row_index(sp.row);
      const CalPoint& pt = plan[sp.plan];
      const CpuPoint& want = sp.cpu;
      const bool last_of_frame = j + 1 == sits.size() || sits[j + 1].plan != sp.plan;
      const std::string key = sp.shape + " " + pt.kind + " K" + std::to_string(want.chunks) + " g" +
                              std::to_string(pt.chunk_groups);
      if (pt.k ? capped_from.count(sp.shape) && pt.k >= capped_from.at(sp.shape) : capped.count(key) > 0) continue;
      const std::string name = key + " pass " + std::to_string(pass);
      const double setup_ms = set_up(sp.plan);
      const std::unique_ptr<Rig>& r = rigs[sp.plan];
      ASSERT_EQ(r->error, "") << name;
      const TemplateCut* tc = r->cut(sp.row);
      ASSERT_TRUE(tc) << name << ": no " << row_pass(sp.row) << " template in the instance";
      ASSERT_EQ(tc->extent, want.extent) << name << ": the template's groups";
      ASSERT_EQ(tc->chunks, want.chunks) << name << ": the template's chunks";
      if (pt.k) ASSERT_EQ(want.chunks, pt.k) << name;
      const bool both_lists = want.work.simple.groups && want.work.complex.groups;
      if (!timed) {
        // Twice, so the recorded counts are seen equal across executions; each against the CPU's.
        std::vector<std::uint32_t> first;
        for (int e = 0; e < 2; ++e) {
          const check::RunExecution x = run_once(*r, name);
          ASSERT_EQ(x.error, "") << name;
          ASSERT_EQ(x.units.size(), 1u) << name;
          ASSERT_EQ(x.units[0].error, "") << name;
          const check::RunTime* run = the_run(x, row_run(*r, sp.row));
          ASSERT_TRUE(run) << name << ": not one run of " << row_pass(sp.row) << " beside the empty pair";
          EXPECT_EQ(run->chunks, want.chunks) << name;
          EXPECT_EQ(run->units, want.extent) << name;
          ASSERT_TRUE(run->recorded) << name << ": a chunk's dispatches not counted";
          EXPECT_EQ(run->declared_dispatches, 1u) << name;
          EXPECT_EQ(run->chunk_dispatches, want.chunk_dispatches) << name << ": recorded against the CPU's";
          for (std::uint32_t n : run->chunk_dispatches) EXPECT_EQ(n, run->declared_dispatches) << name << ": recorded != declared";
          EXPECT_EQ(column_values(run->columns), want.run) << name << ": run-sum columns against the CPU's";
          if (e == 0) first = run->chunk_dispatches;
          else EXPECT_EQ(run->chunk_dispatches, first) << name << ": recorded counts differ across executions";
        }
        if (want.chunks == 1) {
          one_dispatch_k1[ri] += want.chunk_dispatches[0] == 1;
          mixed_k1[ri] += both_lists;
        }
        if (last_of_frame) rigs[sp.plan].reset();  // validated: one pass, nothing to reuse
        continue;
      }
      Rig& rr = *r;
      const std::function<check::RunExecution()> once = [&]() { return run_once(rr, name); };
      const auto t_exec = Clock::now();
      check::SweepPoint p = check::measure_point(
          *d, once, want.extent, want.chunks, pass,
          check::PointShape{sp.shape, pt.growing, check::RunGranularity::Pass, row_run(rr, sp.row)});
      const double executions_ms = since(t_exec) * 1000;
      executions_s += executions_ms / 1000;
      EXPECT_EQ(p.refusal, "") << name << ": a point not measured";
      EXPECT_EQ(column_values(p.columns), want.run) << name << ": run-sum columns against the CPU's";
      EXPECT_EQ(p.chunk_dispatches, want.chunk_dispatches) << name;
      if (want.chunks == 1 && !p.chunk_dispatches.empty())
        one_dispatch_k1[ri] += p.chunk_dispatches[0] == 1, mixed_k1[ri] += both_lists;
      if (want.chunks == 1 && p.median_ps && *p.median_ps > largest_median_ps) {
        largest_median_ps = *p.median_ps;
        largest_name = name;
        largest_max_ns = p.samples_ns.empty() ? 0 : *std::max_element(p.samples_ns.begin(), p.samples_ns.end());
      }
      // The cap: a chunk measured above 6 ms (less the empty bracket) drops its shape or point from every pass.
      const std::uint64_t net = p.median_ps && p.empty_median_ps && *p.median_ps > *p.empty_median_ps
                                    ? *p.median_ps - *p.empty_median_ps : p.median_ps.value_or(0);
      // Tiled and split frames repeat one content a chunk: their mean chunk is each chunk's.
      const bool uniform = pt.k || pt.kind == "split";
      const std::uint64_t chunk_ps = uniform ? net / std::max<std::uint32_t>(want.chunks, 1) : net;
      const ListWork& lw = row_complex(sp.row) ? want.work.complex : want.work.simple;
      std::printf("{\"calibrate\": \"point\", \"pass\": %u, \"class\": \"%s\", \"executor\": \"%s\", \"validation\": \"%s\", "
                  "\"diagnostic\": %s, \"eligible\": %s, \"device\": \"%s\", \"row\": \"%s\", \"shape\": \"%s\", "
                  "\"kind\": \"%s\", \"pattern\": \"%s\", \"n\": %u, \"n2\": %u, \"width\": %d, \"size\": \"%ux%u\", "
                  "\"chunk_groups\": %llu, \"growing\": %s, \"extent\": %llu, \"chunks\": %u, \"declared_dispatches\": %u, "
                  "\"chunk_dispatches\": [%s], \"list_depth\": [%llu, %llu], \"columns\": {",
                  pass, cls, tk::executor().c_str(), validation.on() ? "on" : "off", diagnostic ? "true" : "false",
                  p.eligible ? "true" : "false", p.device.c_str(), row_name(sp.row), sp.shape.c_str(), pt.kind.c_str(),
                  pt.pattern.c_str(), pt.n, pt.n2, pt.wide_w, pt.width, pt.height,
                  (unsigned long long)pt.chunk_groups, pt.growing ? "true" : "false", (unsigned long long)p.extent,
                  p.chunks, p.declared_dispatches, joined32(p.chunk_dispatches).c_str(),
                  (unsigned long long)lw.worst_tile_commands, (unsigned long long)lw.worst_thread_data_words);
      for (std::size_t c = 0; c < p.columns.size(); ++c)
        std::printf("%s\"%s\": %llu", c ? ", " : "", p.columns[c].first.c_str(), (unsigned long long)p.columns[c].second);
      std::printf("}, \"chunk_columns\": [");
      for (std::size_t c = 0; c < p.chunk_columns.size(); ++c) std::printf("%s[%s]", c ? ", " : "", joined(p.chunk_columns[c]).c_str());
      std::printf("], \"brackets\": %u, \"empty_brackets\": %zu, \"estimate_ps\": %llu, \"median_ps\": %s, \"empty_median_ps\": %s, "
                  "\"chunk_ps\": %llu, \"samples_ns\": [%s], \"empty_samples_ns\": [%s], \"commits\": %u, \"refusal\": \"%s\", "
                  "\"setup_ms\": %.1f, \"executions_ms\": %.1f}\n",
                  p.brackets, p.empty_samples_ns.size(), (unsigned long long)p.estimate_ps, opt(p.median_ps).c_str(), opt(p.empty_median_ps).c_str(),
                  (unsigned long long)chunk_ps, joined(p.samples_ns).c_str(), joined(p.empty_samples_ns).c_str(),
                  commits_of(rr.brackets, awake != nullptr), p.refusal.c_str(), setup_ms, executions_ms);
      std::fflush(stdout);
      if (chunk_ps > kChunkCapPs) {
        EXPECT_EQ(pass, 0u) << name << ": over the cap in a later pass than the first, which kept it";
        if (pt.k) capped_from[sp.shape] = pt.k;
        else capped.insert(key);
        std::printf("{\"calibrate\": \"over_cap\", \"pass\": %u, \"shape\": \"%s\", \"k\": %u, \"chunk_ps\": %llu}\n",
                    pass, (pt.k ? sp.shape : key).c_str(), pt.k, (unsigned long long)chunk_ps);
        continue;
      }
      if (artifact[ri].is_open()) {
        std::string e;
        EXPECT_TRUE(artifact[ri].add(p, &e)) << name << ": the artifact: " << e;
      }
      points[ri].push_back(std::move(p));
    }
  // The seal: no GPU work between the last sweep point and the artifacts' end lines; everything after appends.
  if (artifact[0].is_open() || artifact[1].is_open()) {
    for (Row row : kListRows) {
      const std::size_t ri = row_index(row);
      std::string e;
      EXPECT_TRUE(artifact[ri].close(&e)) << "the artifact " << artifact_path[ri] << ": " << e;
      // It holds its row's judged points alone, as measured, in order: none of the warm-up's or the preflight's.
      const std::optional<check::CalibrationArtifact> back = check::read_calibration_artifact(artifact_path[ri], &e);
      ASSERT_TRUE(back) << artifact_path[ri] << ": " << e;
      ASSERT_EQ(back->points.size(), points[ri].size()) << artifact_path[ri] << " holds a point that is not a judged one";
      for (std::size_t j = 0; j < points[ri].size(); ++j)
        EXPECT_TRUE(back->points[j].shape == points[ri][j].shape && back->points[j].pass == points[ri][j].pass &&
                    back->points[j].chunks == points[ri][j].chunks &&
                    back->points[j].samples_ns == points[ri][j].samples_ns)
            << artifact_path[ri] << " point " << j << " (" << back->points[j].shape << ") is not judged point " << j;
      std::printf("{\"calibrate\": \"artifact_points\", \"row\": \"%s\", \"points\": %zu, \"judged\": %zu, "
                  "\"warm_up_rounds\": %zu}\n",
                  row_name(row), back->points.size(), points[ri].size(), warm_rounds);
    }
    ended = true;
  }
  for (Row row : kListRows) {
    ASSERT_GT(one_dispatch_k1[row_index(row)], 0u)
        << row_name(row) << ": no K = 1 run recording one dispatch: the single check has nothing to read";
    ASSERT_GT(mixed_k1[row_index(row)], 0u) << row_name(row) << ": no K = 1 point of a frame holding both lists";
  }
  if (timed) {
    report_handovers();
    char line[512];
    std::snprintf(line, sizeof line, "{\"calibrate\": \"largest_single_dispatch\", \"point\": \"%s\", \"median_ns\": %.3f, "
                  "\"max_ns\": %llu, \"judged\": false}",
                  largest_name.c_str(), double(largest_median_ps) / 1000, (unsigned long long)largest_max_ns);
    note(line);
    // The comparison pair (the coordinator's condition, report only, never fitted): the fused form, the separate form's
    // straddling dispatches (ResolveForm::Separate, today's, kept as the pair's third arm) and the boundary cut, each
    // its own rig of the same frame and stand-in cut with the whole node bracketed once (the `timed` tuning:
    // RunGranularity::Node, so the boundary cut's two passes are one run, as the other forms' one), on five frames: a
    // simple-only one, a complex-only one, a mixed one whole and the fused grid's row boundary either side. Interleaved
    // round by round, each round one measured point of each arm (1 + 7 executions behind the filler).
    {
      struct Arm {
        ResolveForm form;
        decltype(reg) registry;
        decltype(warmed) pipes;
      };
      std::vector<Arm> arms;
      for (ResolveForm f : {ResolveForm::Fused, ResolveForm::Separate, ResolveForm::Boundary}) {
        if (f == ResolveForm::Boundary) {
          arms.push_back({f, reg, warmed});
          continue;
        }
        const auto areg = harness_registry(sweep_costs(f));
        std::string we;
        const auto awarmed = graph::Pipelines::warm(*areg, *d, nullptr, &we);
        ASSERT_TRUE(awarmed) << form_name(f) << ": " << we;
        arms.push_back({f, areg, awarmed});
      }
      constexpr std::uint32_t kRounds = 3;
      // Each measured round must be what the pair claims: its chunks and each chunk's recorded dispatches as the CPU
      // expects them under that form (cpu_point: the boundary cut's simple chunks, then its complex ones), and a
      // row-boundary frame one chunk over both lists: 1 dispatch fused, 2 separate, one a list cut.
      const auto run_pair = [&](const CalPoint& pt, bool row_boundary) {
        const CpuPoint fused = cpu_point(pt), separate = cpu_point(pt, ResolveForm::Separate),
                       simple = cpu_point(pt, ResolveForm::Boundary, Row::Simple),
                       complex = cpu_point(pt, ResolveForm::Boundary, Row::Complex);
        for (const CpuPoint* c : {&fused, &separate, &simple, &complex}) ASSERT_EQ(c->error, "") << pt.shape;
        CpuPoint boundary;
        boundary.extent = fused.extent;
        boundary.chunks = simple.chunks + complex.chunks;
        boundary.chunk_dispatches = simple.chunk_dispatches;
        boundary.chunk_dispatches.insert(boundary.chunk_dispatches.end(), complex.chunk_dispatches.begin(),
                                         complex.chunk_dispatches.end());
        const char* lists = fused.work.simple.groups && fused.work.complex.groups ? "straddling"
                            : fused.work.complex.groups                           ? "complex-only"
                                                                                  : "simple-only";
        if (row_boundary) {
          EXPECT_STREQ(lists, "straddling") << pt.shape;
          EXPECT_EQ(fused.chunk_dispatches, std::vector<std::uint32_t>{1}) << pt.shape;
          EXPECT_EQ(separate.chunk_dispatches, std::vector<std::uint32_t>{2}) << pt.shape;
          EXPECT_EQ(boundary.chunk_dispatches, (std::vector<std::uint32_t>{1, 1})) << pt.shape;
        }
        // A frame of one list: the boundary cut's empty list has no chunk, so its arm brackets the node like the others.
        std::vector<std::unique_ptr<Rig>> arm_rigs;
        for (const Arm& a : arms) {
          arm_rigs.push_back(rig(*d, a.registry, a.pipes, point_frame(pt), kNoResources, 1, pt.width, pt.height,
                                 pt.wide_w, {{"dispatch_ns", pt.chunk_groups * kSweepUnitPs / 1000}}, awake != nullptr,
                                 check::RunGranularity::Node));
          ASSERT_EQ(arm_rigs.back()->error, "") << pt.shape << " (" << form_name(a.form) << ")";
        }
        std::vector<double> medians[3];
        for (std::uint32_t round = 0; round < kRounds; ++round)
          for (std::size_t f = 0; f < arms.size(); ++f) {
            const CpuPoint& want = f == 0 ? fused : f == 1 ? separate : boundary;
            Rig& rr = *arm_rigs[f];
            const std::string name = pt.shape + " " + form_name(arms[f].form) + " round " + std::to_string(round);
            const std::function<check::RunExecution()> once = [&]() { return run_once(rr, name); };
            const check::SweepPoint p = check::measure_point(
                *d, once, want.extent, want.chunks, 0,
                check::PointShape{pt.shape, false, check::RunGranularity::Node, any_run});
            EXPECT_EQ(p.refusal, "") << name;
            EXPECT_EQ(p.chunks, want.chunks) << name;
            EXPECT_EQ(p.chunk_dispatches, want.chunk_dispatches) << name << ": recorded dispatches";
            if (p.median_ps) medians[f].push_back(double(*p.median_ps));
            note("{\"calibrate\": \"form_pair\", \"shape\": \"" + pt.shape + "\", \"lists\": \"" + lists +
                 "\", \"form\": \"" + form_name(arms[f].form) + "\", \"bracket\": \"node\", \"round\": " +
                 std::to_string(round) +
                 ", \"chunks\": " + std::to_string(p.chunks) + ", \"dispatches\": [" + joined32(p.chunk_dispatches) +
                 "], \"median_ps\": " + opt(p.median_ps) + ", \"empty_median_ps\": " + opt(p.empty_median_ps) +
                 ", \"samples_ns\": [" + joined(p.samples_ns) + "], \"fitted\": false}");
          }
        const auto mid = [](std::vector<double> v) {
          std::sort(v.begin(), v.end());
          return v.empty() ? 0.0 : v[v.size() / 2];
        };
        const double mf = mid(medians[0]), ms = mid(medians[1]), mb = mid(medians[2]);
        char line[640];
        std::snprintf(line, sizeof line, "{\"calibrate\": \"form_pair_summary\", \"shape\": \"%s\", \"lists\": \"%s\", "
                      "\"groups\": %llu, \"rounds\": %u, \"fused_median_ns\": %.3f, \"separate_median_ns\": %.3f, "
                      "\"boundary_median_ns\": %.3f, \"fused_over_separate\": %.4f, \"boundary_over_fused\": %.4f, "
                      "\"boundary_over_separate\": %.4f, \"fitted\": false}",
                      pt.shape.c_str(), lists, (unsigned long long)fused.extent, kRounds, mf / 1000, ms / 1000, mb / 1000,
                      ms > 0 ? mf / ms : 0.0, mf > 0 ? mb / mf : 0.0, ms > 0 ? mb / ms : 0.0);
        note(line);
      };
      for (const auto& [kind, shape] : {std::pair<std::string, std::string>{"depth", "depth.solid.n16.w64.g64"},
                                        {"depth", "depth.crossing_full.n16.w64.g64"},
                                        {"mixed-whole", "mixed.mixed.n8.w64.640x360"}}) {
        std::size_t i = 0;
        while (i < plan.size() && !(plan[i].shape == shape && plan[i].kind == kind)) ++i;
        ASSERT_LT(i, plan.size()) << kind << " " << shape << ": not in the plan";
        run_pair(plan[i], false);
      }
      // The fused grid's row boundary (the coordinator's condition): a mixed frame, uncut, of exactly 65,535 groups (one
      // full row) and one just past it (two rows, compact). Pair-only frames, never fitted.
      for (const std::uint32_t height : {3084u, 3088u}) {  // 85 x 771 = 65,535 and 85 x 772 = 65,620 wide tiles
        CalPoint pt;
        pt.kind = "mixed-boundary";
        pt.pattern = "mixed";
        pt.n = 8;
        pt.width = 5440;
        pt.height = height;
        pt.chunk_groups = 1u << 20;
        pt.shape = shape_name("mixed", "mixed", pt.n, pt.wide_w, "5440x" + std::to_string(height));
        const CpuPoint want = cpu_point(pt);
        ASSERT_EQ(want.error, "") << pt.shape;
        const std::uint64_t groups = std::uint64_t(want.work.simple.groups) + want.work.complex.groups;
        EXPECT_EQ(groups, height == 3084u ? 65535u : 65620u) << pt.shape << ": the frame's groups";
        run_pair(pt, true);
      }
    }
    // The sitting's own fits are printed for the read, a row at a time; a row is committed only from
    // pld-overlay2d-refit over the artifacts, and only where they read Calibrated (N3's typed verdicts, calibrate_io.h).
    // Each row's sweep verdict is the sitting's: not measured (a trace or validated device, nothing eligible), the fit's
    // own refusal, or the plan's charge at its tight points against its own template (plan_charge.h: rule 16 (ii)'s
    // bound and exact charge); passed where none, the chain verdict owed (its job is N3's to export), so a measured
    // sitting that passes reads pending (4) here and ChainOwed (6) once check.sh's guard clearance follows its quiet
    // after-read, never Calibrated.
    const bool measured = !diagnostic && !validation.on() && d->facts().timestamps;
    // A recorded GTest failure before the verdict (::testing::Test::HasFailure) refuses it too; a failure after it fails
    // the battery, so check.sh never clears the artifacts (pending). Each fit is printed held to the standing its
    // artifact will read (the sitting's own: chain owed at best), so no Calibrated initializer is ever printed here.
    // The between-pass rules (a) and (b), and the pairing, are the sitting's: judged once over both rows' points by the
    // one function the refit calls (pooled_sitting_verdict), and that verdict given to every fit of both rows; (c) stays
    // each fit's own, on its own points.
    std::vector<check::SweepPoint> both_rows;
    for (Row row : kListRows) both_rows.insert(both_rows.end(), points[row_index(row)].begin(), points[row_index(row)].end());
    std::string not_one_sitting;
    const std::optional<check::SittingVerdict> pooled = pooled_sitting_verdict(both_rows, &not_one_sitting, preflight_band);
    if (pooled) print_sitting_verdict("calibrate", specs[0].front().spec.run_id, 2, *pooled);
    check::CostCalibration row_fit[2];
    for (Row row : kListRows) {
      const std::size_t ri = row_index(row);
      const std::string rn = row_name(row);
      // Every spec's fit, then the publishable one by the ruling's preference (publishable_fit: "row" where its sweep
      // verdict passes, else the complex row's "fallback" where its passes); the others are printed as comparisons.
      std::map<std::string, check::CostCalibration> fits;
      for (const check::NamedSpec& n : specs[ri]) {
        check::CalibrationSpec spec = n.spec;
        spec.sitting = pooled;
        fits[n.name] = check::calibrate_cost(points[ri], spec);
      }
      std::map<std::string, std::string> failures;  // each candidate's sweep verdict, judged once
      const auto failure_of = [&](const std::string& name) -> const std::string& {
        const auto [it, fresh] = failures.try_emplace(name);
        if (!fresh) return it->second;
        const check::CostCalibration& c = fits.at(name);
        std::string& f = it->second;
        if (!measured) f = "not measured";
        else if (!pooled) f = "the rows' points are not one sitting's: " + not_one_sitting;
        else if (::testing::Test::HasFailure()) f = "a test failure was recorded before the verdict";
        else if (c.provenance != graph::Cost::Provenance::Calibrated) f = c.refusal.empty() ? "no calibrated fit" : c.refusal;
        else {
          const std::vector<PlanCharge> charges = plan_charges(*d, c, points[ri], plan, sits, row);
          print_plan_charges("calibrate", rn + "." + name, c, charges, row);
          f = plan_charge_failure(charges, c.charges.size());
        }
        return f;
      };
      const std::string chosen = publishable_fit(specs[ri], [&](const std::string& n) { return failure_of(n).empty(); });
      row_fit[ri] = fits.at(chosen);
      for (const check::NamedSpec& n : specs[ri]) {
        const check::CostCalibration& c = fits.at(n.name);
        check::CostCalibration shown = c;
        if (n.name != chosen) {
          hold_to_status(shown, {check::CalibrationState::Refused,
                                 n.name == "row" || n.name == kFallbackFit
                                     ? "not the publishable fit (" + chosen + " is, by the ruling's preference)"
                                     : "a comparison fit, not the artifact's publishable fit"});
          print_overlay_fit("calibrate", rn + "." + n.name, shown, false);
          continue;
        }
        const std::string sweep_failure = failure_of(chosen);
        if (sweep_failure.empty()) hold_to_status(shown, {check::CalibrationState::ChainOwed, ""});
        else hold_to_status(shown, {check::CalibrationState::Refused, "sweep: " + sweep_failure});
        print_overlay_fit("calibrate", rn + "." + chosen, shown);
        std::printf("{\"calibrate\": \"sweep_verdict\", \"row\": \"%s\", \"fit\": \"%s\", \"status\": \"%s\", "
                    "\"reason\": \"%s\", \"chain\": \"owed\"}\n",
                    rn.c_str(), chosen.c_str(), sweep_failure.empty() ? "passed" : "refused", sweep_failure.c_str());
        if (ended) {
          std::string e;
          EXPECT_TRUE(artifact[ri].verdict(n.name, c.envelope, sweep_failure, std::nullopt, &e))
              << "the artifact's verdict (" << rn << "): " << e;
          const check::CalibrationStatus s = check::calibration_status(artifact_path[ri]);
          std::printf("{\"calibrate\": \"artifact_status\", \"row\": \"%s\", \"line\": \"%s\"}\n", rn.c_str(),
                      s.line().c_str());
          EXPECT_NE(s.state, check::CalibrationState::Calibrated)
              << rn << ": a sitting's own artifact never reads Calibrated: the chain is owed";
        }
        // A measured sitting whose verdict refused fails (its battery exits non-zero, so check.sh's quiet after-read
        // takes N3's refusal-only clearance, exposing the refusal as refused, 3).
        if (measured) EXPECT_EQ(sweep_failure, "") << rn << ": the sitting's sweep verdict refused";
      }
      // The commands line (the ruling that dropped the term from the published row) and the with-commands fit whole
      // beside it: a comparison, in no artifact's specs, never Calibrated.
      check::CalibrationSpec wspec =
          overlay_calibration_spec(run, d->deviceClass(), with_commands_terms(row), ResolveForm::Boundary);
      wspec.sitting = pooled;
      check::CostCalibration wc = check::calibrate_cost(points[ri], wspec);
      hold_to_status(wc, {check::CalibrationState::Refused, "the with-commands comparison, in no artifact's specs"});
      print_commands_line("calibrate", rn, commands_count(row), wc);
      print_overlay_fit("calibrate", rn + ".with-commands", wc);
    }
    print_bracket_line("calibrate", points[0], points[1], row_fit[0], row_fit[1], preflight_empty_spread);
  }
  pairs();
  std::printf("{\"calibrate\": \"%s\", \"class\": \"%s\", \"executor\": \"%s\", \"validation\": \"%s\", \"diagnostic\": %s, "
              "\"passes\": %u, \"plan_points\": %zu, \"sitting_points\": %zu, \"points\": [%zu, %zu], \"capped\": %zu, "
              "\"one_dispatch_k1\": [%llu, %llu], \"mixed_k1\": [%llu, %llu], \"max_commits\": %llu, "
              "\"device_commits\": [%llu, %llu], \"device_reports\": %llu, \"keep_awake\": %s, \"timestamps\": %s, "
              "\"setup_seconds\": %.1f, \"execution_seconds\": %.1f, \"warm_up_rounds\": %zu, \"warm_up_settled\": %s, "
              "\"warm_up_seconds\": %.1f, \"seconds\": %.1f}\n",
              timed ? "timed-summary" : "validated-summary", cls, tk::executor().c_str(), validation.on() ? "on" : "off",
              diagnostic ? "true" : "false", passes, plan.size(), sits.size(), points[0].size(), points[1].size(),
              capped.size() + capped_from.size(), (unsigned long long)one_dispatch_k1[0],
              (unsigned long long)one_dispatch_k1[1], (unsigned long long)mixed_k1[0], (unsigned long long)mixed_k1[1],
              (unsigned long long)max_commits, (unsigned long long)(device_reports ? device_commits_min : 0),
              (unsigned long long)device_commits_max, (unsigned long long)device_reports, awake ? "true" : "false",
              d->facts().timestamps ? "true" : "false", setup_s, executions_s, warm_rounds,
              warm_settled ? "true" : "false", warm_up_s, since(start));
  std::fflush(stdout);
  std::printf("%s\n", check::roomWaitsLine(check::takeRoomWaits(*d)).c_str());
  EXPECT_TRUE(tk::noErrors(*d));
}

// The crossing pattern's argument on the standard sample pattern (no device): layers 0-2 split to the six fragments,
// and every layer from the third merges, at each n the sitting runs.
TEST(Overlay2dSweep, CrossingMergesFromItsThirdLayer) {
  for (std::uint32_t n : {4u, 8u, 32u}) {
    const std::vector<Cuts> cuts = crossing_cuts(n);
    std::uint32_t merging = 0, splits = 0;
    for (std::uint32_t i = 0; i < n; ++i) {
      splits += cuts[i].splits;
      if (i >= 2) {
        EXPECT_GT(cuts[i].merges, 0u) << "n " << n << ", layer " << i << " (shift " << crossing_shift(i) << ")";
        merging += cuts[i].merges > 0;
      }
    }
    EXPECT_EQ(splits, 5u) << "n " << n << ": one fragment split to six";
    EXPECT_EQ(merging, n - 2) << "n " << n;
    std::printf("{\"crossing\": %u, \"layers_merging\": %u, \"splits\": %u}\n", n, merging, splits);
  }
}

TEST(Overlay2dSweep, Validated) { sweep(false); }
TEST(Overlay2dSweep, Timed) { sweep(true); }

/// The judge: production's rows over the corpus at width 64, each frame's resolve run `timed` 1 + 7 times, or
/// validated once.
void judge(bool timed) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const auto reg = harness_registry();
  std::string error;
  const auto warmed = graph::Pipelines::warm(*reg, *d, nullptr, &error);
  ASSERT_TRUE(warmed) << error;
  const std::uint32_t runs = timed ? kWarmups + kRepeats : 1;
  const char* cls = class_name(d->deviceClass());
  PathStore store;
  const auto start = Clock::now();
  std::uint64_t frames = 0, judged_chunks = 0, within = 0, by_single = 0, breaches = 0;
  bool judged = false;
  const gpu::ValidationState validation = d->validationState();
  const bool diagnostic = d->deviceClass() != gpu::DeviceClass::AppleTile || tk::executor() != "metal";
  if (timed) ASSERT_FALSE(validation.on()) << "the timed judge runs unvalidated (PALLADION_GPU_NO_VALIDATION): "
                                           << validation.detail;
  check::RunJudgeOptions options;
  options.calibrated_bracket_ns = kOverlay2dBracketNs;
  // As the sitting measures (a harness only; the chain verdict's job is N3's to export): on apple_tile each execution
  // behind N3's filler with the hand-over pair, which is read apart and never judged.
  std::optional<check::KeepAwake> keep_awake;
  if (d->deviceClass() == gpu::DeviceClass::AppleTile) keep_awake.emplace(*d);
  const check::KeepAwake* awake = keep_awake ? &*keep_awake : nullptr;
  std::uint64_t max_commits = 0;
  for (const Entry& e : corpus(store, d->deviceClass()))
    for (std::uint32_t i : e.pick) {
      const std::string name = e.name + " frame " + std::to_string(i);
      const auto r = rig(*d, reg, warmed, e.frames[i], e.resources, e.steps, e.width, e.height, 64, {}, awake != nullptr);
      ASSERT_EQ(r->error, "") << name;
      std::vector<std::vector<check::RunTime>> executions;
      for (std::uint32_t k = 0; k < runs; ++k) {
        std::optional<std::size_t> committed;
        check::RunExecution x = execute(*d, *r, name, awake, &committed);
        ASSERT_EQ(x.error, "") << name;
        ASSERT_EQ(x.units.size(), 1u) << name;
        ASSERT_EQ(x.units[0].error, "") << name;
        const std::uint32_t want = commits_of(r->brackets, awake != nullptr);
        EXPECT_EQ(x.units[0].commits, std::vector<std::uint32_t>{want}) << name;
        if (committed) EXPECT_EQ(*committed, want) << name << ": Metal's own count";
        for (std::uint32_t c : x.units[0].commits) max_commits = std::max<std::uint64_t>(max_commits, c);
        if (committed) max_commits = std::max<std::uint64_t>(max_commits, *committed);
        // A run a resolve template that has a chunk (production's default form: one), beside the empty pair.
        std::uint32_t resolve_runs = 0;
        for (const check::RunTime& t : x.units[0].runs) resolve_runs += !t.empty;
        ASSERT_EQ(resolve_runs, r->brackets) << name << ": not a resolve run a template beside the empty pair";
        executions.push_back(std::move(x.units[0].runs));
      }
      ++frames;
      if (!timed) continue;
      judged_chunks += r->chunks;
      const check::RunJudgement j = check::judge_runs(*d, name, executions, check::RunGranularity::Pass, options);
      for (const std::string& l : j.lines) std::printf("%s\n", l.c_str());
      for (const std::string& l : j.calibration_findings) std::printf("%s\n", l.c_str());
      for (const std::string& l : j.no_verdicts) std::printf("%s\n", l.c_str());
      EXPECT_EQ(j.error, "") << name;
      EXPECT_EQ(j.unanswered, 0u) << name << ": the device did not answer " << j.unanswered << " intervals";
      judged |= j.judged;
      for (const std::string& f : j.envelope_failures) ADD_FAILURE() << name << ": over its Calibrated estimate: " << f;
      // (b) at run level: no per-chunk bracket is taken on a production frame.
      const std::uint64_t bound = r->inst().dispatch_bound_ps;
      for (const check::RunVerdict& v : j.runs) {
        if (!v.median_ps || !j.judged) continue;
        const RunBoundVerdict b = run_bound(*v.median_ps, v.subtracted_ps, v.run.chunks, bound);
        const char* what = b.verdict == RunBound::Within ? "within" : b.verdict == RunBound::Breach ? "breach" : "by_single_check";
        std::printf("{\"judge\": \"bound\", \"entry\": \"%s\", \"frame\": %u, \"verdict\": \"%s\", \"run_median_ps\": %llu, "
                    "\"subtracted_ps\": %llu, \"chunks\": %u, \"mean_chunk_ps\": %llu, \"bound_ps\": %llu, "
                    "\"largest_chunk_estimate_ps\": %llu, \"largest_chunk_single_ps\": %llu%s}\n",
                    e.name.c_str(), i, what, (unsigned long long)*v.median_ps, (unsigned long long)v.subtracted_ps,
                    v.run.chunks, (unsigned long long)b.mean_chunk_ps, (unsigned long long)bound,
                    (unsigned long long)r->largest_estimate_ps, (unsigned long long)r->largest_single_ps,
                    b.verdict == RunBound::BySingleCheck ? ", \"note\": \"bound judged by the row's single check, not per chunk\"" : "");
        within += b.verdict == RunBound::Within;
        by_single += b.verdict == RunBound::BySingleCheck;
        if (b.verdict == RunBound::Breach) {
          ++breaches;
          ADD_FAILURE() << name << ": the run's mean chunk, " << b.mean_chunk_ps << " ps over " << v.run.chunks
                        << " chunks, is above the bound " << bound << " ps: some chunk is over it";
        }
      }
      std::fflush(stdout);
    }
  std::printf("{\"judge\": \"%s\", \"class\": \"%s\", \"executor\": \"%s\", \"validation\": \"%s\", "
              "\"diagnostic\": %s, \"frames\": %llu, \"chunks\": %llu, \"bound_within\": %llu, "
              "\"bound_by_single_check\": %llu, \"bound_breaches\": %llu, \"judged\": %s, \"calibrated_B\": %s, "
              "\"keep_awake\": %s, \"max_commits\": %llu, \"seconds\": %.1f}\n",
              timed ? "timed-summary" : "validated-summary", cls, tk::executor().c_str(),
              validation.on() ? "on" : "off", diagnostic ? "true" : "false", (unsigned long long)frames,
              (unsigned long long)judged_chunks, (unsigned long long)within, (unsigned long long)by_single,
              (unsigned long long)breaches, judged ? "true" : "false", opt(kOverlay2dBracketNs).c_str(),
              awake ? "true" : "false", (unsigned long long)max_commits, since(start));
  std::fflush(stdout);
  std::printf("%s\n", check::roomWaitsLine(check::takeRoomWaits(*d)).c_str());
  EXPECT_TRUE(tk::noErrors(*d));
}

// Production's rows lower every frame under each form (the tending session's ask on the boundary cut, 2026-12-16): the
// corpus (check_corpus.h: the fixtures, PLD_OVERLAY2D_PACKAGES, the W-math capture; PLD_OVERLAY2D_FRAMES) at the
// production width, and the identity harness's frames (the partition at 640x360, the fused grid's row boundary at
// 5440x3084 and 5440x3088, one list past a row at 8208x2052, width 16), each set up and instantiated under the fused
// form and the boundary cut with production's rows (cost.cpp, as this head ships them; nothing is executed). A corpus
// frame refused under either form fails, as does any frame the boundary cut refuses where the fused form lowers it (a
// regression of the per-list rows); an identity frame both forms refuse is printed as a finding of production's rows,
// not of the cut. Each resolve template's largest single-group charge (PassCut::single(1): the finest chunk, which the
// dispatch bound holds) is printed for the corpus and the identity frames apart, with its frame and the class's bound.
// Beside them, never judged (the coordinator's swept-range read, the pair of form C's check in plan_charge.h: there the
// real lowering path, under the sweep's fixture rows, emits the measured partition and the candidate's PassCut prices
// it exactly; here the rows' own cut decisions on real frames): every chunk the lowering emits for a resolve template,
// each term's charged count at one dispatch (PassCut::charged) against the plan's swept range of that row (plan_swept,
// the ranges a sitting of this plan fits over), totalled per form and template with the largest excess of each term
// and its frame and chunk, and the template's largest chunk and largest list. An identity frame both forms refuse
// prints its section's depths (each list's deepest thread's commands and data words, its heaviest group) beside the
// swept depth ranges.
TEST(Overlay2dJudge, ProductionRowsLowerEveryFrameUnderEachForm) {
  PLD_GPU_OPEN(d, tk::options());
  PathStore store;
  struct Probe {
    std::string name;
    std::shared_ptr<const scene::FrameDescription> frame;
    Resources resources;
    std::uint32_t steps, width, height;
    int wide_w;
    bool identity;
  };
  std::vector<Probe> probes;
  const std::vector<Entry> entries = corpus(store, d->deviceClass());
  for (const Entry& e : entries)
    for (std::uint32_t i : e.pick)
      probes.push_back(
          {e.name + " frame " + std::to_string(i), e.frames[i], e.resources, e.steps, e.width, e.height, 64, false});
  probes.push_back({"simple-only 640x360", pattern("solid", 2, 640, 360), kNoResources, 1, 640, 360, 64, true});
  probes.push_back({"complex-only 640x360", pattern("crossing_full", 4, 640, 360), kNoResources, 1, 640, 360, 64, true});
  probes.push_back({"both 640x360", pattern("mixed", 8, 640, 360), kNoResources, 1, 640, 360, 64, true});
  for (const std::uint32_t h : {3084u, 3088u})
    probes.push_back(
        {"mixed 5440x" + std::to_string(h), pattern("mixed", 8, 5440, h), kNoResources, 1, 5440, h, 64, true});
  probes.push_back({"one-list simple 8208x2052", pattern("solid", 1, 8208, 2052), kNoResources, 1, 8208, 2052, 16, true});
  probes.push_back(
      {"one-list complex 8208x2052", pattern("crossing_full", 2, 8208, 2052), kNoResources, 1, 8208, 2052, 16, true});
  std::size_t lowered = 0, failed = 0, both_refused = 0;
  std::vector<bool> fused_lowered(probes.size(), false);
  std::map<Row, std::map<std::string, std::pair<std::uint64_t, std::uint64_t>>> swept;
  for (Row r : {Row::Fused, Row::Simple, Row::Complex}) {
    std::string e;
    swept[r] = plan_swept(r, &e);
    ASSERT_EQ(e, "") << row_name(r);
  }
  const auto max_of = [&](Row r, const std::string& name) {
    const auto it = swept[r].find(name);
    return it == swept[r].end() ? std::uint64_t(0) : it->second.second;
  };
  for (ResolveForm form : {ResolveForm::Fused, ResolveForm::Boundary}) {
    Options o;
    o.form = form;
    const auto reg = harness_registry(o);
    std::string error;
    const auto warmed = graph::Pipelines::warm(*reg, *d, nullptr, &error);
    ASSERT_TRUE(warmed) << error;
    struct Most {
      std::uint64_t single_ps = 0;
      std::string frame;
      bool estimated = false;
    };
    std::map<std::pair<bool, std::string>, Most> most;  // by (identity, template)
    std::uint64_t bound_ps = 0;
    struct Excess {
      std::size_t chunks = 0;
      std::uint64_t excess = 0, value = 0;
      std::string frame;
    };
    struct Tally {
      std::size_t chunks = 0, outside = 0;
      std::uint64_t largest_units = 0, largest_extent = 0;
      std::string largest_chunk, largest_list;
      std::map<std::string, Excess> by_term;
    };
    std::map<std::string, Tally> tally;  // by template
    for (std::size_t k = 0; k < probes.size(); ++k) {
      const Probe& p = probes[k];
      FrameSetup f(*d, reg, p.frame, p.resources, true, Answer::Keep, p.steps, p.width, p.height, {}, warmed, p.wide_w);
      const Instantiated in = f.error.empty() ? instantiate(f.ic) : Instantiated{};
      if (!f.error.empty() || !in.instance) {
        const std::string why = f.error.empty() ? in.error : "not set up: " + f.error;
        const bool boundary_only = form == ResolveForm::Boundary && fused_lowered[k];
        const char* verdict = !p.identity ? "refused_scene" : boundary_only ? "refused_boundary_only" : "refused_finding";
        if (!p.identity || boundary_only) {
          ++failed;
          ADD_FAILURE() << form_name(form) << " " << p.name << ": refused: " << why;
        } else if (form == ResolveForm::Boundary) {
          ++both_refused;
        }
        // The refused frame's section depths (built by its sizes before the lowering refused it).
        const Section* sec = f.error.empty() && f.data && !p.frame->overlay.empty() && p.frame->overlay[0]
                                 ? f.data->find(p.frame->overlay[0]->hash)
                                 : nullptr;
        if (sec && sec->error.empty() && form == ResolveForm::Fused) {
          const Work& w = sec->work;
          std::printf("{\"production_lowering\": \"refused_depths\", \"frame\": \"%s\", \"tiles_per_group\": %u, "
                      "\"simple\": {\"groups\": %u, \"depth_thread_commands\": %llu, \"depth_thread_data_words\": %llu, "
                      "\"heaviest_group_commands\": %llu, \"heaviest_group_data_words\": %llu}, "
                      "\"complex\": {\"groups\": %u, \"depth_thread_commands\": %llu, \"depth_thread_data_words\": %llu, "
                      "\"heaviest_group_commands\": %llu, \"heaviest_group_data_words\": %llu}, "
                      "\"swept_max\": {\"fused\": [%llu, %llu], \"simple\": [%llu, %llu], \"complex\": [%llu, %llu]}}\n",
                      p.name.c_str(), w.tiles_per_group, w.simple.groups,
                      (unsigned long long)w.simple.worst_tile_commands, (unsigned long long)w.simple.worst_thread_data_words,
                      (unsigned long long)w.simple.worst_commands, (unsigned long long)w.simple.worst_data_words,
                      w.complex.groups, (unsigned long long)w.complex.worst_tile_commands,
                      (unsigned long long)w.complex.worst_thread_data_words, (unsigned long long)w.complex.worst_commands,
                      (unsigned long long)w.complex.worst_data_words,
                      (unsigned long long)max_of(Row::Fused, kDepthThreadCommands),
                      (unsigned long long)max_of(Row::Fused, kDepthThreadDataWords),
                      (unsigned long long)max_of(Row::Simple, kSimpleDepthThreadCommands),
                      (unsigned long long)max_of(Row::Simple, kSimpleDepthThreadDataWords),
                      (unsigned long long)max_of(Row::Complex, kComplexDepthThreadCommands),
                      (unsigned long long)max_of(Row::Complex, kComplexDepthThreadDataWords));
        }
        std::printf("{\"production_lowering\": \"%s\", \"form\": \"%s\", \"frame\": \"%s\", \"error\": \"%s\"}\n",
                    verdict, form_name(form), p.name.c_str(), why.c_str());
        continue;
      }
      ++lowered;
      if (form == ResolveForm::Fused) fused_lowered[k] = true;
      bound_ps = in.instance->dispatch_bound_ps;
      // Every emitted resolve chunk against its row's swept ranges.
      for (const graph::Unit& u : in.instance->units)
        for (const graph::PassSite& site : u.passes) {
          if (site.kind != graph::PassSite::Kind::Work) continue;
          const graph::Work& w = in.instance->works[site.work];
          if (!w.fragment || site.tmpl >= w.fragment->passes.size() || site.tmpl >= w.cuts.size()) continue;
          const graph::PassTemplate& t = w.fragment->passes[site.tmpl];
          const PassCut& c = w.cuts[site.tmpl];
          if (!is_resolve_pass(t.name) || !t.cost || !c.estimated || c.terms.size() != t.cost->counts.size()) continue;
          const Row row = t.name == kResolveSimplePass ? Row::Simple : t.name == kResolveComplexPass ? Row::Complex : Row::Fused;
          const std::uint64_t units = site.chunk.end - site.chunk.begin;
          const std::string where = p.name + " chunk " + std::to_string(site.chunk.index) + " of " +
                                    std::to_string(site.chunk.count);
          Tally& tl = tally[t.name];
          ++tl.chunks;
          if (units > tl.largest_units) tl.largest_units = units, tl.largest_chunk = where;
          if (c.extent > tl.largest_extent) tl.largest_extent = c.extent, tl.largest_list = p.name;
          const std::vector<std::uint64_t> cols = c.charged(units, 1);
          bool out = false;
          for (std::size_t i = 0; i < cols.size(); ++i) {
            const std::string name = i == 0 ? "fixed" : i == 1 ? "unit" : t.cost->counts[i - 2].name;
            const auto range = swept[row].find(name);
            if (range == swept[row].end() || cols[i] <= range->second.second) continue;
            out = true;
            Excess& e = tl.by_term[name];
            ++e.chunks;
            if (cols[i] - range->second.second > e.excess)
              e.excess = cols[i] - range->second.second, e.value = cols[i], e.frame = where;
          }
          tl.outside += out ? 1 : 0;
        }
      for (const graph::Work& w : in.instance->works) {
        if (!w.fragment) continue;
        for (std::size_t t = 0; t < w.fragment->passes.size() && t < w.cuts.size(); ++t) {
          const std::string& name = w.fragment->passes[t].name;
          if (!is_resolve_pass(name)) continue;
          const PassCut& c = w.cuts[t];
          Most& m = most[{p.identity, name}];
          if (!c.estimated) continue;
          m.estimated = true;
          const std::uint64_t one = c.extent ? c.single(1) : 0;
          if (one > m.single_ps) m.single_ps = one, m.frame = p.name;
        }
      }
    }
    for (const auto& [name, tl] : tally) {
      const Row row = name == kResolveSimplePass ? Row::Simple : name == kResolveComplexPass ? Row::Complex : Row::Fused;
      std::string terms;
      for (const auto& [term, e] : tl.by_term)
        terms += (terms.empty() ? "" : ", ") +
                 ("\"" + term + "\": {\"chunks\": " + std::to_string(e.chunks) + ", \"largest_excess\": " +
                  std::to_string(e.excess) + ", \"value\": " + std::to_string(e.value) + ", \"swept_max\": " +
                  std::to_string(max_of(row, term)) + ", \"at\": \"" + e.frame + "\"}");
      std::printf("{\"production_lowering\": \"production_outside_swept\", \"class\": \"%s\", \"form\": \"%s\", "
                  "\"template\": \"%s\", \"row\": \"%s\", \"chunks\": %zu, \"outside_chunks\": %zu, "
                  "\"largest_chunk_groups\": %llu, \"largest_chunk\": \"%s\", \"largest_list_groups\": %llu, "
                  "\"largest_list\": \"%s\", \"swept_unit_max\": %llu, \"by_term\": {%s}}\n",
                  class_name(d->deviceClass()), form_name(form), name.c_str(), row_name(row), tl.chunks, tl.outside,
                  (unsigned long long)tl.largest_units, tl.largest_chunk.c_str(), (unsigned long long)tl.largest_extent,
                  tl.largest_list.c_str(), (unsigned long long)max_of(row, "unit"), terms.c_str());
    }
    for (const auto& [key, m] : most)
      std::printf("{\"production_lowering\": \"largest_single_group\", \"class\": \"%s\", \"form\": \"%s\", "
                  "\"frames\": \"%s\", \"template\": \"%s\", \"estimated\": %s, \"single_group_ps\": %llu, "
                  "\"frame\": \"%s\", \"bound_ps\": %llu}\n",
                  class_name(d->deviceClass()), form_name(form), key.first ? "identity" : "corpus", key.second.c_str(),
                  m.estimated ? "true" : "false", (unsigned long long)m.single_ps, m.frame.c_str(),
                  (unsigned long long)bound_ps);
  }
  std::printf("{\"production_lowering\": \"summary\", \"class\": \"%s\", \"frames\": %zu, \"lowerings\": %zu, "
              "\"failed\": %zu, \"identity_refused_in_both_forms\": %zu}\n",
              class_name(d->deviceClass()), probes.size(), lowered, failed, both_refused);
  std::fflush(stdout);
  EXPECT_EQ(failed, 0u);
}

TEST(Overlay2dJudge, Validated) { judge(false); }
TEST(Overlay2dJudge, Timed) { judge(true); }

}  // namespace
}  // namespace palladion::render::overlay2d::test
