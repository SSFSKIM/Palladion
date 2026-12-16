// pld-overlay2d-sweep: the overlay resolve's calibration sitting on N3's stamp-free form (graph/check/calibrate.h) and
// its judge. Run through cpp/gpu/testkit/run_battery.sh by the n4-2d-sweep and n4-2d-judge jobs (check.sh's sweep and
// judge harnesses), Metal only on the mini; on the trace devices it lowers, records and reads its brackets (answered by
// the trace device), so nothing there is a measurement and every fit is refused by name.
//
// Overlay2dSweep: the plan of tests/calibrate_plan.h (its header and pld_overlay2d_test's Overlay2dCalibratePlan say what
// each shape varies and check its rank), each point one run: the frame's resolve chunks cut by the instance's own time
// rule (a fixture Cost, a STAND-IN never taken by production: 1 ns a group, so dispatch_ns = g cuts chunks of g groups;
// production's counts at 0 ps, so a run's columns carry them), bracketed once around the K chunks (InstanceContext::
// time_each_pass, nothing stamped inside), beside the unit's empty pair (empty_bracket), the resolve alone bracketed
// (bracket_only: 4 stamps, 5 commits a submission, within kCalibrationMaxCommits), its dispatches counted per chunk
// (recorded_dispatches). Each point's frame is set up and instantiated once and serves every execution of every
// pass (1 + 7 a pass, measure_point); a timed line says what its setup and its executions took on the host.
// - Validated: every point executed twice, validated: its run read whole (one run of the plan's K chunks over the
//   frame's groups, within the commit cap), its recorded counts equal across the two and to the CPU's (each chunk one
//   dispatch a list it reaches, never above the declared 2), its run-sum columns equal to the CPU's.
// - Timed: PLD_OVERLAY2D_SWEEP_PASSES passes (2) over the plan, unvalidated (PALLADION_GPU_NO_VALIDATION; refused under
//   validation). No chunk is timed above 6 ms: a tiled shape's and a split frame's chunks share one content, so the mean
//   chunk of a run (less the empty bracket) decides, and where it reads above the cap in the first pass the shape is
//   dropped from that K up in every pass; any other point's whole run decides. Only the tiny-chunk shapes are growing (their
//   intercept reads B). Every point prints one line with all an offline check needs (its columns, per-chunk dispatches
//   and columns, samples and empty samples, medians, its brackets and the empty brackets read beside them, the device),
//   then calibrate_cost fits the specs of overlay_calibration_specs (apple_tile's terms, and the same without the depth
//   terms) and prints each fit (calibrate_fit.h: B with each intercept's standard error, the single check's form, the
//   slack). Every point handed to the fit is also written, as it is measured, to the sitting's artifact
//   (graph/check/calibrate_io.h; PLD_OVERLAY2D_SWEEP_ARTIFACT, else $PALLADION_GPU_ARTIFACTS/n4-2d-sweep-points.txt). It
//   commits no row: cost.cpp's is committed only from pld-overlay2d-refit over the artifact, after the coordinator's
//   read.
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
#include "plan_charge.h"
#include "palladion/graph/check/calibrate.h"
#include "palladion/graph/check/calibrate_io.h"
#include "palladion/graph/check/dispatch_timing.h"
#include "palladion/graph/check/keep_awake.h"
#include "palladion/graph/registry.h"
#include "palladion/render/tier0/pattern.h"
#include "sweep_patterns.h"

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

/// The sweep's fixture rows: both classes (calibrate_plan.h's sweep_cost).
Options sweep_costs() {
  Options o;
  o.costs = {{gpu::DeviceClass::AppleTile, sweep_cost()}, {gpu::DeviceClass::VulkanCore, sweep_cost()}};
  return o;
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
    if (p.name == kResolvePass) return true;
  return false;
}

/// One frame set up and instantiated once for all its executions: the resolve's chunks bracketed as one run beside the
/// unit's empty pair (on apple_tile behind N3's hand-over pair: InstanceContext::handover_bracket, keep_awake.h), each
/// record call's dispatches counted.
struct Rig {
  std::unique_ptr<FrameSetup> f;
  Instantiated in;
  std::shared_ptr<std::vector<std::uint32_t>> recorded = std::make_shared<std::vector<std::uint32_t>>();
  std::string error;
  std::uint64_t extent = 0;  // the resolve's groups
  std::uint32_t chunks = 0;  // its chunks
  std::uint64_t most = 0;    // its chunk's groups
  std::uint64_t largest_estimate_ps = 0, largest_single_ps = 0;  // the largest chunk's site estimate and single figure
  const Instance& inst() const { return *in.instance; }
};

