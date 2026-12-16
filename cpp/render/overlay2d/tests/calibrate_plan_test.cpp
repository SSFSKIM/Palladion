// The calibration sitting's plan on the CPU (calibrate_plan.h): what N3's calibrate_cost needs of it, checked before
// any device runs, and the judge's run-level bound rule.
#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <sys/wait.h>
#include <unistd.h>

#include "calibrate_fit.h"
#include "calibrate_plan.h"
#include "palladion/graph/check/calibrate.h"
#include "palladion/gpu/trace.h"
#include "plan_charge.h"

namespace palladion::render::overlay2d::test {
namespace {

struct Planned {
  CalPoint point;
  CpuPoint cpu;
  double build_ms = 0;  // its strips built on this CPU (the sweep's setup builds them once a point)
};
const std::vector<Planned>& planned() {
  static const std::vector<Planned> all = [] {
    std::vector<Planned> v;
    for (const CalPoint& p : calibration_plan()) {
      const auto t0 = std::chrono::steady_clock::now();
      CpuPoint c = cpu_point(p);
      v.push_back({p, std::move(c),
                   std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()});
    }
    return v;
  }();
  return all;
}

// Each growing shape is a chunk of fixed content repeated K times: the frame holds K x g groups, cut into K chunks of
// g, every chunk's charged columns the same and recorded as one dispatch (one list), at three K or more.
TEST(Overlay2dCalibratePlan, EveryGrowingShapeTilesFixedContentAtThreeKs) {
  std::map<std::string, std::set<std::uint32_t>> ks;
  for (const Planned& p : planned()) {
    if (!p.point.k || (p.point.kind != "grow" && p.point.kind != "tiled")) continue;
    const std::string at = p.point.shape + " K" + std::to_string(p.point.k);
    ASSERT_EQ(p.cpu.error, "") << at;
    ks[p.point.shape].insert(p.point.k);
    EXPECT_EQ(p.cpu.extent, std::uint64_t(p.point.k) * p.point.chunk_groups) << at << ": groups";
    EXPECT_EQ(p.cpu.chunks, p.point.k) << at;
    for (std::size_t c = 0; c < p.cpu.chunks; ++c) {
      EXPECT_EQ(p.cpu.chunk_dispatches[c], 1u) << at << " chunk " << c << ": not one list";
      EXPECT_EQ(p.cpu.chunk_columns[c], p.cpu.chunk_columns[0]) << at << " chunk " << c << ": not the same content";
    }
    // Every group alike: the totals are the groups times the heaviest group's.
    const ListWork& l = p.cpu.work.simple.groups ? p.cpu.work.simple : p.cpu.work.complex;
    EXPECT_EQ(l.commands, std::uint64_t(l.groups) * l.worst_commands) << at;
    EXPECT_EQ(l.data_words, std::uint64_t(l.groups) * l.worst_data_words) << at;
  }
  EXPECT_GE(ks.size(), 12u);
  std::size_t readers = 0;
  for (const Planned& p : planned()) readers += p.point.growing && p.point.k == 1;
  EXPECT_GE(readers, 5u) << "shapes whose intercept reads B";
  for (const auto& [shape, k] : ks) EXPECT_GE(k.size(), 3u) << shape;
}

// calibrate_cost's single check: the per-dispatch terms (fixed, both depths) stay Provisional, and the Cost with
// them, without K = 1 runs recording one dispatch. Under the fused form every chunk records exactly its declared one,
// a chunk across the lists too; the K = 1 runs exist on each list at several depths, on crossing at several n, and on a
// mixed frame whole (both lists in its one dispatch).
TEST(Overlay2dCalibratePlan, OneDispatchRunsCoverBothListsAtSeveralDepths) {
  std::set<std::pair<std::uint64_t, std::uint64_t>> simple, complex;
  std::set<std::uint32_t> crossing;
  bool whole_mixed = false;
  for (const Planned& p : planned()) {
    ASSERT_EQ(p.cpu.error, "") << p.point.shape;
    if (p.point.pattern == "crossing_full") crossing.insert(p.point.n);
    for (std::uint32_t n : p.cpu.chunk_dispatches) EXPECT_EQ(n, 1u) << p.point.shape << ": not the declared 1";
    if (p.cpu.chunks != 1) continue;
    whole_mixed |= p.point.kind == "mixed-whole" && p.cpu.work.simple.groups && p.cpu.work.complex.groups;
    if (p.cpu.chunk_dispatches[0] != 1 || (p.cpu.work.simple.groups && p.cpu.work.complex.groups)) continue;
    const std::pair depth{p.cpu.work.thread_commands, p.cpu.work.thread_data_words};
    (p.cpu.work.complex.groups ? complex : simple).insert(depth);
  }
  std::printf("{\"one_dispatch_depths\": {\"simple\": %zu, \"complex\": %zu}, \"crossing_n\": %zu}\n", simple.size(),
              complex.size(), crossing.size());
  EXPECT_GE(simple.size(), 3u) << "one-dispatch K = 1 runs on the simple list";
  EXPECT_GE(complex.size(), 3u) << "one-dispatch K = 1 runs on the complex list";
  EXPECT_GE(crossing.size(), 3u) << "crossing at several n";
  EXPECT_TRUE(whole_mixed) << "a mixed frame whole (K = 1, both lists in one dispatch)";
}

// Each fitted term's column varies independently over the sitting: the run-sum columns have full rank, over every
// point and over the growing shapes alone, and dropping any one point kind leaves it whole except where that kind is
// what separates a term.
TEST(Overlay2dCalibratePlan, TheRunSumColumnsHaveFullRank) {
  const std::size_t terms = calibration_terms().size();
  std::vector<std::vector<std::uint64_t>> all, growing;
  for (const Planned& p : planned()) {
    ASSERT_EQ(p.cpu.error, "") << p.point.shape;
    all.push_back(p.cpu.run);
    if (p.point.kind == "grow" || p.point.kind == "tiled") growing.push_back(p.cpu.run);
    std::string cols;
    for (std::size_t j = 0; j < terms; ++j)
      cols += (j ? ", " : "") + ("\"" + calibration_terms()[j] + "\": ") + std::to_string(p.cpu.run[j]);
    std::printf("{\"plan\": \"%s\", \"kind\": \"%s\", \"size\": \"%ux%u\", \"chunk_groups\": %llu, \"chunks\": %u, "
                "\"lists\": \"%s%s\", \"depth\": [%llu, %llu], \"dispatches\": %u, \"build_ms\": %.1f, %s}\n",
                p.point.shape.c_str(), p.point.kind.c_str(), p.point.width, p.point.height,
                (unsigned long long)p.point.chunk_groups, p.cpu.chunks, p.cpu.work.simple.groups ? "S" : "",
                p.cpu.work.complex.groups ? "C" : "", (unsigned long long)p.cpu.work.thread_commands,
                (unsigned long long)p.cpu.work.thread_data_words, unsigned(p.cpu.run[0]), p.build_ms, cols.c_str());
  }
  EXPECT_EQ(column_rank(all), terms);
  EXPECT_EQ(column_rank(growing), terms);
  // Each term on its own leaves the rest short: no column is in the span of the others.
  for (std::size_t drop = 0; drop < terms; ++drop) {
    std::vector<std::vector<std::uint64_t>> rest;
    for (const auto& r : all) {
      std::vector<std::uint64_t> x;
      for (std::size_t j = 0; j < terms; ++j)
        if (j != drop) x.push_back(r[j]);
      rest.push_back(x);
    }
    EXPECT_EQ(column_rank(rest), terms - 1) << calibration_terms()[drop];
  }
  std::printf("{\"rank\": %zu, \"rank_growing\": %zu, \"terms\": %zu, \"points\": %zu}\n", column_rank(all),
              column_rank(growing), terms, all.size());
}

// The fixed term is identified apart from the volume terms where it is most of a run: growing shapes of a few groups a
// chunk (single charges it once, a run once a dispatch), on both lists, besides the shape of one.
TEST(Overlay2dCalibratePlan, SmallChunksIdentifyTheFixedTerm) {
  std::set<std::string> simple, complex;
  for (const Planned& p : planned()) {
    if (!p.point.growing || p.point.chunk_groups > 4) continue;
    (p.cpu.work.complex.groups ? complex : simple).insert(p.point.shape);
  }
  EXPECT_GE(simple.size(), 2u);
  EXPECT_GE(complex.size(), 2u);
  // Among them the per-dispatch columns (fixed and both depths, what single charges once) separate: a depth term
  // cannot stand in for the fixed one where every run's fixed share is largest. Over the whole sitting, fixed is in no
  // span of the other columns (TheRunSumColumnsHaveFullRank).
  std::vector<std::vector<std::uint64_t>> per_dispatch;
  const auto& t = calibration_terms();
  const auto col = [&](const std::string& name) { return std::size_t(std::find(t.begin(), t.end(), name) - t.begin()); };
  for (const Planned& p : planned())
    if (p.point.growing && p.point.chunk_groups <= 4)
      per_dispatch.push_back({p.cpu.run[col("fixed")], p.cpu.run[col(kDepthThreadCommands)],
                              p.cpu.run[col(kDepthThreadDataWords)]});
  EXPECT_EQ(column_rank(per_dispatch), 3u);
}

// The plan's points as measure_point hands them to calibrate_cost, two passes, eligible (an unvalidated apple_tile
// hardware measurement), their samples left for the sitting to fill (plan_recovery, or the refit's round trip).
std::vector<graph::check::SweepPoint> plan_points(const std::string& run_id = "synthetic") {
  namespace check = graph::check;
  const auto& names = calibration_terms();
  std::vector<check::SweepPoint> points;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (const Planned& pl : planned()) {
      check::SweepPoint p;
      p.shape = pl.point.shape;
      p.growing = pl.point.growing;
      p.granularity = check::RunGranularity::Pass;
      p.extent = pl.cpu.extent;
      p.chunks = pl.cpu.chunks;
      p.chunk_units = p.growing ? pl.point.chunk_groups : 0;
      p.pass = pass;
      for (std::size_t j = 0; j < names.size(); ++j) p.columns.push_back({names[j], pl.cpu.run[j]});
      p.per_dispatch_columns = {"fixed", kDepthThreadCommands, kDepthThreadDataWords};
      p.chunk_dispatches = pl.cpu.chunk_dispatches;
      p.declared_dispatches = form_dispatches(ResolveForm::Fused);
      p.chunk_columns = pl.cpu.chunk_single;
      p.eligible = true;
      p.device_class = gpu::DeviceClass::AppleTile;
      p.device = "apple_tile hardware, validation off (synthetic, run " + run_id + ")";
      p.executor = "hardware";
      p.validated = false;
      p.timestamps = true;
      points.push_back(std::move(p));
    }
  return points;
}

// The plan's synthetic recovery (binding on every calibration sweep, before it meets a device): a known row goes in over
// the plan's own points and counts (N3's plan_recovery), and each term of the fitted row as production would take it
// (after the headroom, rounded up) comes out at or above its truth and within a factor of it stated here. A term that
// cannot is not Calibrated by this plan.
//
// The truth, picoseconds per unit of each column (fixed, unit, commands, data words, depth commands, depth words): the
// order of the mini's figures (about 5 us a dispatch, tens of ns a group, a deep thread's command 0.6 us), each a whole
// number of ns over every point's columns (data words come in fours), so the noise-free targets are exact; B, 6 us.
const std::vector<double> kTruth{5e6, 3e4, 5e3, 250, 6e5, 4e6};
constexpr std::uint64_t kSyntheticB = 6000;
// The factor each term's committed figure may stand above its truth on perturbed targets: the headroom, and what the
// perturbation moves a term the plan determines less tightly. Fixed is the least tightly determined (a run pays it once a
// dispatch beside the volume terms; the K = 1 runs at one volume and every depth pin it): 1.6. Every other term: 1.25.
const std::map<std::string, double> kRecoveryFactor{{"fixed", 1.6},
                                                    {"unit", 1.25},
                                                    {kCommands, 1.25},
                                                    {kDataWords, 1.25},
                                                    {kDepthThreadCommands, 1.25},
                                                    {kDepthThreadDataWords, 1.25}};

graph::check::SyntheticSitting sitting() {
  graph::check::SyntheticSitting s;
  for (std::size_t j = 0; j < kTruth.size(); ++j) s.truth_ps[calibration_terms()[j]] = kTruth[j];
  s.bracket_ns = kSyntheticB;
  return s;
}

graph::check::PlanRecovery recover(const graph::check::SyntheticSitting& s) {
  const std::vector<graph::check::SweepPoint> points = plan_points();
  return graph::check::plan_recovery(points, overlay_calibration_spec("synthetic", gpu::DeviceClass::AppleTile), s, 1.6);
}

void expect_calibrated(const graph::check::CostCalibration& c) {
  namespace check = graph::check;
  EXPECT_EQ(c.refusal, "");
  EXPECT_EQ(c.provenance, graph::Cost::Provenance::Calibrated);
  for (const check::TermFit& t : c.fit) EXPECT_TRUE(t.calibrated) << t.name << ": " << t.note;
  for (std::uint32_t pass : {0u, 1u}) {
    ASSERT_TRUE(c.single_forms.count(pass)) << pass;
    EXPECT_EQ(c.single_forms.at(pass), check::SingleForm::OneDispatchRun) << pass;
  }
}

void print_recovery(const char* what, const graph::check::PlanRecovery& r) {
  const graph::check::CostCalibration& c = r.fit;
  std::printf("{\"recovery\": \"%s\", \"B_ns\": %llu, \"B_source\": \"%s\", \"overcharge_ns\": %llu, \"empty_median_ns\": %s, "
              "\"pooled_empty_median_ns\": %llu, \"slack\": %.4f, \"refusal\": \"%s\"}\n", what,
              (unsigned long long)c.bracket_ns, c.bracket_source.c_str(), (unsigned long long)c.bracket_overcharge_ns,
              c.empty_median_ns ? std::to_string(*c.empty_median_ns).c_str() : "null",
              (unsigned long long)c.pooled_empty_median_ns, c.slack, c.refusal.c_str());
  for (const graph::check::SweptRange& sr : c.swept)
    std::printf("{\"recovery\": \"%s\", \"swept\": \"%s\", \"per\": \"%s\", \"min\": %llu, \"max\": %llu}\n", what,
                sr.name.c_str(), sr.per_dispatch ? "dispatch" : "chunk", (unsigned long long)sr.min,
                (unsigned long long)sr.max);
  std::printf("{\"recovery\": \"%s\", \"tight\": %zu}\n", what, c.tight.size());
  for (const graph::check::BracketReading& b : c.intercepts)
    std::printf("{\"recovery\": \"%s\", \"intercept\": \"%s\", \"pass\": %u, \"ns\": %.1f, \"se_ns\": %.2f, "
                "\"qualified\": %s}\n", what, b.shape.c_str(), b.pass, b.intercept_ns, b.se_ns,
                b.qualified ? "true" : "false");
  for (std::size_t j = 0; j < r.terms.size(); ++j)
    std::printf("{\"recovery\": \"%s\", \"term\": \"%s\", \"truth_ps\": %.6g, \"fitted_ps\": %.6g, \"committed_fs\": %llu, "
                "\"raised_from_ps\": %s, \"ratio\": %.5f, \"factor\": %.2f, \"rounding\": %s}\n",
                what, r.terms[j].name.c_str(), r.terms[j].truth_ps, c.fit[j].fitted_ps,
                (unsigned long long)r.terms[j].final_fs,
                c.fit[j].raised_from_ps ? std::to_string(*c.fit[j].raised_from_ps).c_str() : "null", r.terms[j].ratio,
                kRecoveryFactor.at(r.terms[j].name),
                c.fit[j].rounding ? std::to_string(*c.fit[j].rounding).c_str() : "null");
}

// Each term's committed figure at or above its truth and within its stated factor.
void expect_recovered(const graph::check::PlanRecovery& r) {
  ASSERT_EQ(r.terms.size(), kTruth.size());
  for (const graph::check::TermRecovery& t : r.terms) {
    EXPECT_GE(t.ratio, 1.0) << t.name << ": committed under its truth";
    EXPECT_LE(t.ratio, kRecoveryFactor.at(t.name)) << t.name << ": committed past its stated factor";
  }
}

// Noise-free: both passes the true row's figure exactly, B exactly. Full rank and every target tight at the truth make
// it the envelope's unique optimum: each fitted term is its truth, the committed row exactly truth x 1.1 rounded up.
TEST(Overlay2dCalibratePlan, NoiseFreeSyntheticTimesRecoverTheRowExactly) {
  for (const graph::check::SweepPoint& p : plan_points()) {
    std::uint64_t ps = 0;
    for (std::size_t j = 0; j < kTruth.size(); ++j) ps += std::uint64_t(kTruth[j]) * p.columns[j].second;
    EXPECT_EQ(ps % 1000, 0u) << p.shape << ": the truth's figure is not whole ns";
  }
  const graph::check::PlanRecovery r = recover(sitting());
  print_recovery("noise-free", r);
  expect_calibrated(r.fit);
  EXPECT_EQ(r.fit.bracket_ns, kSyntheticB) << r.fit.bracket_source;
  for (std::size_t j = 0; j < r.fit.fit.size(); ++j) {
    // The fitted figure is the exact optimum read as a double (a ratio to a double's precision): its truth to 1e-12.
    EXPECT_NEAR(r.fit.fit[j].fitted_ps / kTruth[j], 1.0, 1e-12) << r.fit.fit[j].name;
    // Committed in femtoseconds, rounded up only to a whole femtosecond: the truth x 1.1 exactly at these figures.
    EXPECT_EQ(r.terms[j].final_fs, std::uint64_t(std::ceil(kTruth[j] * 1100 - 1e-6))) << r.terms[j].name;
  }
}

// Perturbed as a sitting is: the second pass's work 1% slow, the empty bracket a nanosecond off B, every median in whole
// ns, B read by the fit.
TEST(Overlay2dCalibratePlan, PerturbedSyntheticTimesRecoverEveryTermWithinItsFactor) {
  graph::check::SyntheticSitting s = sitting();
  s.pass_scale = {1.0, 1.01};
  s.empty_offset_ns = 1;
  const graph::check::PlanRecovery r = recover(s);
  print_recovery("perturbed", r);
  expect_calibrated(r.fit);
  expect_recovered(r);
}

// Noisy: besides the perturbation, each point's work within 2% either way, over three fixed seeds; B read by the fit
// from the tiny-chunk shapes, not refused.
TEST(Overlay2dCalibratePlan, NoisySyntheticTimesRecoverEveryTermWithinItsFactor) {
  for (std::uint32_t seed : {1u, 2u, 3u}) {
    graph::check::SyntheticSitting s = sitting();
    s.pass_scale = {1.0, 1.01};
    s.empty_offset_ns = 1;
    s.point_noise = 0.02;
    s.seed = seed;
    const graph::check::PlanRecovery r = recover(s);
    print_recovery(("noisy seed " + std::to_string(seed)).c_str(), r);
    expect_calibrated(r.fit);
    expect_recovered(r);
  }
}

// The refit's round trip, through the tool itself (pld-overlay2d-refit): a sitting's artifact written under the shared
// specs refits to the sitting's own fit, term for term; a spec rebuilt otherwise, an unreadable artifact and every kind
// of point that is not an unvalidated apple_tile hardware measurement are refused by name with the tool's exit codes.
std::vector<graph::check::SweepPoint> synthetic_sitting_points(const std::string& run_id) {
  std::vector<graph::check::SweepPoint> points = plan_points(run_id);
  const graph::check::SyntheticSitting s = sitting();
  for (graph::check::SweepPoint& p : points) {
    long double ps = 0;
    for (std::size_t j = 0; j < kTruth.size(); ++j) ps += (long double)kTruth[j] * (long double)p.columns[j].second;
    p.samples_ns.assign(graph::check::kTimingRepeats, std::uint64_t(std::llround(double(ps) / 1000.0)) + s.bracket_ns);
    p.median_ps = graph::check::median_of_ns(p.samples_ns);
    p.empty_samples_ns.assign(graph::check::kTimingRepeats, s.bracket_ns);
    p.empty_median_ps = graph::check::median_of_ns(p.empty_samples_ns);
  }
  return points;
}

struct ToolRun {
  int exit = -1;
  std::string out;
};
ToolRun run_refit(const std::string& path) {
  ToolRun r;
  const std::string cmd = std::string(PLD_OVERLAY2D_REFIT) + " '" + path + "' 2>&1";
  FILE* f = popen(cmd.c_str(), "r");
  if (!f) return r;
  char buf[4096];
  while (std::fgets(buf, sizeof buf, f)) r.out += buf;
  const int st = pclose(f);
  r.exit = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
  return r;
}

std::string temp_path(const std::string& name) {
  const char* t = std::getenv("TMPDIR");
  return std::string(t && *t ? t : "/tmp") + "/pld-overlay2d-refit-" + std::to_string(::getpid()) + "-" + name + ".txt";
}

/// The sitting's artifact as the sitting writes it (the real writer: its specs, each point, the seal, pending), and
/// where `sweep_failure` is given its sweep verdict for "row" over `row` (empty: passed), the chain owed unless
/// `chain_failure` is given (empty: passed, as a job that judged the chain too would write it); `clear`: then the
/// wrapper's guard clearance (clear_calibration_guard, as check.sh's graph-calibrate-refit --guard-clear writes it).
std::string write_sitting(const std::string& name, const std::vector<graph::check::NamedSpec>& specs,
                          const std::vector<graph::check::SweepPoint>& points, const graph::Cost* row,
                          std::optional<std::string> sweep_failure, std::optional<std::string> chain_failure = std::nullopt,
                          const std::optional<graph::check::ArtifactRefusal>& refusal = std::nullopt, bool clear = false) {
  namespace check = graph::check;
  const std::string path = temp_path(name);
  check::CalibrationArtifactWriter w;
  std::string e;
  EXPECT_TRUE(w.open(path, specs, &e)) << name << ": " << e;
  for (const check::SweepPoint& p : points) EXPECT_TRUE(w.add(p, &e)) << name << ": " << e;
  EXPECT_TRUE(w.note("{\"calibrate\": \"warm_up\", \"round\": 0}", &e)) << name << ": " << e;
  EXPECT_TRUE(w.close(&e, refusal)) << name << ": " << e;
  if (row && sweep_failure)
    EXPECT_TRUE(w.verdict("row", *row, *sweep_failure, chain_failure ? std::optional<std::string_view>(*chain_failure)
                                                                     : std::nullopt, &e))
        << name << ": " << e;
  if (clear) EXPECT_TRUE(check::clear_calibration_guard(path, false, &e)) << name << ": the clearance: " << e;
  return path;
}

/// graph-calibrate-refit --status <path>: its exit (the state) and its line.
ToolRun run_status(const std::string& path) {
  ToolRun r;
  const std::string cmd = std::string(PLD_GRAPH_CALIBRATE_REFIT) + " --status '" + path + "' 2>&1";
  FILE* f = popen(cmd.c_str(), "r");
  if (!f) return r;
  char buf[4096];
  while (std::fgets(buf, sizeof buf, f)) r.out += buf;
  const int st = pclose(f);
  r.exit = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
  return r;
}

// The refit of a checked artifact (both verdicts passed, as a job that judged the chain too writes them: it reads
// Calibrated, 0) is the sitting's own fit, term for term, and the tool prints the row.
TEST(Overlay2dCalibratePlan, TheRefitOfTheArtifactIsTheSittingsFit) {
  namespace check = graph::check;
  const std::string run = "roundtrip";
  const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile);
  const std::vector<check::SweepPoint> points = synthetic_sitting_points(run);
  const check::CostCalibration row = check::calibrate_cost(points, specs[0].spec);
  ASSERT_EQ(row.provenance, graph::Cost::Provenance::Calibrated) << row.refusal;
  const std::string path = write_sitting("ok", specs, points, &row.envelope, "", "", std::nullopt, true);
  EXPECT_EQ(check::calibration_status(path).state, check::CalibrationState::Calibrated) << check::calibration_status(path).line();
  std::string e;
  const auto a = check::read_calibration_artifact(path, &e);
  ASSERT_TRUE(a) << e;
  for (const check::NamedSpec& n : specs) {
    const check::CostCalibration sat = check::calibrate_cost(points, n.spec);
    const check::CostCalibration ref = check::refit_calibration(*a, n.name, n.spec);
    // The artifact's checked row is "row" (its first spec, the publishable fit): the comparison fit is never Calibrated.
    EXPECT_EQ(ref.provenance, n.name == "row" ? sat.provenance : graph::Cost::Provenance::Provisional) << n.name;
    EXPECT_EQ(ref.bracket_ns, sat.bracket_ns) << n.name;
    ASSERT_EQ(ref.fit.size(), sat.fit.size()) << n.name;
    for (std::size_t j = 0; j < sat.fit.size(); ++j) EXPECT_EQ(ref.fit[j].envelope_fs, sat.fit[j].envelope_fs) << n.name;
  }
  const ToolRun t = run_refit(path);
  EXPECT_EQ(t.exit, 0) << t.out;
  EXPECT_NE(t.out.find("\"refit\": \"fit\", \"fit\": \"row\", \"run_id\": \"roundtrip\""), std::string::npos) << t.out;
  EXPECT_NE(t.out.find("\"provenance\": \"calibrated\""), std::string::npos) << t.out;
  EXPECT_NE(t.out.find("static const graph::Cost apple{"), std::string::npos) << t.out;
  std::remove(path.c_str());
}

// The standing a sitting's artifact reads (N3's v3 typed verdicts), through both readers (calibration_status and
// graph-calibrate-refit --status) and the overlay's refit: the sitting's own path, eligible points through the real
// writer, closed pending (4), then the sweep verdict for "row" passed with the chain owed, reads pending (4) until the
// wrapper's guard clearance and chain owed (6) after it, the refit printing "fitted, chain verdict owed" and the row
// never Calibrated; pending, refused (a failed sweep verdict, the
// trace sitting's "not measured") and refused after the preflight (3) are each not Calibrated either; and a v2 artifact
// (130048's format) reads legacy (5) and still refits as a record.
TEST(Overlay2dCalibratePlan, TheArtifactsStandingIsReadAlikeAndOnlyCalibratedOffersTheRow) {
  namespace check = graph::check;
  using S = check::CalibrationState;
  const std::string run = "standing";
  const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile);
  ASSERT_EQ(specs.front().name, "row") << "the publishable fit is the artifact's first spec";
  const std::vector<check::SweepPoint> points = synthetic_sitting_points(run);
  const check::CostCalibration row = check::calibrate_cost(points, specs[0].spec);
  ASSERT_EQ(row.provenance, graph::Cost::Provenance::Calibrated) << row.refusal;
  const struct {
    const char* name;
    std::optional<std::string> sweep;
    std::optional<check::ArtifactRefusal> refusal;
    bool clear;
    S want;
    const char* refit_says;
  } cases[] = {
      {"pending", std::nullopt, std::nullopt, false, S::Pending, "status=pending"},
      // A passing verdict the wrapper never cleared (a failed battery, a refused after-read, an interrupted or a direct
      // run): pending, never chain owed.
      {"owed-uncleared", "", std::nullopt, false, S::Pending, "status=pending"},
      {"owed", "", std::nullopt, true, S::ChainOwed, "(fitted, chain verdict owed)"},
      {"not-measured", "not measured", std::nullopt, true, S::Refused, "status=refused"},
      {"preflight", std::nullopt, check::ArtifactRefusal{"after", "preflight", "work-spread"}, false, S::Refused,
       "refit refused: the sitting was refused after it measured (gpu-quiet preflight: work-spread)"},
  };
  for (const auto& c : cases) {
    const std::string path =
        write_sitting(c.name, specs, points, &row.envelope, c.sweep, std::nullopt, c.refusal, c.clear);
    const check::CalibrationStatus s = check::calibration_status(path);
    EXPECT_EQ(s.state, c.want) << c.name << ": " << s.line();
    const ToolRun st = run_status(path);
    EXPECT_EQ(st.exit, int(c.want)) << c.name << ": " << st.out;
    const ToolRun t = run_refit(path);
    EXPECT_EQ(t.exit, int(c.want)) << c.name << ": the refit exits with the standing: " << t.out;
    EXPECT_NE(t.out.find(c.refit_says), std::string::npos) << c.name << ": " << t.out;
    EXPECT_EQ(t.out.find("\"provenance\": \"calibrated\""), std::string::npos) << c.name << ": " << t.out;
    EXPECT_EQ(t.out.find("Provenance::Calibrated}"), std::string::npos) << c.name << ": " << t.out;
    if (c.want == S::ChainOwed) {
      EXPECT_EQ(t.exit, 6) << t.out;
      EXPECT_NE(t.out.find("fitted, chain verdict owed: not Calibrated, not offered"), std::string::npos) << t.out;
      EXPECT_NE(t.out.find("Provenance::Provisional};  // fitted, chain verdict owed"), std::string::npos) << t.out;
    }
    // The overlay's own hold: a fit of these points is never Calibrated from this standing.
    check::CostCalibration held = row;
    hold_to_status(held, s);
    EXPECT_NE(held.provenance, graph::Cost::Provenance::Calibrated) << c.name;
    std::remove(path.c_str());
  }
  {  // a failed battery's clearance (N3's refusal-only, after a quiet after-read): a refused verdict the job recorded is
     // pending (4) until it is exposed as refused (3); a passing one is never released by it and stays pending (4)
    std::string e;
    const std::string refused = write_sitting("refusal-only-refused", specs, points, &row.envelope, "not measured");
    EXPECT_EQ(check::calibration_status(refused).state, S::Pending) << check::calibration_status(refused).line();
    EXPECT_TRUE(check::clear_calibration_guard(refused, false, &e, true)) << e;
    EXPECT_EQ(check::calibration_status(refused).state, S::Refused) << check::calibration_status(refused).line();
    EXPECT_EQ(run_status(refused).exit, int(S::Refused));
    {
      std::ifstream in(refused);
      const std::string text((std::istreambuf_iterator<char>(in)), {});
      EXPECT_NE(text.find("\nguard-refusal scope=sweep "), std::string::npos) << "its own receipt, not a clearance";
      EXPECT_EQ(text.find("\nguard-clear "), std::string::npos) << text.substr(text.size() > 400 ? text.size() - 400 : 0);
    }
    const std::string passed = write_sitting("refusal-only-passed", specs, points, &row.envelope, "");
    EXPECT_FALSE(check::clear_calibration_guard(passed, false, &e, true)) << "a passing verdict is never released";
    EXPECT_EQ(check::calibration_status(passed).state, S::Pending) << check::calibration_status(passed).line();
    EXPECT_EQ(run_status(passed).exit, int(S::Pending));
    std::remove(refused.c_str());
    std::remove(passed.c_str());
  }
  {  // check.sh's AFTER refusal, appended past the verdict (the guard reads after the timed battery, even a failed
     // one): refused (3) through both readers, and the refit never fits it (exit 3)
    const std::string path = write_sitting("owed-then-refused", specs, points, &row.envelope, "");
    std::ofstream(path, std::ios::app)
        << "\n" << check::calibration_refused_line({"after", "R1", "a palladiond that is not this job's is alive"});
    EXPECT_EQ(check::calibration_status(path).state, S::Refused) << check::calibration_status(path).line();
    EXPECT_EQ(run_status(path).exit, int(S::Refused));
    const ToolRun t = run_refit(path);
    EXPECT_EQ(t.exit, 3) << t.out;
    std::remove(path.c_str());
  }
  {  // a v2 artifact (no seal, no verdict: 130048's): legacy (5), refitted as a record, its row not Calibrated
    const std::string path = temp_path("v2");
    std::string e;
    ASSERT_TRUE(check::write_calibration_artifact(path, specs, points, &e)) << e;
    std::string text;
    {
      std::ifstream in(path);
      text.assign(std::istreambuf_iterator<char>(in), {});
    }
    const std::string v3 = "palladion-calibration-artifact 3\n";
    ASSERT_EQ(text.rfind(v3, 0), 0u) << text.substr(0, 200);
    text.replace(0, v3.size(), "palladion-calibration-artifact 2\n");
    std::string kept;
    for (std::size_t from = 0; from < text.size();) {  // a v2 artifact carries no pending record and no verdict
      const std::size_t to = text.find('\n', from);
      const std::string line = text.substr(from, to == std::string::npos ? std::string::npos : to + 1 - from);
      from = to == std::string::npos ? text.size() : to + 1;
      if (line.rfind("pending ", 0) == 0 || line.rfind("verdict ", 0) == 0) continue;
      const std::size_t publish = line.find(" publish=");  // the run line's bound publishable fit is v3's
      const std::size_t after = publish == std::string::npos ? publish : line.find_first_of(" \n", publish + 1);
      kept += publish == std::string::npos ? line
                                           : line.substr(0, publish) + (after == std::string::npos ? "" : line.substr(after));
    }
    std::ofstream(path, std::ios::trunc) << kept;
    const check::CalibrationStatus s = check::calibration_status(path);
    EXPECT_EQ(s.state, S::Legacy) << s.line();
    EXPECT_EQ(run_status(path).exit, int(S::Legacy));
    const ToolRun t = run_refit(path);
    EXPECT_EQ(t.exit, 5) << t.out;
    EXPECT_NE(t.out.find("status=legacy"), std::string::npos) << t.out;
    EXPECT_NE(t.out.find("\"refit\": \"fit\", \"fit\": \"row\""), std::string::npos) << t.out;
    EXPECT_EQ(t.out.find("\"provenance\": \"calibrated\""), std::string::npos) << t.out;
    std::remove(path.c_str());
  }
}

