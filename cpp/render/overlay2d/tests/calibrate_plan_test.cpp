// The calibration sitting's plan on the CPU (calibrate_plan.h): what N3's calibrate_cost needs of it, checked before
// any device runs, and the judge's run-level bound rule.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <tuple>
#include <set>
#include <sys/wait.h>
#include <unistd.h>

#include "calibrate_fit.h"
#include "calibrate_plan.h"
#include "palladion/graph/check/calibrate.h"
#include "palladion/gpu/trace.h"
#include "plan_charge.h"

namespace palladion::render::overlay2d::test {
namespace {

constexpr Row kRows[] = {Row::Fused, Row::Simple, Row::Complex};
/// The form a row's sitting lowers under: the fused row's an earlier sitting's, a list row's the boundary cut's.
ResolveForm form_of(Row r) { return r == Row::Fused ? ResolveForm::Fused : ResolveForm::Boundary; }

struct Planned {
  CalPoint point;  // its shape the row's (row_shape)
  CpuPoint cpu;
};
/// A row's sitting points (sitting_points): the fused row's a point a plan point, a list row's a point a plan point
/// holding groups of its list.
const std::vector<Planned>& planned(Row row = Row::Fused) {
  static std::map<Row, std::vector<Planned>> cache;
  if (const auto it = cache.find(row); it != cache.end()) return it->second;
  std::vector<Planned>& v = cache[row];
  const std::vector<CalPoint> plan = calibration_plan();
  std::string error;
  const std::vector<SitPoint> sits = sitting_points(plan, form_of(row), &error);
  EXPECT_EQ(error, "") << row_name(row);
  for (const SitPoint& sp : sits) {
    if (sp.row != row) continue;
    CalPoint p = plan[sp.plan];
    p.shape = sp.shape;
    v.push_back({p, sp.cpu});
  }
  return v;
}
/// A row's fitted columns (calibration_terms) of a CPU run (column_names' order).
std::vector<std::uint64_t> fit_columns(Row row, const std::vector<std::uint64_t>& run) {
  const std::vector<std::string> names = column_names(row);
  std::vector<std::uint64_t> out;
  for (const std::string& t : calibration_terms(row))
    out.push_back(run[std::size_t(std::find(names.begin(), names.end(), t) - names.begin())]);
  return out;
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

// Each fitted term's column varies independently over each row's sitting: the run-sum columns have full rank, over every
// point and over the growing shapes alone, and dropping any one term leaves the rest whole (no column in the span of
// the others).
TEST(Overlay2dCalibratePlan, TheRunSumColumnsHaveFullRank) {
  for (Row row : kRows) {
    SCOPED_TRACE(row_name(row));
    const std::vector<std::string> names = calibration_terms(row);
    const std::size_t terms = names.size();
    std::vector<std::vector<std::uint64_t>> all, growing;
    for (const Planned& p : planned(row)) {
      ASSERT_EQ(p.cpu.error, "") << p.point.shape;
      const std::vector<std::uint64_t> x = fit_columns(row, p.cpu.run);
      all.push_back(x);
      if (p.point.kind == "grow" || p.point.kind == "tiled") growing.push_back(x);
      std::string cols;
      for (std::size_t j = 0; j < terms; ++j) cols += (j ? ", " : "") + ("\"" + names[j] + "\": ") + std::to_string(x[j]);
      std::printf("{\"plan\": \"%s\", \"row\": \"%s\", \"kind\": \"%s\", \"size\": \"%ux%u\", \"chunk_groups\": %llu, "
                  "\"chunks\": %u, \"lists\": \"%s%s\", \"depth\": [%llu, %llu], \"dispatches\": %u, %s}\n",
                  p.point.shape.c_str(), row_name(row), p.point.kind.c_str(), p.point.width, p.point.height,
                  (unsigned long long)p.point.chunk_groups, p.cpu.chunks, p.cpu.work.simple.groups ? "S" : "",
                  p.cpu.work.complex.groups ? "C" : "", (unsigned long long)p.cpu.work.thread_commands,
                  (unsigned long long)p.cpu.work.thread_data_words, unsigned(x[0]), cols.c_str());
    }
    EXPECT_EQ(column_rank(all), terms);
    EXPECT_EQ(column_rank(growing), terms);
    for (std::size_t drop = 0; drop < terms; ++drop) {
      std::vector<std::vector<std::uint64_t>> rest;
      for (const auto& r : all) {
        std::vector<std::uint64_t> x;
        for (std::size_t j = 0; j < terms; ++j)
          if (j != drop) x.push_back(r[j]);
        rest.push_back(x);
      }
      EXPECT_EQ(column_rank(rest), terms - 1) << names[drop];
    }
    std::printf("{\"rank\": %zu, \"row\": \"%s\", \"rank_growing\": %zu, \"terms\": %zu, \"points\": %zu}\n",
                column_rank(all), row_name(row), column_rank(growing), terms, all.size());
  }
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
  // Each list row alike, over its own points of chunks of a few groups (growing, or deep and tiled: a deep shape's
  // long K = 12 run is no reading of B): two or more growing ones, and its per-dispatch columns separate.
  for (Row row : kListRows) {
    SCOPED_TRACE(row_name(row));
    const std::vector<std::string> cols = per_dispatch_columns(row), names = column_names(row);
    std::set<std::string> shapes;
    std::vector<std::vector<std::uint64_t>> pd;
    for (const Planned& p : planned(row)) {
      if (!p.point.k || p.point.chunk_groups > 4) continue;
      if (p.point.growing) shapes.insert(p.point.shape);
      std::vector<std::uint64_t> x;
      for (const std::string& c : cols) x.push_back(p.cpu.run[std::size_t(std::find(names.begin(), names.end(), c) - names.begin())]);
      pd.push_back(x);
    }
    EXPECT_GE(shapes.size(), 2u);
    EXPECT_EQ(column_rank(pd), cols.size());
  }
}

// The plan's points as measure_point hands them to calibrate_cost, two passes, eligible (an unvalidated apple_tile
// hardware measurement), their samples left for the sitting to fill (plan_recovery, or the refit's round trip).
std::vector<graph::check::SweepPoint> plan_points(const std::string& run_id = "synthetic", Row row = Row::Fused) {
  namespace check = graph::check;
  const std::vector<std::string> names = column_names(row);
  std::vector<check::SweepPoint> points;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (const Planned& pl : planned(row)) {
      check::SweepPoint p;
      p.shape = pl.point.shape;
      p.growing = pl.point.growing;
      p.granularity = check::RunGranularity::Pass;
      p.extent = pl.cpu.extent;
      p.chunks = pl.cpu.chunks;
      p.chunk_units = p.growing ? pl.point.chunk_groups : 0;
      p.pass = pass;
      for (std::size_t j = 0; j < names.size(); ++j) p.columns.push_back({names[j], pl.cpu.run[j]});
      p.per_dispatch_columns = per_dispatch_columns(row);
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
//
// A list row's truth is the same figures under its list's names, and no commands term (the ruling of 2026-12-16): its
// commands column is carried (the with-commands comparison reads it) and priced nothing. The complex row's fragment
// bounds (cost.h) at 125 ps a bound blend and 250 ps a bound cut, and its group at 250 ns (the order of the offline
// refit of sitting 151105's points, rebuilt from its log: 70 ps, 618 ps and 260 ns), so its group term, beside the
// fragment work a complex group carries, stays determined under the perturbations below; its deepest thread's bound
// cuts at 6 us a cut (the same refit's 6.9 us).
std::vector<double> truth(Row row = Row::Fused) {
  switch (row) {
    case Row::Fused: return {5e6, 3e4, 5e3, 250, 6e5, 4e6};
    case Row::Simple: return {5e6, 3e4, 250, 6e5, 4e6};
    case Row::Complex: return {5e6, 2.5e5, 250, 125, 250, 6e5, 4e6, 6e6};
  }
  return {};
}
/// The truth's figure a unit of a column, by name (0 for a column the row does not fit).
double truth_of(Row row, const std::string& column) {
  const std::vector<std::string> t = calibration_terms(row);
  const auto it = std::find(t.begin(), t.end(), column);
  return it == t.end() ? 0 : truth(row)[std::size_t(it - t.begin())];
}
constexpr std::uint64_t kSyntheticB = 6000;
// The factor each term's committed figure may stand above its truth on perturbed targets: the headroom, and what the
// perturbation moves a term the plan determines less tightly. Fixed is the least tightly determined (a run pays it once a
// dispatch beside the volume terms; the K = 1 runs at one volume and every depth pin it): 1.6. Every other term: 1.25.
const std::map<std::string, double> kRecoveryFactor{{"fixed", 1.6},
                                                    {"unit", 1.25},
                                                    {kCommands, 1.25},
                                                    {kDataWords, 1.25},
                                                    {kDepthThreadCommands, 1.25},
                                                    {kDepthThreadDataWords, 1.25},
                                                    {kSimpleDataWords, 1.25},
                                                    {kSimpleDepthThreadCommands, 1.25},
                                                    {kSimpleDepthThreadDataWords, 1.25},
                                                    {kComplexDataWords, 1.25},
                                                    {kComplexDepthThreadCommands, 1.25},
                                                    {kComplexDepthThreadDataWords, 1.25},
                                                    {kComplexBoundBlends, 1.25},
                                                    {kComplexBoundCuts, 1.25},
                                                    {kComplexDepthThreadBoundCuts, 1.25}};

graph::check::SyntheticSitting sitting(Row row = Row::Fused) {
  graph::check::SyntheticSitting s;
  const std::vector<std::string> t = calibration_terms(row);
  for (std::size_t j = 0; j < t.size(); ++j) s.truth_ps[t[j]] = truth(row)[j];
  s.bracket_ns = kSyntheticB;
  return s;
}

graph::check::PlanRecovery recover(const graph::check::SyntheticSitting& s, Row row = Row::Fused) {
  const std::vector<graph::check::SweepPoint> points = plan_points("synthetic", row);
  return graph::check::plan_recovery(
      points, overlay_calibration_spec("synthetic", gpu::DeviceClass::AppleTile, calibration_terms(row), form_of(row)), s,
      1.6);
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
void expect_recovered(const graph::check::PlanRecovery& r, Row row) {
  ASSERT_EQ(r.terms.size(), truth(row).size());
  for (const graph::check::TermRecovery& t : r.terms) {
    EXPECT_GE(t.ratio, 1.0) << t.name << ": committed under its truth";
    EXPECT_LE(t.ratio, kRecoveryFactor.at(t.name)) << t.name << ": committed past its stated factor";
  }
}

// Noise-free: both passes the true row's figure exactly, B exactly. Full rank and every target tight at the truth make
// it the envelope's unique optimum: each fitted term is its truth, the committed row exactly truth x 1.1 rounded up. For
// each row.
TEST(Overlay2dCalibratePlan, NoiseFreeSyntheticTimesRecoverTheRowExactly) {
  for (Row row : kRows) {
    SCOPED_TRACE(row_name(row));
    for (const graph::check::SweepPoint& p : plan_points("synthetic", row)) {
      std::uint64_t ps = 0;
      for (const auto& [name, v] : p.columns) ps += std::uint64_t(truth_of(row, name)) * v;
      EXPECT_EQ(ps % 1000, 0u) << p.shape << ": the truth's figure is not whole ns";
    }
    const graph::check::PlanRecovery r = recover(sitting(row), row);
    print_recovery((std::string("noise-free ") + row_name(row)).c_str(), r);
    expect_calibrated(r.fit);
    EXPECT_EQ(r.fit.bracket_ns, kSyntheticB) << r.fit.bracket_source;
    const std::vector<double> t = truth(row);
    ASSERT_EQ(r.fit.fit.size(), t.size());
    for (std::size_t j = 0; j < r.fit.fit.size(); ++j) {
      // The fitted figure is the exact optimum read as a double (a ratio to a double's precision): its truth to 1e-12.
      EXPECT_NEAR(r.fit.fit[j].fitted_ps / t[j], 1.0, 1e-12) << r.fit.fit[j].name;
      // Committed in femtoseconds, rounded up only to a whole femtosecond: the truth x 1.1 exactly at these figures.
      EXPECT_EQ(r.terms[j].final_fs, std::uint64_t(std::ceil(t[j] * 1100 - 1e-6))) << r.terms[j].name;
    }
  }
}

// Perturbed as a sitting is: the second pass's work 1% slow, the empty bracket a nanosecond off B, every median in whole
// ns, B read by the fit. For each row.
TEST(Overlay2dCalibratePlan, PerturbedSyntheticTimesRecoverEveryTermWithinItsFactor) {
  for (Row row : kRows) {
    SCOPED_TRACE(row_name(row));
    graph::check::SyntheticSitting s = sitting(row);
    s.pass_scale = {1.0, 1.01};
    s.empty_offset_ns = 1;
    const graph::check::PlanRecovery r = recover(s, row);
    print_recovery((std::string("perturbed ") + row_name(row)).c_str(), r);
    expect_calibrated(r.fit);
    expect_recovered(r, row);
  }
}

// Noisy: besides the perturbation, each point's work within 2% either way, over three fixed seeds; B read by the fit
// from the tiny-chunk shapes, not refused. For each row.
TEST(Overlay2dCalibratePlan, NoisySyntheticTimesRecoverEveryTermWithinItsFactor) {
  for (Row row : kRows)
    for (std::uint32_t seed : {1u, 2u, 3u}) {
      SCOPED_TRACE(row_name(row));
      graph::check::SyntheticSitting s = sitting(row);
      s.pass_scale = {1.0, 1.01};
      s.empty_offset_ns = 1;
      s.point_noise = 0.02;
      s.seed = seed;
      const graph::check::PlanRecovery r = recover(s, row);
      print_recovery(("noisy " + std::string(row_name(row)) + " seed " + std::to_string(seed)).c_str(), r);
      expect_calibrated(r.fit);
      expect_recovered(r, row);
    }
}

// The refit's round trip, through the tool itself (pld-overlay2d-refit): a sitting's artifact written under the shared
// specs refits to the sitting's own fit, term for term; a spec rebuilt otherwise, an unreadable artifact and every kind
// of point that is not an unvalidated apple_tile hardware measurement are refused by name with the tool's exit codes.
/// `without`: a term whose column carries nothing in these times (a sitting whose sweep does not show it).
std::vector<graph::check::SweepPoint> synthetic_sitting_points(const std::string& run_id, Row row = Row::Fused,
                                                               const std::string& without = "") {
  std::vector<graph::check::SweepPoint> points = plan_points(run_id, row);
  const graph::check::SyntheticSitting s = sitting(row);
  for (graph::check::SweepPoint& p : points) {
    long double ps = 0;
    for (const auto& [name, v] : p.columns)
      if (name != without) ps += (long double)truth_of(row, name) * (long double)v;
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
ToolRun run_refit(const std::vector<std::string>& args) {
  ToolRun r;
  std::string cmd = PLD_OVERLAY2D_REFIT;
  for (const std::string& a : args) cmd += " '" + a + "'";
  cmd += " 2>&1";
  FILE* f = popen(cmd.c_str(), "r");
  if (!f) return r;
  char buf[4096];
  while (std::fgets(buf, sizeof buf, f)) r.out += buf;
  const int st = pclose(f);
  r.exit = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
  return r;
}
ToolRun run_refit(const std::string& path) { return run_refit(std::vector<std::string>{path}); }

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
                          const std::optional<graph::check::ArtifactRefusal>& refusal = std::nullopt, bool clear = false,
                          const std::string& fit = "row") {
  namespace check = graph::check;
  const std::string path = temp_path(name);
  check::CalibrationArtifactWriter w;
  std::string e;
  EXPECT_TRUE(w.open(path, specs, publishable_candidates(specs), &e)) << name << ": " << e;
  for (const check::SweepPoint& p : points) EXPECT_TRUE(w.add(p, &e)) << name << ": " << e;
  EXPECT_TRUE(w.note("{\"calibrate\": \"warm_up\", \"round\": 0}", &e)) << name << ": " << e;
  EXPECT_TRUE(w.close(&e, refusal)) << name << ": " << e;
  if (row && sweep_failure)
    EXPECT_TRUE(w.verdict(fit, *row, *sweep_failure, chain_failure ? std::optional<std::string_view>(*chain_failure)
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

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
constexpr bool kSanitized = true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
constexpr bool kSanitized = true;
#else
constexpr bool kSanitized = false;
#endif
#else
constexpr bool kSanitized = false;
#endif

/// Under a sanitizer, `fit`'s tight points cut to a sample, in both passes: of each kind and pattern of the plan, those of
/// its smallest raster that lowers to several chunks (or whole, where none does); and the smallest frame of more units
/// than the row's sweep holds in a chunk, where the lowering's search for a bound prices past the swept range. A charge
/// is judged right or wrong in release, over every tight point; a sanitizer reads the memory a lowering walks, which a
/// small frame walks as a large one does.
void sample_tight(graph::check::CostCalibration& fit, const std::vector<graph::check::SweepPoint>& points,
                  const std::vector<CalPoint>& plan, const std::vector<SitPoint>& sits, Row row) {
  if (!kSanitized) return;
  using Size = std::pair<bool, std::uint64_t>;  // whole, pixels
  struct Tight {
    std::pair<std::string, std::string> shape;  // kind, pattern
    Size size;
    bool past_swept = false;
  };
  std::uint64_t swept_units = ~0ull;
  for (const graph::check::SweptRange& x : fit.swept)
    if (x.name == "unit") swept_units = x.max;
  std::vector<Tight> tight(fit.charges.size());
  std::map<std::pair<std::string, std::string>, Size> least;
  std::optional<Size> least_past;
  for (std::size_t i = 0; i < tight.size(); ++i) {
    const graph::check::SweepPoint& p = points.at(fit.charges[i].input);
    const auto s = std::find_if(sits.begin(), sits.end(), [&](const SitPoint& x) {
      return x.row == row && x.shape == p.shape && x.cpu.chunks == p.chunks;
    });
    ASSERT_NE(s, sits.end()) << p.shape;
    const CalPoint& f = plan.at(s->plan);
    Tight& t = tight[i] = {{f.kind, f.pattern}, {p.chunks == 1, std::uint64_t(f.width) * f.height}, p.extent > swept_units};
    const auto [at, fresh] = least.try_emplace(t.shape, t.size);
    if (!fresh) at->second = std::min(at->second, t.size);
    if (t.past_swept) least_past = least_past ? std::min(*least_past, t.size) : t.size;
  }
  EXPECT_TRUE(least_past) << "no tight frame of more units than the sweep's largest chunk";
  std::vector<graph::check::TightCharge> charges;
  std::vector<std::string> names;
  for (std::size_t i = 0; i < tight.size(); ++i) {
    const Tight& t = tight[i];
    if (t.size != least.at(t.shape) && !(t.past_swept && t.size == *least_past)) continue;
    charges.push_back(fit.charges[i]);
    names.push_back(fit.tight.at(i));
  }
  std::printf("{\"sanitizer_sample\": \"%s\", \"tight_points\": %zu, \"of\": %zu}\n", row_name(row), charges.size(),
              tight.size());
  fit.charges = std::move(charges);
  fit.tight = std::move(names);
}

// The plan-charge check (plan_charge.h; the coordinator's over-charge check at the sitting's tight points, rule 16 (ii),
// judged here until N3 exports its generic row check), for each row against its own template: a synthetic sitting's
// Calibrated row, lowered on the trace device at each of its tight points, charges exactly the fit's own charge
// (TightCharge::envelope_fs) when each chunk is priced at the dispatches it recorded, and every chunk records its
// declared one, so the charge at the declared count is the same; the estimate is within headroom x rounding x (1 +
// kTightWithin) of the target; the row a femtosecond cheaper a dispatch lowers to another charge at every tight point.
TEST(Overlay2dCalibratePlan, TheLoweredPlanChargesEachTightPointExactlyTheFitsCharge) {
  namespace check = graph::check;
  const std::vector<CalPoint> plan = calibration_plan();
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  for (Row row : kRows) {
    SCOPED_TRACE(row_name(row));
    check::PlanRecovery r = recover(sitting(row), row);
    ASSERT_EQ(r.fit.provenance, graph::Cost::Provenance::Calibrated) << r.fit.refusal;
    ASSERT_FALSE(r.fit.charges.empty());
    const std::vector<check::SweepPoint> points = plan_points("synthetic", row);
    std::string error;
    const std::vector<SitPoint> sits = sitting_points(plan, form_of(row), &error);
    ASSERT_EQ(error, "");
    ASSERT_NO_FATAL_FAILURE(sample_tight(r.fit, points, plan, sits, row));
    check::CostCalibration cheaper = r.fit;
    cheaper.envelope.fixed = graph::Cost::Fs::fs(cheaper.envelope.fixed.value() - 1);
    const std::vector<check::CostCalibration> both = {r.fit, cheaper};
    const std::vector<std::vector<PlanCharge>> charged = plan_charges(*dev, both, points, plan, sits, row);
    const std::vector<PlanCharge> &exact = charged[0], &moved = charged[1];
    ASSERT_EQ(exact.size(), r.fit.charges.size());
    for (const PlanCharge& c : exact) {
      EXPECT_EQ(c.error, "") << c.point;
      EXPECT_TRUE(c.at_recorded_fs == c.row_fs) << c.point << ": plan " << u128(c.at_recorded_fs) << " fs, row "
                                                << u128(c.row_fs) << " fs";
      EXPECT_TRUE(c.at_declared_fs == c.at_recorded_fs) << c.point << ": a chunk records its declared one";
      EXPECT_TRUE(c.within_bound()) << c.point << ": " << double(c.ratio()) << " over " << double(c.bound());
    }
    print_plan_charges("recovery", std::string(row_name(row)) + ".row", r.fit, exact, row);
    ASSERT_EQ(moved.size(), exact.size());
    for (std::size_t i = 0; i < moved.size(); ++i) {
      EXPECT_EQ(moved[i].error, "") << moved[i].point;
      EXPECT_TRUE(moved[i].at_recorded_fs < exact[i].row_fs) << moved[i].point << ": a femtosecond off the fixed term moves no charge";
    }
    // The charge decides the sitting's sweep verdict (sweep_gpu_test.cpp's): equal, passed, the artifact reads chain
    // owed (6); a charge that differs, one missing, or none, is a failure and the artifact reads refused (3).
    const std::string run = std::string("charges-") + row_name(row);
    const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile, form_of(row), row);
    const std::vector<check::SweepPoint> sat = synthetic_sitting_points(run, row);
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
      const std::string path = write_sitting(std::string(v.name) + "-" + row_name(row), specs, sat, &r.fit.envelope,
                                             v.failure, std::nullopt, std::nullopt, true);
      const check::CalibrationStatus st = check::calibration_status(path);
      EXPECT_EQ(st.state, v.want) << v.name << ": " << st.line();
      EXPECT_EQ(run_status(path).exit, int(v.want)) << v.name;
      std::remove(path.c_str());
    }
    std::printf("{\"plan_charges\": %zu, \"row\": \"%s\"}\n", exact.size(), row_name(row));
  }
}

// The complex row's fallback (seven terms, no deepest thread's bound cuts) lowers as the full row does: on a sitting
// whose times do not show that term, its Calibrated fit's tight points lower through the plan charges with no refusal
// (the candidate's provisional figure counts its own seven terms, as the planner requires) and charge the fit exactly,
// so its sweep verdict can pass.
TEST(Overlay2dCalibratePlan, TheComplexFallbackLowersThroughThePlanCharges) {
  namespace check = graph::check;
  const std::vector<CalPoint> plan = calibration_plan();
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  const std::string run = "fallback-charges";
  const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile, ResolveForm::Boundary, Row::Complex);
  ASSERT_EQ(specs.size(), 3u);
  ASSERT_EQ(specs[1].name, kFallbackFit);
  const std::vector<check::SweepPoint> points =
      synthetic_sitting_points(run, Row::Complex, kComplexDepthThreadBoundCuts);
  check::CostCalibration fit = check::calibrate_cost(points, specs[1].spec);
  ASSERT_EQ(fit.provenance, graph::Cost::Provenance::Calibrated) << fit.refusal;
  ASSERT_FALSE(fit.charges.empty());
  std::string error;
  const std::vector<SitPoint> sits = sitting_points(plan, ResolveForm::Boundary, &error);
  ASSERT_EQ(error, "");
  ASSERT_NO_FATAL_FAILURE(sample_tight(fit, points, plan, sits, Row::Complex));
  const std::vector<PlanCharge> charges = plan_charges(*dev, fit, points, plan, sits, Row::Complex);
  ASSERT_EQ(charges.size(), fit.charges.size());
  for (const PlanCharge& c : charges) EXPECT_EQ(c.error, "") << c.point;
  EXPECT_EQ(plan_charge_failure(charges, fit.charges.size()), "");
}

// The simple row's fallback (four terms, no deepest thread's data words) lowers as the complex row's does: on a sitting
// whose times do not show that term, its Calibrated fit's tight points lower through the plan charges with no refusal
// and charge the fit exactly, so its sweep verdict can pass.
TEST(Overlay2dCalibratePlan, TheSimpleFallbackLowersThroughThePlanCharges) {
  namespace check = graph::check;
  const std::vector<CalPoint> plan = calibration_plan();
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  const std::string run = "simple-fallback-charges";
  const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile, ResolveForm::Boundary, Row::Simple);
  ASSERT_EQ(specs.size(), 3u);
  ASSERT_EQ(specs[1].name, kFallbackFit);
  const std::vector<check::SweepPoint> points = synthetic_sitting_points(run, Row::Simple, kSimpleDepthThreadDataWords);
  check::CostCalibration fit = check::calibrate_cost(points, specs[1].spec);
  ASSERT_EQ(fit.provenance, graph::Cost::Provenance::Calibrated) << fit.refusal;
  ASSERT_FALSE(fit.charges.empty());
  std::string error;
  const std::vector<SitPoint> sits = sitting_points(plan, ResolveForm::Boundary, &error);
  ASSERT_EQ(error, "");
  ASSERT_NO_FATAL_FAILURE(sample_tight(fit, points, plan, sits, Row::Simple));
  const std::vector<PlanCharge> charges = plan_charges(*dev, fit, points, plan, sits, Row::Simple);
  ASSERT_EQ(charges.size(), fit.charges.size());
  for (const PlanCharge& c : charges) EXPECT_EQ(c.error, "") << c.point;
  EXPECT_EQ(plan_charge_failure(charges, fit.charges.size()), "");
}

// Each list row's fallback is fixed in code, one term short of the row (the complex row's deepest thread's bound cuts,
// the simple row's deepest thread's data words), and the rule picks it only where the row's own fit leaves that term
// zero-priced: a sitting whose times show the term publishes the row, one whose times do not publishes the fallback.
TEST(Overlay2dCalibratePlan, AListRowFallsToItsFallbackOnlyWhereItsTermIsZeroPriced) {
  namespace check = graph::check;
  const std::string run = "fallback-rule";
  for (const auto& [row, dropped] : {std::pair<Row, const char*>{Row::Simple, kSimpleDepthThreadDataWords},
                                     {Row::Complex, kComplexDepthThreadBoundCuts}}) {
    SCOPED_TRACE(row_name(row));
    const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile, ResolveForm::Boundary, row);
    ASSERT_EQ(specs.size(), 3u);
    ASSERT_EQ(specs[1].name, kFallbackFit);
    std::vector<std::string> want = calibration_terms(row);
    std::erase(want, std::string(dropped));
    EXPECT_EQ(fallback_terms(row), want);
    EXPECT_EQ(publishable_candidates(specs), (std::vector<std::string>{"row", kFallbackFit}));
    const auto chosen = [&](const std::vector<check::SweepPoint>& points) {
      std::map<std::string, check::CostCalibration> fits;
      for (const check::NamedSpec& n : specs) fits[n.name] = check::calibrate_cost(points, n.spec);
      return publishable_fit(specs, [&](const std::string& n) {
        return fits.at(n).provenance == graph::Cost::Provenance::Calibrated;
      });
    };
    EXPECT_EQ(chosen(synthetic_sitting_points(run, row)), "row") << "every term priced: the row";
    const std::vector<check::SweepPoint> unshown = synthetic_sitting_points(run, row, dropped);
    const check::CostCalibration full = check::calibrate_cost(unshown, specs[0].spec);
    EXPECT_NE(full.provenance, graph::Cost::Provenance::Calibrated);
    EXPECT_NE(full.refusal.find(std::string("term '") + dropped + "' zero-priced"), std::string::npos) << full.refusal;
    EXPECT_EQ(chosen(unshown), kFallbackFit) << "its term zero-priced: the fallback";
  }
  EXPECT_TRUE(fallback_terms(Row::Fused).empty());
}

// Rule 16 (ii) (2) reads the real lowering (form C): a tight point's frame is lowered on the sweep's own path (its
// fixture rows, dispatch_ns = the point's chunk_groups), and the chunks it emits must be the partition the point was
// measured at, priced by the candidate's cut exactly in fs. A 7,680-group simple split measured at K = 64 (120 groups
// a chunk) under a row of no fixed term (its charge is the same however the groups are split): lowered at the measured
// 120 groups a chunk, it emits 64 x 120 and charges the fit's own; with the head's plan point lowering it whole (the
// seam: its chunk_groups 7,680), it emits one chunk at the same price, and the check refuses on the partition alone,
// printing both. Production's own partition at the class's bound is printed beside it, never judged.
TEST(Overlay2dCalibratePlan, ALoweringThatEmitsAnotherPartitionRefusesEvenAtTheSamePrice) {
  namespace check = graph::check;
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  constexpr std::uint32_t kK = 64, kPer = 120;
  CalPoint pt;
  pt.kind = "split";
  pt.pattern = "solid";
  pt.n = 1;
  pt.width = 2560;  // 40 x 192 = 7,680 wide tiles of 64 x 4, all simple
  pt.height = 768;
  pt.shape = "split.solid.n1.w64.2560x768";
  pt.k = kK;
  pt.chunk_groups = kPer;
  SitPoint sit{0, Row::Simple, row_shape(pt.shape, Row::Simple), {}};
  sit.cpu.chunks = kK;
  const std::vector<SitPoint> sits = {sit};
  ASSERT_EQ(cpu_point(pt, ResolveForm::Boundary, Row::Simple).work.simple.groups, kK * kPer);
  check::SweepPoint p;
  p.shape = sit.shape;
  p.chunks = kK;
  p.extent = kK * kPer;
  p.columns = {{"fixed", kK}, {"unit", kK * kPer}};
  p.chunk_columns.assign(kK, {1, kPer});
  p.chunk_dispatches.assign(kK, 1);
  check::CostCalibration fit;
  fit.envelope.unit = graph::Cost::Fs::fs(1000);  // 1 ps a group, no fixed term: one chunk of 7,680 is 7.68 us
  fit.envelope.dispatches = 1;
  check::TightCharge q;
  q.input = 0;
  q.envelope_fs = (unsigned __int128)(kK * kPer) * 1000;  // 64 chunks of 120 groups, as measured
  q.target_ps = kK * kPer;
  q.fitted_ps = kK * kPer;
  q.headroom = 0;
  fit.charges = {q};
  fit.tight = {sit.shape};
  const std::vector<check::SweepPoint> points = {p};
  {  // as measured: the partition reproduced, the charge the fit's own
    const std::vector<CalPoint> plan = {pt};
    const std::vector<PlanCharge> c = plan_charges(*dev, fit, points, plan, sits, Row::Simple);
    print_plan_charges("partition", "simple.row", fit, c, Row::Simple);
    ASSERT_EQ(c.size(), 1u);
    EXPECT_EQ(c[0].error, "");
    EXPECT_EQ(c[0].emitted, std::vector<std::uint64_t>(kK, kPer));
    EXPECT_TRUE(c[0].at_recorded_fs == c[0].row_fs) << u128(c[0].at_recorded_fs);
    EXPECT_EQ(plan_charge_failure(c, 1), "");
    EXPECT_EQ(c[0].production, std::vector<std::uint64_t>{kK * kPer}) << "production lowers it whole at its bound";
    EXPECT_EQ(c[0].production_outside, 0u) << "a Provisional candidate has no swept range";
  }
  {  // the head's plan point lowers it whole: another partition at the same price, refused
    CalPoint whole = pt;
    whole.chunk_groups = kK * kPer;
    const std::vector<CalPoint> plan = {whole};
    const std::vector<PlanCharge> c = plan_charges(*dev, fit, points, plan, sits, Row::Simple);
    print_plan_charges("partition", "simple.row", fit, c, Row::Simple);
    ASSERT_EQ(c.size(), 1u);
    EXPECT_EQ(c[0].measured, std::vector<std::uint64_t>(kK, kPer));
    EXPECT_EQ(c[0].emitted, std::vector<std::uint64_t>{kK * kPer});
    EXPECT_FALSE(c[0].partition_matches());
    EXPECT_TRUE(c[0].emitted_fs == c[0].row_fs) << u128(c[0].emitted_fs) << " fs emitted, the fit " << u128(c[0].row_fs);
    const std::string failure = plan_charge_failure(c, 1);
    EXPECT_NE(failure.find("the lowering emits 1 x 7680 units of overlay2d.resolve.simple (7680000 fs), the point "
                           "measured 64 x 120 (the lowered partition differs from the measured one)"),
              std::string::npos)
        << failure;
  }
}

// Rule 16 (ii) (1)'s arithmetic (N3's check_filter_charge): the estimate over the target within headroom x rounding x
// (1 + kTightWithin), the band's edge inclusive; an over-charge past it refuses the verdict by name, as does a charge on
// a point of no work.
TEST(Overlay2dCalibratePlan, ThePlansEstimateIsHeldWithinTheOverchargeBound) {
  PlanCharge c;
  c.point = "p";
  c.target_ps = 1000;
  c.fitted_ps = 1000;
  c.headroom = 0.1;
  c.row_fs = 1'100'000;  // the fit's charge: fitted x 1.1, no rounding
  c.at_recorded_fs = c.row_fs;
  EXPECT_NEAR(double(c.headroom_factor()), 1.1, 1e-15);
  EXPECT_NEAR(double(c.rounding()), 1.0, 1e-12);
  EXPECT_TRUE(c.within_bound());
  EXPECT_EQ(plan_charge_failure({c}, 1), "");
  c.at_recorded_fs = 1'105'500;  // the band's edge: 1.1 x 1.005
  EXPECT_TRUE(c.within_bound());
  c.at_recorded_fs = 1'105'501;
  EXPECT_FALSE(c.within_bound());
  EXPECT_NE(plan_charge_failure({c}, 1).find("above the overcharge bound"), std::string::npos) << plan_charge_failure({c}, 1);
  c.at_recorded_fs = 1'200'000;
  EXPECT_NE(plan_charge_failure({c}, 1).find("above the overcharge bound"), std::string::npos);
  PlanCharge zero;
  zero.point = "zero";
  EXPECT_TRUE(zero.within_bound());
  zero.at_recorded_fs = zero.row_fs = 1;
  EXPECT_FALSE(zero.within_bound()) << "a charge against no work";
}

// The coordinator's condition (a) on the boundary cut's sitting: each list's depth counts are swept over their own
// range independently of the other list's, so a mixed frame's two points do not always move together: over the
// sitting's frames holding both lists, the two lists' depth commands are not collinear, and some pair of frames moves
// them apart (one deeper while the other is not). (The simple list's thread reads no data word in any of them: its fills
// are no masks.) Within a row, the depth commands and the depth data words are swept apart too (each row's own points:
// rank 2), which the complex list's shapes do only with stripes under fills (every other complex command reads two
// words a thread). Each row's swept depth ranges are printed.
TEST(Overlay2dCalibratePlan, EachListsDepthsAreSweptApartFromTheOthers) {
  std::vector<std::vector<std::uint64_t>> commands;
  std::vector<std::pair<std::uint64_t, std::uint64_t>> pairs;
  for (const Planned& p : planned(Row::Fused)) {
    const Work& w = p.cpu.work;
    if (!w.simple.groups || !w.complex.groups) continue;
    commands.push_back({w.simple.worst_tile_commands, w.complex.worst_tile_commands});
    pairs.push_back({w.simple.worst_tile_commands, w.complex.worst_tile_commands});
  }
  ASSERT_GE(pairs.size(), 5u) << "frames holding both lists";
  EXPECT_EQ(column_rank(commands), 2u) << "the two lists' depth commands move together";
  for (Row row : kListRows) {
    std::vector<std::vector<std::uint64_t>> depth;
    for (const Planned& p : planned(row)) {
      const ListWork& l = row_complex(row) ? p.cpu.work.complex : p.cpu.work.simple;
      depth.push_back({l.worst_tile_commands, l.worst_thread_data_words});
    }
    EXPECT_EQ(column_rank(depth), 2u) << row_name(row) << ": its depth commands and depth data words move together";
  }
  bool apart = false;
  for (std::size_t i = 0; i < pairs.size(); ++i)
    for (std::size_t j = 0; j < pairs.size(); ++j) {
      const auto [si, ci] = pairs[i];
      const auto [sj, cj] = pairs[j];
      apart |= si > sj && ci <= cj;
    }
  EXPECT_TRUE(apart) << "no two frames move the simple list deeper while the complex list is not";
  for (Row row : kListRows) {
    const std::vector<std::string> names = column_names(row), cols = per_dispatch_columns(row);
    for (std::size_t c = 1; c < cols.size(); ++c) {
      const std::size_t at = std::size_t(std::find(names.begin(), names.end(), cols[c]) - names.begin());
      std::uint64_t lo = ~0ull, hi = 0;
      for (const Planned& p : planned(row))
        for (const std::vector<std::uint64_t>& chunk : p.cpu.chunk_single) lo = std::min(lo, chunk[at]), hi = std::max(hi, chunk[at]);
      std::printf("{\"swept\": \"%s\", \"row\": \"%s\", \"per\": \"dispatch\", \"min\": %llu, \"max\": %llu}\n",
                  cols[c].c_str(), row_name(row), (unsigned long long)lo, (unsigned long long)hi);
      EXPECT_LT(lo, hi) << row_name(row) << ": " << cols[c] << " is not swept";
    }
  }
}

// Each list row's single check has K = 1 runs recording one dispatch at several depths of its own list, and on a frame
// holding both lists (its list's point of a mixed frame whole); every chunk of a list row records its declared one.
TEST(Overlay2dCalibratePlan, EachListRowHasOneDispatchRunsAtSeveralDepths) {
  for (Row row : kListRows) {
    SCOPED_TRACE(row_name(row));
    std::set<std::pair<std::uint64_t, std::uint64_t>> depths;
    bool mixed = false;
    for (const Planned& p : planned(row)) {
      ASSERT_EQ(p.cpu.error, "") << p.point.shape;
      for (std::uint32_t n : p.cpu.chunk_dispatches) EXPECT_EQ(n, 1u) << p.point.shape << ": not the declared 1";
      if (p.cpu.chunks != 1) continue;
      const ListWork& l = row_complex(row) ? p.cpu.work.complex : p.cpu.work.simple;
      depths.insert({l.worst_tile_commands, l.worst_thread_data_words});
      mixed |= p.cpu.work.simple.groups && p.cpu.work.complex.groups;
    }
    std::printf("{\"one_dispatch_depths\": %zu, \"row\": \"%s\", \"mixed\": %s}\n", depths.size(), row_name(row),
                mixed ? "true" : "false");
    EXPECT_GE(depths.size(), 3u);
    EXPECT_TRUE(mixed);
  }
}

// The boundary cut lowers each list's row on its own template as declared: given Calibrated list rows (the synthetic
// sittings'), overlay2d.resolve.simple and .complex take them, Calibrated at one dispatch, with their swept ranges; the
// fused template is absent.
TEST(Overlay2dCalibratePlan, TheBoundaryCutLowersEachListsRowOnItsTemplate) {
  CostRow rows{gpu::DeviceClass::AppleTile, std::nullopt, std::nullopt, std::nullopt};
  for (Row row : kListRows) {
    const graph::check::PlanRecovery r = recover(sitting(row), row);
    ASSERT_EQ(r.fit.provenance, graph::Cost::Provenance::Calibrated) << row_name(row) << ": " << r.fit.refusal;
    graph::Cost c = r.fit.envelope;
    c.swept = {{"fixed", 0, ~0ull}, {"unit", 0, ~0ull}};
    for (const graph::Cost::CountPrice& x : c.counts) c.swept.push_back({x.name, 0, ~0ull});
    if (!c.swept_run) c.swept_run = graph::Cost::RunRange{0, ~0ull};
    c.provisional = graph::Cost::Terms{c.fixed, c.unit, c.counts};
    (row == Row::Simple ? rows.simple : rows.complex) = c;
  }
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  Options o;
  o.form = ResolveForm::Boundary;
  o.costs = {rows};
  FrameSetup f(*dev, registry(o, register_capture), pattern("mixed", 8, 640, 360),
               [](const ir::Hash&) { return std::span<const std::uint8_t>{}; });
  ASSERT_TRUE(f.error.empty()) << f.error;
  const graph::Instantiated in = graph::instantiate(f.ic);
  ASSERT_TRUE(in.instance) << in.error;
  std::map<std::string, const graph::Cost*> got;
  for (const graph::Work& w : in.instance->works)
    if (w.fragment)
      for (const graph::PassTemplate& t : w.fragment->passes)
        if (is_resolve_pass(t.name)) got[t.name] = t.cost ? &*t.cost : nullptr;
  EXPECT_EQ(got.count(kResolvePass), 0u);
  for (Row row : kListRows) {
    ASSERT_TRUE(got.count(row_pass(row)) && got.at(row_pass(row))) << row_pass(row);
    const graph::Cost& c = *got.at(row_pass(row));
    const graph::Cost& want = row == Row::Simple ? *rows.simple : *rows.complex;
    EXPECT_EQ(c.provenance, graph::Cost::Provenance::Calibrated) << row_pass(row);
    EXPECT_EQ(c.dispatches, 1u) << row_pass(row);
    EXPECT_EQ(c.fixed, want.fixed) << row_pass(row);
    EXPECT_EQ(c.unit, want.unit) << row_pass(row);
    EXPECT_EQ(c.counts, want.counts) << row_pass(row);
    EXPECT_FALSE(c.swept.empty()) << row_pass(row);
  }
}

// The boundary cut's sitting refits from its two artifacts, a row each, through the tool: the sitting judged once over
// both (its pairing keyed by the list-qualified shapes), each row fitted from its own artifact's points and printed under
// its name with its initializer where both read Calibrated, each with its commands line (and on request its
// with-commands fit); the standing the first artifact's that does not read Calibrated; two artifacts of other runs, an
// artifact of no row's specs and the fused row beside a list row are not one sitting's (exit 2).
// The between-pass rules (a) and (b) are the sitting's, over both rows' points, by the one function the live sweep and
// the refit call: four short disagreeing points split 2-2 between the passes in a 60-point simple row, none in a
// 60-point complex row, are 6.7% of the simple row alone (past (a)'s 5%) and 3.3% of the sitting, which holds.
TEST(Overlay2dCalibratePlan, TheBetweenPassRulesArePooledOverBothRows) {
  namespace check = graph::check;
  const auto row_points = [](const std::string& row, std::size_t disagreeing) {
    std::vector<check::SweepPoint> out;
    for (std::size_t i = 0; i < 60; ++i)
      for (std::uint32_t pass : {0u, 1u}) {
        check::SweepPoint p;
        p.shape = "point" + std::to_string(i) + "/" + row;
        p.chunks = 1;
        p.chunk_dispatches = {1};
        p.pass = pass;
        p.brackets = 3;
        p.empty_median_ps = 2'000'000;
        // A disagreeing point is 20% slower in one pass: the first half of them in pass 0, the rest in pass 1.
        const bool slow = i < disagreeing && pass == (i < disagreeing / 2 ? 0u : 1u);
        p.median_ps = slow ? 12'000'000 : 10'000'000;
        out.push_back(p);
      }
    return out;
  };
  const std::vector<check::SweepPoint> simple = row_points("simple", 4), complex = row_points("complex", 0);
  std::string why;
  const auto alone = pooled_sitting_verdict(simple, &why);
  ASSERT_TRUE(alone) << why;
  EXPECT_EQ(alone->disagreeing.size(), 4u);
  EXPECT_TRUE(alone->a) << "the simple row judged alone: 4 of 60";
  std::vector<check::SweepPoint> both = simple;
  both.insert(both.end(), complex.begin(), complex.end());
  const auto pooled = pooled_sitting_verdict(both, &why);
  ASSERT_TRUE(pooled) << why;
  EXPECT_EQ(pooled->points, 120u);
  EXPECT_EQ(pooled->disagreeing.size(), 4u);
  EXPECT_FALSE(pooled->pairing) << *pooled->pairing;
  EXPECT_FALSE(pooled->a) << *pooled->a;
  EXPECT_FALSE(pooled->b) << *pooled->b;
  EXPECT_FALSE(pooled->c) << *pooled->c;
  // A pass of a point recorded twice with other figures is no one sitting's.
  std::vector<check::SweepPoint> twice = both;
  twice.push_back(both.front());
  twice.back().median_ps = 11'000'000;
  EXPECT_FALSE(pooled_sitting_verdict(twice, &why));
  EXPECT_NE(why.find("point0/simple K=1 pass 0 is recorded twice"), std::string::npos) << why;
}

// The between-pass band (calibrate_fit.h preflight_band_ns, N3's rule): its width is the sitting's own preflight work
// spread and nothing wider. A sitting whose over-10% pairs all differ by no more than the measured spread holds; the same
// pairs one nanosecond past it refuse by (a), so any rule that widened the band past the measurement fails here; a
// disturbed sitting (large points apart by 30%, far past any spread) refuses whatever the band; the band caps at
// kAwakeBandNs; a preflight short of its 50 answered executions gives no band (the relative bar alone).
namespace {
// 50 preflight executions whose work brackets differ by `spread_ns` at most (one execution in the slow mode).
std::vector<graph::check::AwakeSample> preflight_with_spread(std::uint64_t spread_ns) {
  std::vector<graph::check::AwakeSample> s(graph::check::kPreflightExecutions, {30'000, 2'500, 11'000});
  s[7].work_ns += spread_ns;
  return s;
}
// The live sweep's note line for one preflight execution (sweep_gpu_test.cpp), null where unanswered.
std::string preflight_note(std::size_t i, const graph::check::AwakeSample& x, bool answered = true) {
  return "{\"calibrate\": \"preflight_sample\", \"sample\": " + std::to_string(i) + ", \"handover_ns\": " +
         std::to_string(x.handover_ns) + ", \"empty_ns\": " + std::to_string(x.empty_ns) + ", \"work_ns\": " +
         (answered ? std::to_string(x.work_ns) : std::string("null")) + "}";
}
// 120 points of two passes at `base_ps`; the first `apart` of them `gap_ps` slower in one pass (alternating passes).
std::vector<graph::check::SweepPoint> band_points(std::size_t apart, std::uint64_t base_ps, std::uint64_t gap_ps) {
  std::vector<graph::check::SweepPoint> out;
  for (std::size_t i = 0; i < 120; ++i)
    for (std::uint32_t pass : {0u, 1u}) {
      graph::check::SweepPoint p;
      p.shape = "point" + std::to_string(i) + (i < 60 ? "/simple" : "/complex");
      p.chunks = 1;
      p.chunk_dispatches = {1};
      p.pass = pass;
      p.brackets = 3;
      p.empty_median_ps = 2'000'000;
      p.median_ps = base_ps + (i < apart && pass == i % 2 ? gap_ps : 0);
      out.push_back(p);
    }
  return out;
}
}  // namespace

TEST(Overlay2dCalibratePlan, TheBandIsTheSittingsOwnMeasuredPreflightSpread) {
  namespace check = graph::check;
  const std::uint64_t band = preflight_band_ns(preflight_with_spread(3'000));
  ASSERT_EQ(band, 3'000u) << "the band is the measured work spread, max less min";
  std::string why;
  {  // 14 of 120 tiny points 30% apart by 3,000 ns: past the relative bar alone, within the measured spread
    const auto points = band_points(14, 10'000'000, 3'000'000);
    const auto strict = pooled_sitting_verdict(points, &why);
    ASSERT_TRUE(strict) << why;
    EXPECT_EQ(strict->disagreeing.size(), 14u);
    EXPECT_TRUE(strict->a) << "without the band: 14 of 120 is past (a)'s 5%";
    const auto banded = pooled_sitting_verdict(points, &why, band);
    ASSERT_TRUE(banded) << why;
    EXPECT_EQ(banded->disagreeing.size(), 0u);
    EXPECT_FALSE(banded->a) << *banded->a;
    EXPECT_FALSE(banded->b) << *banded->b;
    EXPECT_EQ(banded->preflight_spread_ns, 3'000u);
  }
  {  // the mutant: the same pairs one nanosecond past the measured spread disagree, and the sitting refuses
    const auto points = band_points(14, 10'000'000, 3'001'000);
    const auto v = pooled_sitting_verdict(points, &why, band);
    ASSERT_TRUE(v) << why;
    EXPECT_EQ(v->disagreeing.size(), 14u);
    EXPECT_TRUE(v->a) << "a band wider than the preflight measured would hold this sitting";
  }
  {  // a disturbed sitting: 12 of 120 one-millisecond points apart by 30%, refused even at the capped band
    const auto points = band_points(12, 1'000'000'000, 300'000'000);
    const std::uint64_t wide = preflight_band_ns(preflight_with_spread(25'000));
    EXPECT_EQ(wide, 25'000u);
    const auto v = pooled_sitting_verdict(points, &why, wide);
    ASSERT_TRUE(v) << why;
    EXPECT_EQ(v->preflight_spread_ns, check::kAwakeBandNs) << "judge_sitting caps the band";
    EXPECT_EQ(v->disagreeing.size(), 12u);
    EXPECT_TRUE(v->a) << "a disturbed sitting is refused whatever its preflight";
  }
  {  // the notes round trip: the refit's samples are the sweep's, in order; one unanswered execution leaves 49, no band
    const std::vector<check::AwakeSample> s = preflight_with_spread(3'000);
    std::vector<std::string> notes{"{\"calibrate\": \"warm_up\", \"round\": 0}"};
    for (std::size_t i = 0; i < s.size(); ++i) notes.push_back(preflight_note(i, s[i]));
    const PreflightNotes back = preflight_of(notes);
    ASSERT_EQ(back.error, "");
    EXPECT_EQ(back.lines, s.size());
    ASSERT_EQ(back.samples.size(), s.size());
    for (std::size_t i = 0; i < s.size(); ++i)
      EXPECT_TRUE(back.samples[i].handover_ns == s[i].handover_ns && back.samples[i].empty_ns == s[i].empty_ns &&
                  back.samples[i].work_ns == s[i].work_ns)
          << i;
    EXPECT_EQ(preflight_band_ns(back.samples), 3'000u);
    std::vector<std::string> short_one = notes;
    short_one[8] = preflight_note(7, s[7], false);
    EXPECT_EQ(preflight_of(short_one).samples.size(), 49u);
    EXPECT_EQ(preflight_band_ns(preflight_of(short_one).samples), 0u) << "short of 50: the relative bar alone";
    const PreflightNotes none = preflight_of(std::vector<std::string>{});
    EXPECT_TRUE(none.samples.empty() && none.lines == 0 && none.error.empty());
    // A malformed preflight gives no band at all: an execution recorded twice (a 51st record, say a copy of one with a
    // slower work bracket, which would otherwise widen the band), an index past the 50, a field not a whole number.
    std::vector<std::string> twice = notes;
    twice.push_back(preflight_note(0, {30'000, 2'500, 40'000}));
    EXPECT_NE(preflight_of(twice).error.find("preflight execution 0 recorded twice"), std::string::npos)
        << preflight_of(twice).error;
    std::vector<std::string> past = notes;
    past.back() = preflight_note(50, s[49]);
    EXPECT_NE(preflight_of(past).error.find("past its 50"), std::string::npos) << preflight_of(past).error;
    std::vector<std::string> garbled = notes;
    garbled[3] = "{\"calibrate\": \"preflight_sample\", \"sample\": 2, \"handover_ns\": 30000, \"empty_ns\": 2500, "
                 "\"work_ns\": 11000x}";
    EXPECT_NE(preflight_of(garbled).error.find("malformed"), std::string::npos) << preflight_of(garbled).error;
  }
}

// The refit takes the band from the artifact's own preflight notes, so it judges the sitting as the live sweep did: a
// quarter of the pairs 30% apart by 3,000 ns hold with notes whose spread is 3,000 ns, refuse (exit 7) with no notes,
// and refuse with notes whose spread is 2,999 ns.
TEST(Overlay2dCalibratePlan, TheRefitTakesTheBandFromTheArtifactsPreflight) {
  namespace check = graph::check;
  const std::string run = "band";
  const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile);
  std::vector<check::SweepPoint> points = synthetic_sitting_points(run);
  using Key = std::tuple<std::string, std::uint32_t, std::vector<std::uint32_t>>;
  std::set<Key> apart;
  std::size_t pairs = 0;
  for (const check::SweepPoint& p : points)
    if (p.pass == 0 && pairs++ % 4 == 0) apart.insert({p.shape, p.chunks, p.chunk_dispatches});
  for (check::SweepPoint& p : points)
    if (apart.count({p.shape, p.chunks, p.chunk_dispatches})) {
      p.samples_ns.assign(check::kTimingRepeats, p.pass == 0 ? 10'000 : 13'000);
      p.median_ps = check::median_of_ns(p.samples_ns);
    }
  ASSERT_GT(apart.size() * 100, 5 * pairs);
  const auto write = [&](const std::string& name, std::optional<std::uint64_t> spread) {
    const std::string path = temp_path(name);
    check::CalibrationArtifactWriter w;
    std::string e;
    EXPECT_TRUE(w.open(path, specs, &e)) << name << ": " << e;
    for (const check::SweepPoint& p : points) EXPECT_TRUE(w.add(p, &e)) << name << ": " << e;
    if (spread) {
      const std::vector<check::AwakeSample> s = preflight_with_spread(*spread);
      for (std::size_t i = 0; i < s.size(); ++i) EXPECT_TRUE(w.note(preflight_note(i, s[i]), &e)) << name << ": " << e;
    }
    EXPECT_TRUE(w.close(&e)) << name << ": " << e;
    return path;
  };
  {
    const std::string path = write("band-held", 3'000);
    const ToolRun t = run_refit(path);
    EXPECT_NE(t.exit, 7) << t.out;
    EXPECT_NE(t.out.find("refit band: 3000 ns from 50 answered preflight samples"), std::string::npos) << t.out;
    EXPECT_NE(t.out.find("\"disagreeing\": 0,"), std::string::npos) << t.out;
    EXPECT_NE(t.out.find("\"refused\": false, \"band_ns\": 3000}"), std::string::npos) << t.out;
    std::remove(path.c_str());
  }
  for (const auto& [name, spread] : {std::pair<const char*, std::optional<std::uint64_t>>{"band-none", std::nullopt},
                                     {"band-narrower", 2'999}}) {
    const std::string path = write(name, spread);
    const ToolRun t = run_refit(path);
    EXPECT_EQ(t.exit, 7) << name << ": " << t.out;
    EXPECT_NE(t.out.find("\"a\": \"(a) " + std::to_string(apart.size()) + " of "), std::string::npos) << name << ": " << t.out;
    std::remove(path.c_str());
  }
}

// A boundary sitting's two artifacts carry one preflight: both the same records (the band taken once), or neither any
// (the relative bar alone); one without them, or with others, is not one sitting's (exit 2), so a row never borrows a
// band its sitting did not measure.
TEST(Overlay2dCalibratePlan, TheBoundaryPairCarriesOnePreflight) {
  namespace check = graph::check;
  const std::string run = "pair-band";
  const auto write = [&](Row row, const std::string& name, std::optional<std::uint64_t> spread) {
    const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile, ResolveForm::Boundary, row);
    const std::string path = temp_path(name);
    check::CalibrationArtifactWriter w;
    std::string e;
    EXPECT_TRUE(w.open(path, specs, publishable_candidates(specs), &e)) << name << ": " << e;
    for (const check::SweepPoint& p : synthetic_sitting_points(run, row)) EXPECT_TRUE(w.add(p, &e)) << name << ": " << e;
    if (spread) {
      const std::vector<check::AwakeSample> s = preflight_with_spread(*spread);
      for (std::size_t i = 0; i < s.size(); ++i) EXPECT_TRUE(w.note(preflight_note(i, s[i]), &e)) << name << ": " << e;
    }
    EXPECT_TRUE(w.close(&e)) << name << ": " << e;
    return path;
  };
  const std::string simple = write(Row::Simple, "pair-simple", 3'000), complex = write(Row::Complex, "pair-complex", 3'000);
  const std::string bare = write(Row::Complex, "pair-complex-bare", std::nullopt);
  const std::string other = write(Row::Complex, "pair-complex-other", 4'000);
  {
    const ToolRun t = run_refit({simple, complex});
    EXPECT_NE(t.out.find("refit band: 3000 ns from 50 answered preflight samples"), std::string::npos) << t.out;
    EXPECT_NE(t.out.find("\"band_ns\": 3000}"), std::string::npos) << t.out;
  }
  for (const std::string& second : {bare, other}) {
    const ToolRun t = run_refit({simple, second});
    EXPECT_EQ(t.exit, 2) << second << ": " << t.out;
    EXPECT_NE(t.out.find("preflight than"), std::string::npos) << second << ": " << t.out;
  }
  for (const std::string& p : {simple, complex, bare, other}) std::remove(p.c_str());
}

TEST(Overlay2dCalibratePlan, TheBoundarySittingRefitsARowFromEachArtifact) {
  namespace check = graph::check;
  const std::string run = "boundary";
  std::map<Row, std::string> clean, pending;
  std::string digest_differs;  // the complex row, checked over a row that is not its fit's (its digest differs)
  for (Row row : kListRows) {
    const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile, ResolveForm::Boundary, row);
    const std::vector<check::SweepPoint> points = synthetic_sitting_points(run, row);
    const check::CostCalibration fit = check::calibrate_cost(points, specs[0].spec);
    ASSERT_EQ(fit.provenance, graph::Cost::Provenance::Calibrated) << row_name(row) << ": " << fit.refusal;
    clean[row] = write_sitting(std::string("boundary-") + row_name(row), specs, points, &fit.envelope, "", "",
                               std::nullopt, true);
    pending[row] = write_sitting(std::string("boundary-pending-") + row_name(row), specs, points, nullptr, std::nullopt);
    if (row == Row::Complex) {
      graph::Cost other = fit.envelope;
      other.fixed = graph::Cost::Fs::fs(other.fixed.value() + 1000);
      digest_differs = write_sitting("boundary-digest-complex", specs, points, &other, "", "", std::nullopt, true);
    }
  }
  {
    const ToolRun t = run_refit({clean[Row::Simple], clean[Row::Complex]});
    EXPECT_EQ(t.exit, 0) << t.out;
    EXPECT_NE(t.out.find("rows=simple,complex form=boundary"), std::string::npos) << t.out;
    EXPECT_NE(t.out.find("{\"refit\": \"sitting\", \"run_id\": \"boundary\", \"artifacts\": 2"), std::string::npos) << t.out;
    for (Row row : kListRows) {
      const std::string n = row_name(row);
      EXPECT_NE(t.out.find("\"refit\": \"fit\", \"fit\": \"" + n + ".row\""), std::string::npos) << n << ": " << t.out;
      EXPECT_NE(t.out.find("\"refit\": \"fit\", \"fit\": \"" + n + ".no-depth\""), std::string::npos) << n;
      EXPECT_NE(t.out.find("static const graph::Cost apple_" + n + "{"), std::string::npos) << n << ": " << t.out;
      EXPECT_NE(t.out.find("{\"refit\": \"commands\", \"row\": \"" + n + "\", \"count\": \"" +
                           commands_count(row) + "\", \"swept_chunk\""),
                std::string::npos)
          << n << ": " << t.out;
      EXPECT_EQ(t.out.find(n + ".with-commands"), std::string::npos) << "only on request";
    }
    EXPECT_EQ(t.out.find("static const graph::Cost apple{"), std::string::npos) << "no fused row from this sitting";
    // The bracket line: each row's own B and the pooled one (the synthetic sitting's B, 6 us, read alike by both).
    EXPECT_NE(t.out.find("{\"refit\": \"bracket\", \"empty_bracket_ns\": 6000,"), std::string::npos) << t.out;
    EXPECT_NE(t.out.find("\"pooled_B_ns\": 6000, \"pooled_source\": \"(i) the empty-bracket median\", \"simple_B_ns\": 6000, "
                         "\"simple_off_pooled_ns\": 0, \"complex_B_ns\": 6000, \"complex_off_pooled_ns\": 0"),
              std::string::npos)
        << t.out;
  }
  {  // --with-commands prints each list row's with-commands fit whole, never Calibrated
    const ToolRun t = run_refit({"--with-commands", clean[Row::Simple], clean[Row::Complex]});
    EXPECT_EQ(t.exit, 0) << t.out;
    for (Row row : kListRows)
      EXPECT_NE(t.out.find("\"fit\": \"" + std::string(row_name(row)) + ".with-commands\""), std::string::npos) << t.out;
  }
  {  // one row's artifact pending: the standing is pending (4) and neither row's initializer is offered as Calibrated
    const ToolRun t = run_refit({clean[Row::Simple], pending[Row::Complex]});
    EXPECT_EQ(t.exit, int(check::CalibrationState::Pending)) << t.out;
    EXPECT_EQ(t.out.find("static const graph::Cost apple_complex{"), std::string::npos) << t.out;
    EXPECT_EQ(t.out.find("Provenance::Calibrated};"), std::string::npos)
        << t.out;
  }
  {  // not one sitting's: another run, the fused row beside a list row
    const auto other_specs = overlay_calibration_specs("other", gpu::DeviceClass::AppleTile, ResolveForm::Boundary, Row::Complex);
    const std::string other = write_sitting("boundary-other-run", other_specs,
                                            synthetic_sitting_points("other", Row::Complex), nullptr, std::nullopt);
    ToolRun t = run_refit({clean[Row::Simple], other});
    EXPECT_EQ(t.exit, 2) << t.out;
    EXPECT_NE(t.out.find("run other, not boundary"), std::string::npos) << t.out;
    const auto fused_specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile);
    const std::string fused =
        write_sitting("boundary-fused", fused_specs, synthetic_sitting_points(run), nullptr, std::nullopt);
    t = run_refit({clean[Row::Simple], fused});
    EXPECT_EQ(t.exit, 2) << t.out;
    EXPECT_NE(t.out.find("the fused row beside a list row"), std::string::npos) << t.out;
    std::remove(other.c_str());
    std::remove(fused.c_str());
  }
  {  // a boundary sitting is both rows: one row alone, or one row twice, is refused by name and fits nothing
    ToolRun t = run_refit({clean[Row::Simple]});
    EXPECT_EQ(t.exit, 2) << t.out;
    EXPECT_NE(t.out.find("has no artifact of row complex"), std::string::npos) << t.out;
    EXPECT_EQ(t.out.find("static const graph::Cost apple_simple{"), std::string::npos) << t.out;
    t = run_refit({clean[Row::Simple], clean[Row::Simple]});
    EXPECT_EQ(t.exit, 2) << t.out;
    EXPECT_NE(t.out.find("a second artifact of row simple"), std::string::npos) << t.out;
    EXPECT_EQ(t.out.find("static const graph::Cost apple_simple{"), std::string::npos) << t.out;
  }
  {  // the complex row's recomputed digest is not its checked one: the pair is rejected, the row named, and the simple
     // row (Calibrated on its own) offers no initializer beside it
    const ToolRun t = run_refit({clean[Row::Simple], digest_differs});
    EXPECT_EQ(t.exit, 8) << t.out;
    EXPECT_NE(t.out.find("{\"refit\": \"row_outcome\", \"row\": \"simple\", \"fit\": \"row\", \"outcome\": \"fitted\"}"),
              std::string::npos)
        << t.out;
    EXPECT_NE(t.out.find("{\"refit\": \"row_outcome\", \"row\": \"complex\", \"fit\": \"row\", \"outcome\": \"digest_mismatch\"}"),
              std::string::npos)
        << t.out;
    EXPECT_NE(t.out.find("refit refused: the boundary pair of boundary is rejected: row complex digest_mismatch"),
              std::string::npos)
        << t.out;
    EXPECT_EQ(t.out.find("Provenance::Calibrated};"), std::string::npos) << t.out;
  }
  {  // the ruling's preference (publishable_fit): a complex sitting whose sweep does not show the deepest thread's bound
     // cuts leaves that term unpriced in "row", so the sitting checks its "fallback" (seven terms), and the refit
     // publishes it: the complex initializer without the term, the "row" fit held as a comparison
    const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile, ResolveForm::Boundary, Row::Complex);
    ASSERT_EQ(specs.size(), 3u);
    ASSERT_EQ(specs[1].name, kFallbackFit);
    const std::vector<check::SweepPoint> points = synthetic_sitting_points(run, Row::Complex, kComplexDepthThreadBoundCuts);
    const check::CostCalibration full = check::calibrate_cost(points, specs[0].spec);
    const check::CostCalibration fallback = check::calibrate_cost(points, specs[1].spec);
    EXPECT_NE(full.provenance, graph::Cost::Provenance::Calibrated) << "the unshown term is zero-priced";
    ASSERT_EQ(fallback.provenance, graph::Cost::Provenance::Calibrated) << fallback.refusal;
    const std::string path = write_sitting("boundary-fallback-complex", specs, points, &fallback.envelope, "", "",
                                           std::nullopt, true, kFallbackFit);
    const ToolRun t = run_refit({clean[Row::Simple], path});
    EXPECT_EQ(t.exit, 0) << t.out;
    EXPECT_NE(t.out.find("{\"refit\": \"row_outcome\", \"row\": \"complex\", \"fit\": \"fallback\", \"outcome\": \"fitted\"}"),
              std::string::npos)
        << t.out;
    const std::size_t at = t.out.find("static const graph::Cost apple_complex{");
    ASSERT_NE(at, std::string::npos) << t.out;
    EXPECT_EQ(t.out.substr(at, t.out.find('\n', at) - at).find(kComplexDepthThreadBoundCuts), std::string::npos)
        << "the fallback's initializer prices seven terms";
    EXPECT_NE(t.out.find("not the publishable fit (fallback is"), std::string::npos) << t.out;
    const auto initializers = [](const std::string& out) {
      std::size_t n = 0;
      for (std::size_t at = out.find("apple_complex{"); at != std::string::npos; at = out.find("apple_complex{", at + 1)) ++n;
      return n;
    };
    EXPECT_EQ(initializers(t.out), 1u) << t.out;
    std::remove(path.c_str());
    // Both rows' chains owed (passed, not checked): the fallback prints the one complex initializer, "row" none.
    const auto simple_specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile, ResolveForm::Boundary, Row::Simple);
    const std::vector<check::SweepPoint> simple_points = synthetic_sitting_points(run, Row::Simple);
    const check::CostCalibration simple = check::calibrate_cost(simple_points, simple_specs[0].spec);
    ASSERT_EQ(simple.provenance, graph::Cost::Provenance::Calibrated) << simple.refusal;
    // (the sweep's guard cleared, its chain verdict not written)
    const std::string simple_owed = write_sitting("boundary-owed-simple", simple_specs, simple_points, &simple.envelope,
                                                  "", std::nullopt, std::nullopt, true);
    const std::string owed = write_sitting("boundary-fallback-owed-complex", specs, points, &fallback.envelope, "",
                                           std::nullopt, std::nullopt, true, kFallbackFit);
    const ToolRun o = run_refit({simple_owed, owed});
    EXPECT_NE(o.out.find("chain verdict owed"), std::string::npos) << o.out;
    EXPECT_EQ(initializers(o.out), 1u) << o.out;
    std::remove(owed.c_str());
    std::remove(simple_owed.c_str());
    // The verdict names the fallback over a row that is not its fit's (its digest differs): the named fit is checked,
    // never replaced by "row", so the pair is rejected.
    graph::Cost other = fallback.envelope;
    other.fixed = graph::Cost::Fs::fs(other.fixed.value() + 1000);
    const std::string differs = write_sitting("boundary-fallback-digest-complex", specs, points, &other, "", "",
                                              std::nullopt, true, kFallbackFit);
    const ToolRun d = run_refit({clean[Row::Simple], differs});
    EXPECT_EQ(d.exit, 8) << d.out;
    EXPECT_NE(d.out.find("{\"refit\": \"row_outcome\", \"row\": \"complex\", \"fit\": \"fallback\", \"outcome\": "
                         "\"digest_mismatch\"}"),
              std::string::npos)
        << d.out;
    std::remove(differs.c_str());
  }
  {  // the simple row's fallback, named by its verdict, refits and publishes the simple initializer without the term
    const auto specs = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile, ResolveForm::Boundary, Row::Simple);
    const std::vector<check::SweepPoint> points = synthetic_sitting_points(run, Row::Simple, kSimpleDepthThreadDataWords);
    const check::CostCalibration fallback = check::calibrate_cost(points, specs[1].spec);
    ASSERT_EQ(fallback.provenance, graph::Cost::Provenance::Calibrated) << fallback.refusal;
    const std::string path = write_sitting("boundary-fallback-simple", specs, points, &fallback.envelope, "", "",
                                           std::nullopt, true, kFallbackFit);
    const ToolRun t = run_refit({path, clean[Row::Complex]});
    EXPECT_EQ(t.exit, 0) << t.out;
    EXPECT_NE(t.out.find("{\"refit\": \"row_outcome\", \"row\": \"simple\", \"fit\": \"fallback\", \"outcome\": \"fitted\"}"),
              std::string::npos)
        << t.out;
    const std::size_t at = t.out.find("static const graph::Cost apple_simple{");
    ASSERT_NE(at, std::string::npos) << t.out;
    EXPECT_EQ(t.out.substr(at, t.out.find('\n', at) - at).find(kSimpleDepthThreadDataWords), std::string::npos)
        << "the fallback's initializer prices four terms";
    std::size_t n = 0;
    for (std::size_t i = t.out.find("apple_simple{"); i != std::string::npos; i = t.out.find("apple_simple{", i + 1)) ++n;
    EXPECT_EQ(n, 1u) << t.out;
    std::remove(path.c_str());
  }
  {  // an artifact written before the fallback (its specs "row" and "no-depth" alone) refits its "row" as before
    const auto all = overlay_calibration_specs(run, gpu::DeviceClass::AppleTile, ResolveForm::Boundary, Row::Complex);
    std::vector<check::NamedSpec> specs;
    for (const check::NamedSpec& n : all)
      if (n.name != kFallbackFit) specs.push_back(n);
    ASSERT_EQ(specs.size(), 2u);
    const std::vector<check::SweepPoint> points = synthetic_sitting_points(run, Row::Complex);
    const check::CostCalibration fit = check::calibrate_cost(points, specs[0].spec);
    ASSERT_EQ(fit.provenance, graph::Cost::Provenance::Calibrated) << fit.refusal;
    const std::string path = write_sitting("boundary-prefallback-complex", specs, points, &fit.envelope, "", "",
                                           std::nullopt, true);
    const ToolRun t = run_refit({clean[Row::Simple], path});
    EXPECT_EQ(t.exit, 0) << t.out;
    EXPECT_NE(t.out.find("{\"refit\": \"row_outcome\", \"row\": \"complex\", \"fit\": \"row\", \"outcome\": \"fitted\"}"),
              std::string::npos)
        << t.out;
    EXPECT_EQ(t.out.find("complex.fallback"), std::string::npos) << t.out;
    std::remove(path.c_str());
    // Only "fallback" may be absent: an artifact recording "row" and "fallback" but no "no-depth" is refused by name.
    std::vector<check::NamedSpec> no_comparison;
    for (const check::NamedSpec& n : all)
      if (n.name != "no-depth") no_comparison.push_back(n);
    ASSERT_EQ(no_comparison.size(), 2u);
    const std::string lacks = write_sitting("boundary-nodepthless-complex", no_comparison, points, &fit.envelope, "", "",
                                            std::nullopt, true);
    const ToolRun r = run_refit({clean[Row::Simple], lacks});
    EXPECT_EQ(r.exit, 1) << r.out;
    std::remove(lacks.c_str());
  }
  for (const auto& m : {clean, pending})
    for (const auto& [_, path] : m) std::remove(path.c_str());
  std::remove(digest_differs.c_str());
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