std::unique_ptr<Rig> rig(gpu::Device& dev, const std::shared_ptr<const RegistrySnapshot>& reg,
                         const std::shared_ptr<const graph::Pipelines>& warmed,
                         const std::shared_ptr<const scene::FrameDescription>& d, const Resources& resources,
                         std::uint32_t steps, std::uint32_t width, std::uint32_t height, int wide_w,
                         std::vector<std::pair<std::string, std::uint64_t>> tuning, bool handover = false) {
  auto r = std::make_unique<Rig>();
  r->f = std::make_unique<FrameSetup>(dev, reg, d, resources, true, Answer::Keep, steps, width, height, std::move(tuning),
                                      warmed, wide_w);
  if (!r->f->error.empty()) return r->error = r->f->error, std::move(r);
  InstanceContext& ic = r->f->ic;
  ic.time_each_pass = true;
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
  counts->assign(inst.units[0].passes.size(), 0);
  for (const graph::Work& w : inst.works) {
    if (!is_resolve_work(w)) continue;
    for (std::size_t t = 0; t < w.fragment->passes.size(); ++t) {
      if (w.fragment->passes[t].name != kResolvePass || t >= w.cuts.size()) continue;
      const PassCut& c = w.cuts[t];
      r->extent += c.extent;
      r->most = c.most;
      r->chunks += std::uint32_t(c.extent ? (c.extent + c.most - 1) / c.most : 1);
      if (c.estimated) {
        r->largest_estimate_ps = std::max(r->largest_estimate_ps, c.at(std::min(c.most, c.extent)));
        r->largest_single_ps = std::max(r->largest_single_ps, c.single(std::min(c.most, c.extent)));
      }
    }
  }
  if (!r->chunks) return r->error = "no resolve chunk", std::move(r);
  return r;
}

/// The commits one measured submission makes: the empty pair and the resolve's run bracket (4 stamps, 5 commits), and
/// behind N3's filler the hand-over pair before them (6 stamps, 7), within kCalibrationMaxCommits.
constexpr std::uint32_t kCommits = 5, kAwakeCommits = 7;
static_assert(kAwakeCommits <= check::kCalibrationMaxCommits);

/// One execution of the rig's instance: admitted, prepared, recorded, submitted and waited on, then its runs read. With
/// `awake` (apple_tile), the one measured segment is submitted behind N3's unbracketed filler on the same queue
/// (KeepAwake::execute, which waits on it), and the unit's hand-over pair is read apart from its runs.
/// `committed`, where given: on Metal, the commits the measured submission made as the device reports them after it
/// completed (testkit::commitTimes on its own serial, the filler's apart); unset elsewhere.
check::RunExecution execute(gpu::Device& dev, Rig& r, const std::string& name, const check::KeepAwake* awake = nullptr,
                            std::optional<std::size_t>* committed = nullptr) {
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
    else if (!(last = awake->execute({&seg, 1}, e))) x.error = e;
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
    x.units.push_back(check::run_times(dev, inst, 0, *rec, name, check::RunGranularity::Pass, r.recorded.get()));
  if (committed && x.error.empty() && tk::executor() == "metal") *committed = tk::commitTimes(dev, last).size();
  a.frame->release();
  return x;
}