// The sitting is judged once over every pair of the run, and each fit takes that verdict: a sitting whose passes
// disagree on a fifth of its points is refused by (a), printed first, and the tool exits 7; the same points with their
// passes in agreement refit as before (the artifact's standing, the sitting holding).
TEST(Overlay2dCalibratePlan, TheRefitJudgesTheSittingOnceAndEachFitTakesIt) {
  namespace check = graph::check;
  const std::string run = "sitting";
  const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile);
  std::vector<check::SweepPoint> points = synthetic_sitting_points(run);
  std::size_t slowed = 0, pass1 = 0;
  for (check::SweepPoint& p : points) {
    if (p.pass != 1 || pass1++ % 5) continue;
    for (std::uint64_t& x : p.samples_ns) x *= 2;
    p.median_ps = check::median_of_ns(p.samples_ns);
    ++slowed;
  }
  ASSERT_GT(slowed * 100, 5 * pass1);
  const std::string path = temp_path("sitting");
  std::string e;
  ASSERT_TRUE(check::write_calibration_artifact(path, specs, points, &e)) << e;
  const ToolRun t = run_refit(path);
  EXPECT_EQ(t.exit, 7) << t.out;
  const std::size_t verdict = t.out.find("{\"refit\": \"sitting\", \"run_id\": \"sitting\", \"artifacts\": 1");
  EXPECT_NE(verdict, std::string::npos) << t.out;
  EXPECT_LT(verdict, t.out.find("\"refit\": \"fit\"")) << "the verdict is printed before any fit: " << t.out;
  EXPECT_NE(t.out.find("\"a\": \"(a) " + std::to_string(slowed) + " of "), std::string::npos) << t.out;
  EXPECT_NE(t.out.find("refit refused: the sitting sitting: its passes disagree past its bounds"), std::string::npos) << t.out;
  std::remove(path.c_str());
}