/// The one run of an execution that is not the empty pair; null where there is not exactly one.
const check::RunTime* the_run(const check::RunExecution& x) {
  const check::RunTime* out = nullptr;
  for (const check::RunTimes& u : x.units)
    for (const check::RunTime& r : u.runs)
      if (!r.empty) {
        if (out) return nullptr;
        out = &r;
      }
  return out;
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

/// The sitting: every point validated twice, or `timed` over its passes with the fit. On apple_tile every measured
/// execution goes behind N3's keep-awake filler with the hand-over pair (keep_awake.h): 7 commits a submission, the
/// hand-over read apart and never fitted; before the first pass N3's preflight judges 50 executions of the tight point
/// depth.solid.n1.w64.g64 K1, and a failed verdict ends the sitting with its artifact marked refused (`preflight`).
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
  std::vector<CpuPoint> cpu;
  for (const CalPoint& p : plan) {
    cpu.push_back(cpu_point(p));
    ASSERT_EQ(cpu.back().error, "") << p.shape;
  }
  // N3's queue form on apple_tile (trace-apple too: its structure, nothing measured): the filler ahead of each measured
  // submission on the same queue, the hand-over pair before the empty pair.
  std::optional<check::KeepAwake> keep_awake;
  if (d->deviceClass() == gpu::DeviceClass::AppleTile) keep_awake.emplace(*d);
  const check::KeepAwake* awake = keep_awake ? &*keep_awake : nullptr;
  std::uint64_t one_dispatch_k1 = 0, mixed_k1 = 0, max_commits = 0;
  // The commits Metal reported for each completed measured submission (testkit::commitTimes): their least and most, and
  // how many submissions reported (none off Metal).
  std::uint64_t device_commits_min = ~0ull, device_commits_max = 0, device_reports = 0;
  std::vector<std::uint64_t> handovers;
  // One execution as measure_point calls it: exactly one measured submission of the expected commits (7 behind the
  // filler, 5 without), its hand-over pair answered (the preflight's may not be: it judges what it reads).
  const auto run_once = [&](Rig& rr, const std::string& name, bool preflight = false) {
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
    const std::uint32_t want = awake ? kAwakeCommits : kCommits;
    // The plan's topology (segment_commits, every executor, trace included) and, on Metal, what the completed
    // submission committed.
    if (t.commits != std::vector<std::uint32_t>{want} || (awake && rr.inst().units[0].empty_bracket != 2))
      x.error = name + ": expected one measured submission of " + std::to_string(want) + " commits" +
                (awake ? " (the hand-over, empty and run pairs)" : "") + ", got [" + joined32(t.commits) + "]";
    else if (committed && *committed != want)
      x.error = name + ": Metal reports " + std::to_string(*committed) + " commits for the measured submission, not " +
                std::to_string(want);
    else if (awake && t.handover_ns) handovers.push_back(*t.handover_ns);
    else if (awake && !preflight) x.error = name + ": unanswered hand-over pair";
    return x;
  };
  // The 6 ms cap, decided in the first pass and kept in every later one, so every pass holds the same points: a tiled
  // shape from the K whose mean chunk passed it (its larger K too; its smaller ones stay), any other point alone.
  std::map<std::string, std::uint32_t> capped_from;  // tiled shape -> its least capped K
  std::set<std::string> capped;                      // other points, by key
  std::vector<check::SweepPoint> points;
  // The sitting's artifact (graph/check/calibrate_io.h): every point handed to the fit, written as it is measured
  // (flushed), under the specs the fit and pld-overlay2d-refit share (overlay_calibration_specs), so a fit refused or
  // wrong here costs a CPU refit, never a second sitting. What the sitting says beside its points (the warm-up, the
  // preflight, the hand-over, the largest single dispatch, the comparison arms) goes in as notes, never fitted.
  const std::string run = run_id();
  const std::vector<check::NamedSpec> specs = overlay_calibration_specs(run, d->deviceClass());
  check::CalibrationArtifactWriter artifact;
  std::string artifact_path;
  bool ended = false;
  const auto note = [&](const std::string& line) {
    std::printf("%s\n", line.c_str());
    std::fflush(stdout);
    std::string e;
    if ((artifact.is_open() && !artifact.failed() && !artifact.note(line, &e)) ||
        (ended && !check::append_calibration_note(artifact_path, line, &e)))
      ADD_FAILURE() << "the artifact: " << e;
  };
  if (timed) {
    const char* a = std::getenv("PLD_OVERLAY2D_SWEEP_ARTIFACT");
    const char* dir = std::getenv("PALLADION_GPU_ARTIFACTS");
    const std::string path = a && *a ? a : dir && *dir ? std::string(dir) + "/n4-2d-sweep-points.txt" : "";
    artifact_path = path;
    ASSERT_FALSE(path.empty()) << "the timed sitting writes its artifact: set PLD_OVERLAY2D_SWEEP_ARTIFACT";
    std::string e;
    ASSERT_TRUE(artifact.open(path, specs, &e)) << path << ": " << e;
    std::printf("{\"calibrate\": \"artifact\", \"path\": \"%s\", \"run_id\": \"%s\"}\n", path.c_str(), run.c_str());
  }
  // Each point's frame (its strips, uploads' sources and lowering, and its instance) is set up once and serves every
  // execution of every pass: the brackets time GPU work only, so no measured figure moves, and the per-execution
  // consistency measure_point checks holds by construction.
  std::vector<std::unique_ptr<Rig>> rigs(plan.size());
  double setup_s = 0, executions_s = 0;
  const auto set_up = [&](std::size_t i) {  // point i's rig, once; its setup's milliseconds (0 when already set up)
    if (rigs[i]) return 0.0;
    const CalPoint& pt = plan[i];
    const auto t0 = Clock::now();
    const auto desc = pattern(pt.pattern, pt.n, pt.width, pt.height);
    rigs[i] = rig(*d, reg, warmed, desc, kNoResources, 1, pt.width, pt.height, pt.wide_w,
                  {{"dispatch_ns", pt.chunk_groups * kSweepUnitPs / 1000}}, awake != nullptr);
    const double ms = since(t0) * 1000;
    setup_s += ms / 1000;
    return ms;
  };
  const auto index_of = [&](const std::string& shape, std::uint32_t k) {
    for (std::size_t i = 0; i < plan.size(); ++i)
      if (plan[i].shape == shape && cpu[i].chunks == k) return i;
    return plan.size();
  };
  const auto selected = [](const check::RunTime& x) { return !x.empty; };
  // The report-only submission pair (N3's KeepAwake::submission_arm): two tiny bracketed segments queued separately and
  // together behind the filler. Never fitted.
  const auto pairs = [&] {
    if (!awake) return;
    for (bool separate : {true, false}) {
      std::string e;
      const check::SubmissionArm arm = awake->submission_arm(separate, e);
      EXPECT_EQ(e, "") << "the submission pair";
      if (!e.empty()) return;
      char line[512];
      if (!arm.answered)
        std::snprintf(line, sizeof line, "{\"calibrate\": \"submission_pair\", \"segments\": 2, \"submissions\": %u, "
                      "\"wall_including_filler_ns\": %llu, \"bracket_sums\": \"unanswered\", \"fitted\": false}",
                      arm.submissions, (unsigned long long)arm.wall_ns);
      else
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
    for (std::size_t i = 1; i < plan.size(); ++i)
      if (std::tie(cpu[i].extent, cpu[i].chunks) > std::tie(cpu[h].extent, cpu[h].chunks)) h = i;
    const auto t_warm = Clock::now();
    set_up(h);
    ASSERT_EQ(rigs[h]->error, "") << plan[h].shape << ": the warm-up's rig";
    Rig& wr = *rigs[h];
    const std::string wname = plan[h].shape + " warm-up";
    const std::function<check::RunExecution()> once = [&]() { return run_once(wr, wname); };
    const WarmUp w = warm_up(
        [&]() -> std::optional<double> {
          const check::SweepPoint p = check::measure_point(
              *d, once, cpu[h].extent, cpu[h].chunks, 0,
              check::PointShape{plan[h].shape, false, check::RunGranularity::Pass, selected});
          if (!p.median_ps) return std::nullopt;
          return double(*p.median_ps);
        },
        [&](std::uint32_t r, const WarmUp& s) {
          const std::optional<double>& m = s.medians_ps.back();
          char line[512];
          std::snprintf(line, sizeof line, "{\"calibrate\": \"warm_up\", \"round\": %u, \"shape\": \"%s\", \"k\": %u, "
                        "\"groups\": %llu, \"median_ps\": %s, \"settled\": %s, \"seconds\": %.2f}",
                        r, plan[h].shape.c_str(), cpu[h].chunks, (unsigned long long)cpu[h].extent,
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
  // N3's preflight (keep_awake.h's judge_preflight), timed on apple_tile alone: the filler's own wall time, then 50
  // executions of the tight point, each its hand-over, empty and work brackets; a verdict other than pass ends the
  // sitting, its artifact closed with the refusal (no refit fits it), nothing more measured.
  if (timed && awake) {
    std::vector<std::uint64_t> costs;
    std::string e;
    for (std::size_t i = 0; i < check::kTimingRepeats && e.empty(); ++i) costs.push_back(awake->filler_wall_ns(e));
    ASSERT_EQ(e, "") << "the filler alone";
    std::sort(costs.begin(), costs.end());
    const std::uint64_t cost = costs[costs.size() / 2];
    note("{\"calibrate\": \"preflight_filler\", \"rounds\": " + std::to_string(awake->rounds()) + ", \"wall_median_ns\": " +
         std::to_string(cost) + ", \"wall_samples_ns\": [" + joined(costs) + "], \"finding\": \"" +
         (cost < 3'000'000 || cost > 4'000'000 ? "filler-outside-3-4-ms" : "none") + "\"}");
    const std::string tight = "depth.solid.n1.w64.g64";
    const std::size_t at = index_of(tight, 1);
    ASSERT_LT(at, plan.size()) << "the preflight's point " << tight << " K1 is not in the plan";
    set_up(at);
    ASSERT_EQ(rigs[at]->error, "") << tight << ": the preflight's rig";
    std::vector<check::AwakeSample> samples;
    std::string why;
    for (std::size_t i = 0; i < check::kPreflightExecutions; ++i) {
      const check::RunExecution x = run_once(*rigs[at], tight + " preflight", true);
      if (!x.error.empty() || x.units.size() != 1) {
        why = x.error.empty() ? "expected one unit" : x.error;
        break;
      }
      const check::RunTimes& t = x.units[0];
      const check::RunTime* work = the_run(x);
      if (t.runs.empty() || !t.runs[0].empty || !work) {
        why = "missing the empty or the resolve bracket";
        break;
      }
      const auto& h = t.handover_ns;
      const auto& empty = t.runs[0].measured_ns;
      const auto& run_ns = work->measured_ns;
      note("{\"calibrate\": \"preflight_sample\", \"sample\": " + std::to_string(i) + ", \"handover_ns\": " + opt(h) +
           ", \"empty_ns\": " + opt(empty) + ", \"work_ns\": " + opt(run_ns) + "}");
      if (h && empty && run_ns) samples.push_back({*h, *empty, *run_ns});
    }
    const check::Preflight v = check::judge_preflight(samples);
    char line[512];
    std::snprintf(line, sizeof line, "{\"calibrate\": \"preflight\", \"verdict\": \"%s\", \"shape\": \"%s\", \"k\": 1, "
                  "\"answered\": %zu, \"of\": %zu, \"floor_ns\": %llu, \"within_20us\": %zu, \"required\": \"95%%\", "
                  "\"empty_median_ns\": %.1f, \"required_lt_ns\": 10000}",
                  v.verdict.c_str(), tight.c_str(), samples.size(), check::kPreflightExecutions,
                  (unsigned long long)v.floor_ns, v.within, v.empty_median_ns);
    note(line);
    if (!why.empty() || v.verdict != "pass") {
      report_handovers();
      std::string ce;
      EXPECT_TRUE(artifact.close(&ce, check::ArtifactRefusal{"after", "preflight", why.empty() ? v.verdict : why}))
          << "the artifact: " << ce;
      ADD_FAILURE() << "the sitting is refused after its preflight: " << (why.empty() ? v.verdict : why)
                    << "; nothing is measured or fitted";
      return;
    }
  }
  // The largest measured single dispatch (a K = 1 point: one chunk, one dispatch), for the coordinator's read.
  std::string largest_name;
  std::uint64_t largest_median_ps = 0, largest_max_ns = 0;
  for (std::uint32_t pass = 0; pass < passes; ++pass)
    for (std::size_t i = 0; i < plan.size(); ++i) {
      const CalPoint& pt = plan[i];
      const CpuPoint& want = cpu[i];
      const std::string key = pt.shape + " " + pt.kind + " K" + std::to_string(want.chunks) + " g" +
                              std::to_string(pt.chunk_groups);
      if (pt.k ? capped_from.count(pt.shape) && pt.k >= capped_from.at(pt.shape) : capped.count(key) > 0) continue;
      const std::string name = key + " pass " + std::to_string(pass);
      const double setup_ms = set_up(i);
      const std::unique_ptr<Rig>& r = rigs[i];
      ASSERT_EQ(r->error, "") << name;
      ASSERT_EQ(r->extent, want.extent) << name << ": the instance's groups";
      ASSERT_EQ(r->chunks, want.chunks) << name << ": the instance's chunks";
      if (pt.k) ASSERT_EQ(r->chunks, pt.k) << name;
      if (!timed) {
        // Twice, so the recorded counts are seen equal across executions; each against the CPU's.
        std::vector<std::uint32_t> first;
        for (int e = 0; e < 2; ++e) {
          const check::RunExecution x = run_once(*r, name);
          ASSERT_EQ(x.error, "") << name;
          ASSERT_EQ(x.units.size(), 1u) << name;
          ASSERT_EQ(x.units[0].error, "") << name;
          const check::RunTime* run = the_run(x);
          ASSERT_TRUE(run) << name << ": not one run beside the empty pair";
          EXPECT_EQ(run->chunks, want.chunks) << name;
          EXPECT_EQ(run->units, want.extent) << name;
          ASSERT_TRUE(run->recorded) << name << ": a chunk's dispatches not counted";
          EXPECT_EQ(run->declared_dispatches, form_dispatches(ResolveForm::Fused)) << name;
          EXPECT_EQ(run->chunk_dispatches, want.chunk_dispatches) << name << ": recorded against the CPU's";
          for (std::uint32_t n : run->chunk_dispatches) EXPECT_EQ(n, run->declared_dispatches) << name << ": recorded != declared";
          EXPECT_EQ(column_values(run->columns), want.run) << name << ": run-sum columns against the CPU's";
          if (e == 0) first = run->chunk_dispatches;
          else EXPECT_EQ(run->chunk_dispatches, first) << name << ": recorded counts differ across executions";
        }
        if (want.chunks == 1) {
          one_dispatch_k1 += want.chunk_dispatches[0] == 1;
          mixed_k1 += want.work.simple.groups && want.work.complex.groups;
        }
        rigs[i].reset();  // validated: one pass, nothing to reuse
        continue;
      }
      Rig& rr = *r;
      const std::function<check::RunExecution()> once = [&]() { return run_once(rr, name); };
      const auto t_exec = Clock::now();
      check::SweepPoint p = check::measure_point(*d, once, want.extent, want.chunks, pass,
                                                 check::PointShape{pt.shape, pt.growing, check::RunGranularity::Pass, selected});
      const double executions_ms = since(t_exec) * 1000;
      executions_s += executions_ms / 1000;
      EXPECT_EQ(p.refusal, "") << name << ": a point not measured";
      EXPECT_EQ(column_values(p.columns), want.run) << name << ": run-sum columns against the CPU's";
      EXPECT_EQ(p.chunk_dispatches, want.chunk_dispatches) << name;
      if (want.chunks == 1 && !p.chunk_dispatches.empty())
        one_dispatch_k1 += p.chunk_dispatches[0] == 1, mixed_k1 += want.work.simple.groups && want.work.complex.groups;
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
      std::printf("{\"calibrate\": \"point\", \"pass\": %u, \"class\": \"%s\", \"executor\": \"%s\", \"validation\": \"%s\", "
                  "\"diagnostic\": %s, \"eligible\": %s, \"device\": \"%s\", \"shape\": \"%s\", \"kind\": \"%s\", "
                  "\"pattern\": \"%s\", \"n\": %u, \"width\": %d, \"size\": \"%ux%u\", \"chunk_groups\": %llu, "
                  "\"growing\": %s, \"extent\": %llu, \"chunks\": %u, \"declared_dispatches\": %u, "
                  "\"chunk_dispatches\": [%s], \"depth\": [%llu, %llu], \"columns\": {",
                  pass, cls, tk::executor().c_str(), validation.on() ? "on" : "off", diagnostic ? "true" : "false",
                  p.eligible ? "true" : "false", p.device.c_str(), pt.shape.c_str(), pt.kind.c_str(), pt.pattern.c_str(),
                  pt.n, pt.wide_w, pt.width, pt.height, (unsigned long long)pt.chunk_groups, pt.growing ? "true" : "false",
                  (unsigned long long)p.extent, p.chunks, p.declared_dispatches, joined32(p.chunk_dispatches).c_str(),
                  (unsigned long long)want.work.thread_commands, (unsigned long long)want.work.thread_data_words);
      for (std::size_t c = 0; c < p.columns.size(); ++c)
        std::printf("%s\"%s\": %llu", c ? ", " : "", p.columns[c].first.c_str(), (unsigned long long)p.columns[c].second);
      std::printf("}, \"chunk_columns\": [");
      for (std::size_t c = 0; c < p.chunk_columns.size(); ++c) std::printf("%s[%s]", c ? ", " : "", joined(p.chunk_columns[c]).c_str());
      std::printf("], \"brackets\": %u, \"empty_brackets\": %zu, \"estimate_ps\": %llu, \"median_ps\": %s, \"empty_median_ps\": %s, "
                  "\"chunk_ps\": %llu, \"samples_ns\": [%s], \"empty_samples_ns\": [%s], \"commits\": %u, \"refusal\": \"%s\", "
                  "\"setup_ms\": %.1f, \"executions_ms\": %.1f}\n",
                  p.brackets, p.empty_samples_ns.size(), (unsigned long long)p.estimate_ps, opt(p.median_ps).c_str(), opt(p.empty_median_ps).c_str(),
                  (unsigned long long)chunk_ps, joined(p.samples_ns).c_str(), joined(p.empty_samples_ns).c_str(),
                  awake ? kAwakeCommits : kCommits, p.refusal.c_str(), setup_ms, executions_ms);
      std::fflush(stdout);
      if (chunk_ps > kChunkCapPs) {
        EXPECT_EQ(pass, 0u) << name << ": over the cap in a later pass than the first, which kept it";
        if (pt.k) capped_from[pt.shape] = pt.k;
        else capped.insert(key);
        std::printf("{\"calibrate\": \"over_cap\", \"pass\": %u, \"shape\": \"%s\", \"k\": %u, \"chunk_ps\": %llu}\n",
                    pass, (pt.k ? pt.shape : key).c_str(), pt.k, (unsigned long long)chunk_ps);
        continue;
      }
      if (artifact.is_open()) {
        std::string e;
        EXPECT_TRUE(artifact.add(p, &e)) << name << ": the artifact: " << e;
      }
      points.push_back(std::move(p));
    }
  // The seal: no GPU work between the last sweep point and the artifact's end line; everything after it appends.
  if (artifact.is_open()) {
    std::string e;
    EXPECT_TRUE(artifact.close(&e)) << "the artifact: " << e;
    ended = true;
    // It holds the judged points alone, as measured, in order: none of the warm-up's or the preflight's executions.
    const std::optional<check::CalibrationArtifact> back = check::read_calibration_artifact(artifact_path, &e);
    ASSERT_TRUE(back) << artifact_path << ": " << e;
    ASSERT_EQ(back->points.size(), points.size()) << "the artifact holds a point that is not a judged one (a warm-up round?)";
    for (std::size_t j = 0; j < points.size(); ++j)
      EXPECT_TRUE(back->points[j].shape == points[j].shape && back->points[j].pass == points[j].pass &&
                  back->points[j].chunks == points[j].chunks && back->points[j].samples_ns == points[j].samples_ns)
          << "artifact point " << j << " (" << back->points[j].shape << ") is not judged point " << j;
    std::printf("{\"calibrate\": \"artifact_points\", \"points\": %zu, \"judged\": %zu, \"warm_up_rounds\": %zu}\n",
                back->points.size(), points.size(), warm_rounds);
  }
  ASSERT_GT(one_dispatch_k1, 0u) << "no K = 1 run recording one dispatch: the single check has nothing to read";
  ASSERT_GT(mixed_k1, 0u) << "no mixed frame whole (K = 1, both lists in its one dispatch)";
  if (timed) {
    report_handovers();
    char line[512];
    std::snprintf(line, sizeof line, "{\"calibrate\": \"largest_single_dispatch\", \"point\": \"%s\", \"median_ns\": %.3f, "
                  "\"max_ns\": %llu, \"judged\": false}",
                  largest_name.c_str(), double(largest_median_ps) / 1000, (unsigned long long)largest_max_ns);
    note(line);
    // The comparison arm (the coordinator's condition, report only, never fitted): the fused form against the separate
    // form's two pipelines (ResolveForm::Separate) at a simple-only chunk, a complex-only chunk and a straddling one (a mixed
    // frame whole), interleaved round by round, each round one measured point of each form (1 + 7 executions behind
    // the filler) under the same stand-in cut.
    {
      Options so = sweep_costs();
      so.form = ResolveForm::Separate;
      const auto sreg = harness_registry(so);
      std::string we;
      const auto swarmed = graph::Pipelines::warm(*sreg, *d, nullptr, &we);
      ASSERT_TRUE(swarmed) << we;
      constexpr std::uint32_t kRounds = 3;
      // One pair: the fused rig against a separate rig of the same frame and cut, interleaved over kRounds rounds.
      // Each measured round must be what the pair claims: its chunks and each chunk's recorded dispatches as the CPU
      // expects them under that form (cpu_point), and a boundary frame one chunk over both lists, 1 dispatch fused and 2
      // separate.
      const auto run_pair = [&](const std::string& shape, const CalPoint& pt, const CpuPoint& want, Rig& fused,
                                bool boundary = false) {
        const char* lists = want.work.simple.groups && want.work.complex.groups ? "straddling"
                            : want.work.complex.groups                           ? "complex-only"
                                                                                 : "simple-only";
        const CpuPoint want_separate = cpu_point(pt, ResolveForm::Separate);
        ASSERT_EQ(want_separate.error, "") << shape << " (separate)";
        if (boundary) {
          EXPECT_STREQ(lists, "straddling") << shape;
          EXPECT_EQ(want.chunks, 1u) << shape;
          EXPECT_EQ(want.chunk_dispatches, std::vector<std::uint32_t>{1}) << shape;
          EXPECT_EQ(want_separate.chunk_dispatches, std::vector<std::uint32_t>{2}) << shape;
        }
        const auto separate = rig(*d, sreg, swarmed, pattern(pt.pattern, pt.n, pt.width, pt.height), kNoResources, 1,
                                  pt.width, pt.height, pt.wide_w, {{"dispatch_ns", pt.chunk_groups * kSweepUnitPs / 1000}},
                                  awake != nullptr);
        ASSERT_EQ(separate->error, "") << shape << " (separate)";
        std::vector<double> medians[2];
        for (std::uint32_t round = 0; round < kRounds; ++round)
          for (int f = 0; f < 2; ++f) {
            Rig& rr = f == 0 ? fused : *separate;
            const std::string name = shape + (f == 0 ? " fused" : " separate") + " round " + std::to_string(round);
            const std::function<check::RunExecution()> once = [&]() { return run_once(rr, name); };
            const check::SweepPoint p = check::measure_point(*d, once, want.extent, want.chunks, 0,
                                                             check::PointShape{pt.shape, false, check::RunGranularity::Pass, selected});
            EXPECT_EQ(p.refusal, "") << name;
            EXPECT_EQ(p.chunks, (f == 0 ? want : want_separate).chunks) << name;
            EXPECT_EQ(p.chunk_dispatches, (f == 0 ? want : want_separate).chunk_dispatches) << name << ": recorded dispatches";
            if (p.median_ps) medians[f].push_back(double(*p.median_ps));
            note("{\"calibrate\": \"form_pair\", \"shape\": \"" + shape + "\", \"lists\": \"" + lists +
                 "\", \"form\": \"" + (f == 0 ? "fused" : "separate") + "\", \"round\": " + std::to_string(round) +
                 ", \"chunks\": " + std::to_string(p.chunks) + ", \"dispatches\": [" + joined32(p.chunk_dispatches) +
                 "], \"median_ps\": " + opt(p.median_ps) + ", \"empty_median_ps\": " + opt(p.empty_median_ps) +
                 ", \"samples_ns\": [" + joined(p.samples_ns) + "], \"fitted\": false}");
          }
        const auto mid = [](std::vector<double> v) {
          std::sort(v.begin(), v.end());
          return v.empty() ? 0.0 : v[v.size() / 2];
        };
        char line[512];
        std::snprintf(line, sizeof line, "{\"calibrate\": \"form_pair_summary\", \"shape\": \"%s\", \"lists\": \"%s\", "
                      "\"groups\": %llu, \"rounds\": %u, \"fused_median_ns\": %.3f, \"separate_median_ns\": %.3f, "
                      "\"fused_over_separate\": %.4f, \"fitted\": false}",
                      shape.c_str(), lists, (unsigned long long)want.extent, kRounds, mid(medians[0]) / 1000,
                      mid(medians[1]) / 1000, mid(medians[1]) > 0 ? mid(medians[0]) / mid(medians[1]) : 0.0);
        note(line);
      };
      for (const auto& [kind, shape] : {std::pair<std::string, std::string>{"depth", "depth.solid.n16.w64.g64"},
                                        {"depth", "depth.crossing_full.n16.w64.g64"},
                                        {"mixed-whole", "mixed.mixed.n8.w64.640x360"}}) {
        std::size_t i = 0;
        while (i < plan.size() && !(plan[i].shape == shape && plan[i].kind == kind)) ++i;
        ASSERT_LT(i, plan.size()) << kind << " " << shape << ": not in the plan";
        set_up(i);
        ASSERT_EQ(rigs[i]->error, "") << shape;
        run_pair(shape, plan[i], cpu[i], *rigs[i]);
      }
      // The fused grid's row boundary (the coordinator's condition): a mixed frame, uncut, of exactly 65,535 groups (one
      // full row) and one just past it (two rows, compact), each fused against separate. Pair-only frames, never fitted.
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
        const auto fused = rig(*d, reg, warmed, pattern(pt.pattern, pt.n, pt.width, pt.height), kNoResources, 1, pt.width,
                               pt.height, pt.wide_w, {{"dispatch_ns", pt.chunk_groups * kSweepUnitPs / 1000}},
                               awake != nullptr);
        ASSERT_EQ(fused->error, "") << pt.shape;
        run_pair(pt.shape, pt, want, *fused, true);
      }
    }
    // The sitting's own fit is printed for the read; a row is committed only from pld-overlay2d-refit over the artifact,
    // and only where the artifact reads Calibrated (N3's typed verdicts, calibrate_io.h). The sweep verdict for "row" is
    // the sitting's: not measured (a trace or validated device, nothing eligible), the fit's own refusal, or the plan's
    // charge at the tight points (plan_charge.h); passed where none, the chain verdict owed (its job is N3's to export),
    // so a measured sitting that passes reads pending (4) here and ChainOwed (6) once check.sh's guard clearance follows
    // its quiet after-read, never Calibrated.
    const bool measured = !diagnostic && !validation.on() && d->facts().timestamps;
    // A recorded GTest failure before the verdict (::testing::Test::HasFailure) refuses it too; a failure after it fails
    // the battery, so check.sh never clears the artifact (pending). Each fit is printed held to the standing its
    // artifact will read (the sitting's own: chain owed at best), so no Calibrated initializer is ever printed here.
    for (const check::NamedSpec& n : specs) {
      const check::CostCalibration c = check::calibrate_cost(points, n.spec);
      check::CostCalibration shown = c;
      if (n.name != "row") {
        hold_to_status(shown, {check::CalibrationState::Refused, "a comparison fit, not the artifact's publishable fit"});
        print_overlay_fit("calibrate", n.name, shown);
        continue;
      }
      std::string sweep_failure;
      if (!measured) sweep_failure = "not measured";
      else if (::testing::Test::HasFailure()) sweep_failure = "a test failure was recorded before the verdict";
      else if (c.provenance != graph::Cost::Provenance::Calibrated) sweep_failure = c.refusal.empty() ? "no calibrated fit" : c.refusal;
      else sweep_failure = plan_charge_failure(print_plan_charges("calibrate", *d, c, points, plan, cpu), c.charges.size());
      if (sweep_failure.empty()) hold_to_status(shown, {check::CalibrationState::ChainOwed, ""});
      else hold_to_status(shown, {check::CalibrationState::Refused, "sweep: " + sweep_failure});
      print_overlay_fit("calibrate", n.name, shown);
      std::printf("{\"calibrate\": \"sweep_verdict\", \"fit\": \"row\", \"status\": \"%s\", \"reason\": \"%s\", "
                  "\"chain\": \"owed\"}\n", sweep_failure.empty() ? "passed" : "refused", sweep_failure.c_str());
      if (ended) {
        std::string e;
        EXPECT_TRUE(artifact.verdict(n.name, c.envelope, sweep_failure, std::nullopt, &e)) << "the artifact's verdict: " << e;
        const check::CalibrationStatus s = check::calibration_status(artifact_path);
        std::printf("{\"calibrate\": \"artifact_status\", \"line\": \"%s\"}\n", s.line().c_str());
        EXPECT_NE(s.state, check::CalibrationState::Calibrated) << "a sitting's own artifact never reads Calibrated: the chain is owed";
      }
      // A measured sitting whose verdict refused fails (its battery exits non-zero, so check.sh's quiet after-read takes
      // N3's refusal-only clearance, exposing the refusal as refused, 3).
      if (measured) EXPECT_EQ(sweep_failure, "") << "the sitting's sweep verdict refused";
    }
  }
  pairs();
  std::printf("{\"calibrate\": \"%s\", \"class\": \"%s\", \"executor\": \"%s\", \"validation\": \"%s\", \"diagnostic\": %s, "
              "\"passes\": %u, \"plan_points\": %zu, \"points\": %zu, \"capped\": %zu, \"one_dispatch_k1\": %llu, "
              "\"mixed_k1\": %llu, \"max_commits\": %llu, \"device_commits\": [%llu, %llu], \"device_reports\": %llu, "
              "\"keep_awake\": %s, \"timestamps\": %s, \"setup_seconds\": %.1f, "
              "\"execution_seconds\": %.1f, \"warm_up_rounds\": %zu, \"warm_up_settled\": %s, \"warm_up_seconds\": %.1f, "
              "\"seconds\": %.1f}\n",
              timed ? "timed-summary" : "validated-summary", cls, tk::executor().c_str(), validation.on() ? "on" : "off",
              diagnostic ? "true" : "false", passes, plan.size(), points.size(), capped.size() + capped_from.size(),
              (unsigned long long)one_dispatch_k1, (unsigned long long)mixed_k1, (unsigned long long)max_commits,
              (unsigned long long)(device_reports ? device_commits_min : 0), (unsigned long long)device_commits_max,
              (unsigned long long)device_reports, awake ? "true" : "false", d->facts().timestamps ? "true" : "false", setup_s, executions_s, warm_rounds,
              warm_settled ? "true" : "false", warm_up_s, since(start));
  std::fflush(stdout);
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
        EXPECT_EQ(x.units[0].commits, std::vector<std::uint32_t>{awake ? kAwakeCommits : kCommits}) << name;
        if (committed) EXPECT_EQ(*committed, awake ? kAwakeCommits : kCommits) << name << ": Metal's own count";
        for (std::uint32_t c : x.units[0].commits) max_commits = std::max<std::uint64_t>(max_commits, c);
        if (committed) max_commits = std::max<std::uint64_t>(max_commits, *committed);
        ASSERT_TRUE(the_run(x)) << name << ": not one resolve run beside the empty pair";
        EXPECT_EQ(x.units[0].unanswered, 0u) << name << ": the device did not answer a bracket";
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
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(Overlay2dJudge, Validated) { judge(false); }
TEST(Overlay2dJudge, Timed) { judge(true); }

}  // namespace
}  // namespace palladion::render::overlay2d::test