TEST(Overlay2dCalibratePlan, TheRefitRefusesByName) {
  namespace check = graph::check;
  const std::string run = "refusals";
  const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile);
  const auto write = [&](const std::string& name, std::vector<check::NamedSpec> sp,
                         const std::function<void(check::SweepPoint&)>& edit) {
    std::vector<check::SweepPoint> points = synthetic_sitting_points(run);
    if (edit) edit(points[3]);
    const std::string path = temp_path(name);
    std::string e;
    EXPECT_TRUE(check::write_calibration_artifact(path, sp, points, &e)) << name << ": " << e;
    return path;
  };
  // Honest ineligible points (each says it is not eligible): the tool's own refusal, exit 3, before any fit.
  const struct {
    const char* name;
    std::function<void(check::SweepPoint&)> edit;
    const char* says;
  } ineligible[] = {
      {"validated", [](check::SweepPoint& p) { p.validated = true; p.eligible = false; }, "measured under validation"},
      {"trace", [](check::SweepPoint& p) { p.executor = "trace"; p.eligible = false; }, "not a hardware executor (trace)"},
      {"vulkan", [](check::SweepPoint& p) { p.device_class = gpu::DeviceClass::VulkanCore; }, "not apple_tile (vulkan_core)"},
  };
  for (const auto& c : ineligible) {
    const std::string path = write(c.name, specs, c.edit);
    const ToolRun t = run_refit(path);
    EXPECT_EQ(t.exit, 3) << c.name << ": " << t.out;
    EXPECT_NE(t.out.find(c.says), std::string::npos) << c.name << ": " << t.out;
    std::remove(path.c_str());
  }
  {  // a spec the sitting did not use: refused by refit_calibration, exit 1
    std::vector<check::NamedSpec> other = specs;
    other[0].spec.headroom = 0.2;
    const std::string path = write("spec", other, {});
    const ToolRun t = run_refit(path);
    EXPECT_EQ(t.exit, 1) << t.out;
    EXPECT_NE(t.out.find("refit refused: the spec row"), std::string::npos) << t.out;
    std::remove(path.c_str());
  }
  {  // unreadable: exit 2
    const ToolRun t = run_refit(temp_path("missing"));
    EXPECT_EQ(t.exit, 2) << t.out;
  }
  {  // a sitting check.sh's gpu-quiet refused after its timed run (calibrate_io.h's refused line): exit 3, never fitted
    const std::string path = write("refused", specs, {});
    std::ofstream(path, std::ios::app) << check::calibration_refused_line(
        {"after", "R1", "a palladiond that is not this job's is alive (pid 4242, /x/palladiond)"});
    const ToolRun t = run_refit(path);
    EXPECT_EQ(t.exit, 3) << t.out;
    EXPECT_NE(t.out.find("refit refused: the sitting was refused after it measured (gpu-quiet R1: a palladiond that is "
                         "not this job's is alive (pid 4242, /x/palladiond)); no fit is run"),
              std::string::npos)
        << t.out;
    EXPECT_EQ(t.out.find("refit run="), std::string::npos) << t.out;
    std::remove(path.c_str());
  }
  {  // the same refusal as a sidecar (<artifact>.refused, from check.sh at format 1): exit 3, never fitted
    const std::string path = write("refused-sidecar", specs, {});
    std::ofstream(path + ".refused") << "refused: gpu-quiet after: R2: another Palladion test or render binary is alive\n";
    const ToolRun t = run_refit(path);
    EXPECT_EQ(t.exit, 3) << t.out;
    EXPECT_NE(t.out.find(".refused: refused: gpu-quiet after: R2: another Palladion test or render binary is alive); "
                         "no fit is run"),
              std::string::npos)
        << t.out;
    std::remove((path + ".refused").c_str());
    std::remove(path.c_str());
  }
}

// The rank check sees collinear columns.
TEST(Overlay2dCalibratePlan, TheRankCheckSeesCollinearColumns) {
  EXPECT_EQ(column_rank({{1, 2, 3}, {2, 4, 6}, {3, 6, 9}}), 1u);
  EXPECT_EQ(column_rank({{1, 0, 1}, {0, 1, 1}, {1, 1, 2}}), 2u);
  EXPECT_EQ(column_rank({{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}), 3u);
  EXPECT_EQ(column_rank({{5, 5}, {7, 7}}), 1u);  // a constant ratio: collinear whatever the scale
}

TEST(Overlay2dCalibratePlan, TheBoundAtRunLevel) {
  const std::uint64_t bound = 8'000'000'000;
  EXPECT_EQ(run_bound(bound, 0, 10, bound).verdict, RunBound::Within);  // at the bound: within
  EXPECT_EQ(run_bound(bound + 1, 0, 1, bound).verdict, RunBound::Breach);
  const RunBoundVerdict v = run_bound(80'000'000'000, 6'000'000, 20, bound);  // 4 ms a chunk on average
  EXPECT_EQ(v.verdict, RunBound::BySingleCheck);
  EXPECT_EQ(v.mean_chunk_ps, (80'000'000'000 - 6'000'000) / 20);
  EXPECT_EQ(run_bound(80'000'000'000, 0, 9, bound).verdict, RunBound::Breach);  // 8.9 ms a chunk: some chunk over
  EXPECT_EQ(run_bound(bound + 5, bound, 1, bound).verdict, RunBound::BySingleCheck);  // the subtraction brings it under
  EXPECT_EQ(run_bound(1, 0, 0, 0).verdict, RunBound::Within);  // no bound held
}

TEST(Overlay2dCalibratePlan, TheWarmUpStopsWhenTwoRoundsAgree) {
  const auto replay = [](std::vector<std::optional<double>> m, std::uint32_t max_rounds = kWarmUpMaxRounds) {
    std::size_t i = 0;
    std::uint32_t heard = 0;
    const WarmUp w = warm_up([&]() { return m[std::min(i++, m.size() - 1)]; },
                             [&](std::uint32_t r, const WarmUp& s) { EXPECT_EQ(r, heard++); EXPECT_EQ(s.medians_ps.size(), r + 1); },
                             max_rounds);
    EXPECT_EQ(heard, w.medians_ps.size());
    return w;
  };
  // A cold device: 2.5x, 1.3x, then two rounds within 2%: settled at the fourth round.
  WarmUp w = replay({25e9, 13e9, 10.1e9, 10.0e9});
  EXPECT_TRUE(w.settled);
  EXPECT_EQ(w.medians_ps.size(), 4u);
  // Exactly 2% of the earlier round agrees; just over does not.
  EXPECT_TRUE(warm_rounds_agree(100.0, 102.0));
  EXPECT_TRUE(warm_rounds_agree(100.0, 98.0));
  EXPECT_FALSE(warm_rounds_agree(100.0, 102.01));
  EXPECT_FALSE(warm_rounds_agree(std::nullopt, 100.0));  // a refused round agrees with nothing
  EXPECT_FALSE(warm_rounds_agree(0.0, 0.0));
  // Warm at once: two rounds.
  EXPECT_EQ(replay({5e9, 5e9}).medians_ps.size(), 2u);
  // Never settling: stops at the maximum, unsettled (the sweep says so by name).
  w = replay({10e9, 12e9, 10e9, 12e9, 10e9, 12e9}, 6);
  EXPECT_FALSE(w.settled);
  EXPECT_EQ(w.medians_ps.size(), 6u);
  // A refused round between two equal ones does not settle on them.
  w = replay({7e9, std::nullopt, 7e9, 7e9});
  EXPECT_TRUE(w.settled);
  EXPECT_EQ(w.medians_ps.size(), 4u);
}

// The Separate arm never declares a Calibrated row (node.cpp's plan): given the sitting's Calibrated row, the fused form
// lowers the resolve Calibrated at one dispatch; the separate form lowers it Provisional at two, priced at the row's
// provisional terms, with no swept range, and the plan's guard lists it.
TEST(Overlay2dCalibratePlan, TheSeparateArmNeverDeclaresACalibratedRow) {
  const graph::check::PlanRecovery r = recover(sitting());
  ASSERT_EQ(r.fit.provenance, graph::Cost::Provenance::Calibrated) << r.fit.refusal;
  graph::Cost row = r.fit.envelope;
  // A production row's swept ranges: one for every term it charges, and the run's.
  row.swept = {{"fixed", 0, ~0ull}, {"unit", 0, ~0ull}};
  for (const graph::Cost::CountPrice& c : row.counts) row.swept.push_back({c.name, 0, ~0ull});
  if (!row.swept_run) row.swept_run = graph::Cost::RunRange{0, ~0ull};
  // A production row carries its provisional terms (Cost::provisional, required with Calibrated): here twice the fit's.
  graph::Cost::Terms twice{graph::Cost::Fs::fs(2 * row.fixed.value()), graph::Cost::Fs::fs(2 * row.unit.value()), row.counts};
  for (graph::Cost::CountPrice& c : twice.counts) c.price = graph::Cost::Fs::fs(2 * c.price.value());
  row.provisional = twice;
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  for (ResolveForm form : {ResolveForm::Fused, ResolveForm::Separate}) {
    const bool fused = form == ResolveForm::Fused;
    SCOPED_TRACE(fused ? "fused" : "separate");
    Options o;
    o.form = form;
    o.costs = {{gpu::DeviceClass::AppleTile, row}};
    FrameSetup f(*dev, registry(o, register_capture), pattern("mixed", 8, 640, 360),
                 [](const ir::Hash&) { return std::span<const std::uint8_t>{}; });
    ASSERT_TRUE(f.error.empty()) << f.error;
    const graph::Instantiated in = graph::instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    const graph::Cost* cost = nullptr;
    for (const graph::Work& w : in.instance->works)
      if (w.fragment)
        for (const graph::PassTemplate& t : w.fragment->passes)
          if (t.name == kResolvePass && t.cost) cost = &*t.cost;
    ASSERT_TRUE(cost);
    EXPECT_EQ(cost->dispatches, form_dispatches(form));
    EXPECT_EQ(cost->provenance, fused ? graph::Cost::Provenance::Calibrated : graph::Cost::Provenance::Provisional);
    EXPECT_EQ(cost->swept.empty(), !fused);
    EXPECT_EQ(cost->swept_run.has_value(), fused);
    if (!fused) {
      EXPECT_EQ(cost->fixed, row.provisional->fixed);
      EXPECT_EQ(cost->unit, row.provisional->unit);
      EXPECT_EQ(cost->counts, row.provisional->counts);
    }
    bool listed = false;
    for (const graph::ProvisionalCost& c : f.plan->provisional_costs()) listed |= c.name == kResolvePass && !c.no_cost;
    EXPECT_EQ(listed, !fused) << "the plan's guard lists a Provisional resolve";
  }
}

// The plan-charge check (plan_charge.h; the coordinator's over-charge check at the sitting's tight points, judged here
// until N3 exports its generic row check): a synthetic sitting's Calibrated row, lowered on the trace device at each of
// its tight points, charges exactly the fit's own charge (TightCharge::envelope_fs) when each chunk is priced at the
// dispatches it recorded, and under the fused form that is its declared one, so the charge at the declared count is the
// same; the row a femtosecond cheaper a dispatch lowers to another charge at every tight point.
TEST(Overlay2dCalibratePlan, TheLoweredPlanChargesEachTightPointExactlyTheFitsCharge) {
  namespace check = graph::check;
  const check::PlanRecovery r = recover(sitting());
  ASSERT_EQ(r.fit.provenance, graph::Cost::Provenance::Calibrated) << r.fit.refusal;
  ASSERT_FALSE(r.fit.charges.empty());
  const std::vector<check::SweepPoint> points = plan_points();
  std::vector<CalPoint> plan;
  std::vector<CpuPoint> cpu;
  for (const Planned& p : planned()) plan.push_back(p.point), cpu.push_back(p.cpu);
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  const std::vector<PlanCharge> exact = plan_charges(*dev, r.fit, points, plan, cpu);
  ASSERT_EQ(exact.size(), r.fit.charges.size());
  for (const PlanCharge& c : exact) {
    EXPECT_EQ(c.error, "") << c.point;
    EXPECT_TRUE(c.at_recorded_fs == c.row_fs) << c.point << ": plan " << u128(c.at_recorded_fs) << " fs, row "
                                              << u128(c.row_fs) << " fs";
    EXPECT_TRUE(c.at_declared_fs == c.at_recorded_fs) << c.point << ": a fused chunk records its declared one";
  }
  print_plan_charges("recovery", *dev, r.fit, points, plan, cpu);
  check::CostCalibration cheaper = r.fit;
  cheaper.envelope.fixed = graph::Cost::Fs::fs(cheaper.envelope.fixed.value() - 1);
  const std::vector<PlanCharge> moved = plan_charges(*dev, cheaper, points, plan, cpu);
  ASSERT_EQ(moved.size(), exact.size());
  for (std::size_t i = 0; i < moved.size(); ++i) {
    EXPECT_EQ(moved[i].error, "") << moved[i].point;
    EXPECT_TRUE(moved[i].at_recorded_fs < exact[i].row_fs) << moved[i].point << ": a femtosecond off the fixed term moves no charge";
  }
  // The charge decides the sitting's sweep verdict (sweep_gpu_test.cpp's): equal, passed, the artifact reads chain owed
  // (6); a charge that differs, one missing, or none, is a failure and the artifact reads refused (3).
  const std::string run = "charges";
  const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile);
  const std::vector<check::SweepPoint> sat = synthetic_sitting_points(run);
  const std::size_t tight = r.fit.charges.size();
  std::vector<PlanCharge> missing = exact;
  missing.pop_back();
  const struct {
    const char* name;
    std::string failure;
    check::CalibrationState want;
  } verdicts[] = {
      {"charge-equal", plan_charge_failure(exact, tight), check::CalibrationState::ChainOwed},
      {"charge-differs", plan_charge_failure(moved, tight), check::CalibrationState::Refused},
      {"charge-missing", plan_charge_failure(missing, tight), check::CalibrationState::Refused},
      {"charge-none", plan_charge_failure({}, 0), check::CalibrationState::Refused},
  };
  EXPECT_EQ(verdicts[0].failure, "");
  EXPECT_NE(verdicts[1].failure.find("lowered plan differs from the fit in fs"), std::string::npos) << verdicts[1].failure;
  EXPECT_NE(verdicts[2].failure.find("of the fit's"), std::string::npos) << verdicts[2].failure;
  for (const auto& v : verdicts) {
    const std::string path = write_sitting(v.name, specs, sat, &r.fit.envelope, v.failure, std::nullopt, std::nullopt, true);
    const check::CalibrationStatus s = check::calibration_status(path);
    EXPECT_EQ(s.state, v.want) << v.name << ": " << s.line();
    EXPECT_EQ(run_status(path).exit, int(v.want)) << v.name;
    std::remove(path.c_str());
  }
  std::printf("{\"plan_charges\": %zu}\n", exact.size());
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
