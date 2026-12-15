// The stamp-free calibration (palladion/graph/check/calibrate.h): calibrate_cost on synthetic sweeps whose terms are
// known (the envelope, B, the rank condition, the single check, the input refusals; the checks the lanes' refit scripts
// held, ported), and on the trace device the brackets it measures through (dispatch_timing.h's run_times at Pass
// granularity, the empty bracket, the recorded counts, the commit cap) and measure_point. The trace device answers a
// Timestamp pass with its pass index, so a bracket measures the passes it spans plus one.
#include "palladion/graph/check/calibrate.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "../tests/support.h"
#include "palladion/gpu/trace.h"

namespace palladion::graph::check {
namespace {

using namespace test;

// ---- Synthetic sweeps ------------------------------------------------------------------------------------------

std::uint64_t taps_of(std::uint32_t r) { return (2 * std::uint64_t(r) + 1) * (2 * std::uint64_t(r) + 1) + 1; }

/// The true per-term prices a synthetic sweep is generated from, in picoseconds a unit of each column.
using Truth = std::map<std::string, double>;
// Chosen so every run's estimate is a whole number of nanoseconds (each chunk's pixels a multiple of 20): the synthetic
// medians are exact, and the fit recovers the terms to the picosecond.
const Truth kTruth{{"fixed", 4'000'000}, {"taps", 50}, {"texels", 250}};
constexpr std::uint64_t kB = 6'000;  // ns: the bracket constant every synthetic run carries

/// A chunk's columns at one dispatch, the filter's form: fixed, unit (rows), taps, texels.
std::vector<std::uint64_t> chunk_cols(std::uint32_t width, std::uint32_t rows, std::uint32_t radius) {
  const std::uint64_t px = std::uint64_t(width) * rows;
  return {1, rows, taps_of(radius) * px, px};
}

/// A point from its chunks (each at one dispatch, `dispatches` recorded), its median the truth's estimate plus kB,
/// rounded to whole nanoseconds, times `factor`; its empty bracket `empty_ns`.
SweepPoint make_point(const std::string& shape, bool growing, std::uint32_t pass,
                      const std::vector<std::vector<std::uint64_t>>& chunks, const Truth& truth = kTruth,
                      double factor = 1.0, std::uint64_t empty_ns = kB, std::uint32_t dispatches = 1,
                      std::uint32_t declared = 1, bool at_declared = false) {
  static const std::vector<std::string> names{"fixed", "unit", "taps", "texels"};
  SweepPoint p;
  p.shape = shape;
  p.growing = growing;
  p.chunks = std::uint32_t(chunks.size());
  p.pass = pass;
  p.eligible = true;
  p.device_class = gpu::DeviceClass::AppleTile;
  p.device = "apple_tile hardware, validation off";
  p.per_dispatch_columns = {"fixed"};
  p.declared_dispatches = declared;
  std::vector<std::uint64_t> sum(names.size(), 0);
  double ps = 0;
  for (const std::vector<std::uint64_t>& c : chunks) {
    p.chunk_columns.push_back(c);
    p.chunk_dispatches.push_back(dispatches);
    // The truth: each recorded dispatch pays the fixed term.
    std::vector<std::uint64_t> charged = c;
    charged[0] = dispatches;
    for (std::size_t k = 0; k < names.size(); ++k) {
      sum[k] += k == 0 && at_declared ? declared : charged[k];
      const auto t = truth.find(names[k]);
      if (t != truth.end()) ps += t->second * double(charged[k]);
    }
    p.extent += c[1];
  }
  for (std::size_t k = 0; k < names.size(); ++k) p.columns.push_back({names[k], sum[k]});
  const std::uint64_t ns = std::uint64_t(std::llround((ps / 1000.0 + double(kB)) * factor));
  p.samples_ns.assign(kTimingRepeats, ns);
  p.median_ps = median_of_ns(p.samples_ns);
  p.empty_samples_ns.assign(kTimingRepeats, empty_ns);
  p.empty_median_ps = median_of_ns(p.empty_samples_ns);
  p.chunk_units = growing && !chunks.empty() ? chunks[0][1] : 0;
  return p;
}

/// K equal chunks of width x rows at `radius`.
SweepPoint growing(std::uint32_t width, std::uint32_t rows, std::uint32_t radius, std::uint32_t k, std::uint32_t pass,
                   const Truth& truth = kTruth, std::uint64_t empty_ns = kB) {
  return make_point("grow." + std::to_string(width) + "x" + std::to_string(rows) + ".r" + std::to_string(radius), true, pass,
                    std::vector<std::vector<std::uint64_t>>(k, chunk_cols(width, rows, radius)), truth, 1.0, empty_ns);
}
/// A width x height raster split into K equal chunks.
SweepPoint split(std::uint32_t width, std::uint32_t height, std::uint32_t radius, std::uint32_t k, std::uint32_t pass,
                 const Truth& truth = kTruth, std::uint64_t empty_ns = kB) {
  return make_point("split." + std::to_string(width) + "x" + std::to_string(height) + ".r" + std::to_string(radius), false,
                    pass, std::vector<std::vector<std::uint64_t>>(k, chunk_cols(width, height / k, radius)), truth, 1.0,
                    empty_ns);
}

constexpr std::uint32_t kRadii[] = {1, 2, 4};
constexpr std::uint32_t kGrowK[] = {1, 4, 12, 36};
constexpr std::uint32_t kSplitK[] = {4, 12, 36};

/// The growing design: K equal chunks of 1920 x 16 and of 2560 x 8 at each radius, K in {1, 4, 12, 36}, over
/// `passes` passes (two chunk contents, so texels and the fixed term are not collinear).
std::vector<SweepPoint> growing_sweep(std::uint32_t passes = 2, const Truth& truth = kTruth, std::uint64_t empty_ns = kB) {
  std::vector<SweepPoint> out;
  for (std::uint32_t pass = 0; pass < passes; ++pass)
    for (std::uint32_t r : kRadii)
      for (std::uint32_t k : kGrowK) {
        out.push_back(growing(1920, 16, r, k, pass, truth, empty_ns));
        out.push_back(growing(2560, 8, r, k, pass, truth, empty_ns));
      }
  return out;
}
/// The split design: 2560 x 1440 and 3840 x 2160 split K ways at each radius, with one growing shape (and its K=1
/// run) for B and the single check.
std::vector<SweepPoint> split_sweep(std::uint32_t passes = 2, const Truth& truth = kTruth, std::uint64_t empty_ns = kB) {
  std::vector<SweepPoint> out;
  for (std::uint32_t pass = 0; pass < passes; ++pass) {
    for (std::uint32_t r : kRadii)
      for (std::uint32_t k : kSplitK) {
        out.push_back(split(2560, 1440, r, k, pass, truth, empty_ns));
        out.push_back(split(3840, 2160, r, k, pass, truth, empty_ns));
      }
    for (std::uint32_t k : kGrowK) out.push_back(growing(1920, 16, 1, k, pass, truth, empty_ns));
  }
  return out;
}

CalibrationSpec spec(std::vector<std::string> terms = {"fixed", "taps", "texels"}) {
  CalibrationSpec s;
  s.terms = std::move(terms);
  s.run_id = "test-run";
  s.device_class = gpu::DeviceClass::AppleTile;
  return s;
}

const TermFit& term(const CostCalibration& c, const std::string& name) {
  for (const TermFit& f : c.fit)
    if (f.name == name) return f;
  static const TermFit none;
  ADD_FAILURE() << "no term " << name;
  return none;
}

std::string all_lines(const CostCalibration& c) {
  std::string s;
  for (const std::string& l : c.lines) s += l + "\n";
  return s;
}

/// The envelope's estimate at a point (its columns priced by the fit's integer terms) and its target.
long double envelope_at(const CostCalibration& c, const SweepPoint& p) {
  long double e = 0;
  for (const TermFit& f : c.fit)
    for (const auto& [name, v] : p.columns)
      if (name == f.name) e += (long double)f.envelope_ps * (long double)v;
  return e;
}
long double target_of(const CostCalibration& c, const SweepPoint& p) {
  return (long double)*p.median_ps - (long double)c.bracket_ns * 1000 * p.brackets;
}

// ---- The fit ----------------------------------------------------------------------------------------------------

// Exact points give each term plus the headroom, rounded up, in both sweep designs: K equal chunks of fixed content
// (the total grows with K), and fixed totals split K ways. B comes out the true constant, from both readings.
TEST(Calibrate, ExactPointsRecoverTheTermsPlusHeadroomInBothSweepDesigns) {
  for (const auto& [design, points] : {std::pair{"growing", growing_sweep()}, std::pair{"split", split_sweep()}}) {
    const CostCalibration c = calibrate_cost(points, spec());
    ASSERT_FALSE(c.refused) << design << ": " << c.refusal;
    EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << design << ": " << c.refusal << "\n" << all_lines(c);
    EXPECT_NEAR(double(c.bracket_ns), double(kB), 1.0) << design;
    for (const auto& [name, v] : kTruth) {
      const double want = std::ceil(v * 1.1);
      EXPECT_NEAR(double(term(c, name).envelope_ps), want, want * 1e-3 + 1) << design << " " << name;
      EXPECT_TRUE(term(c, name).calibrated) << design << " " << name;
    }
    EXPECT_EQ(c.envelope.provenance, Cost::Provenance::Calibrated);
    EXPECT_EQ(c.envelope.fixed_ps, term(c, "fixed").envelope_ps);
    ASSERT_EQ(c.envelope.counts.size(), 2u);
    EXPECT_EQ(c.envelope.counts[0].first, "taps");
    EXPECT_EQ(c.envelope.counts[1].first, "texels");
    EXPECT_EQ(c.passes, (std::vector<std::uint32_t>{0, 1}));
    EXPECT_NE(all_lines(c).find("from run test-run, passes 0 and 1"), std::string::npos) << all_lines(c);
  }
}

// Rounding is up, to a whole picosecond, after the headroom: with medians off the nanosecond grid (a fixed term of
// 1,234,567 ps), every term is the least whole picosecond at or above its fit plus 10%.
TEST(Calibrate, EveryTermIsRoundedUpAfterTheHeadroom) {
  Truth t = kTruth;
  t["fixed"] = 1'234'567;
  t["taps"] = 33.3;
  const CostCalibration c = calibrate_cost(growing_sweep(2, t), spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  for (const TermFit& f : c.fit) {
    EXPECT_GE(double(f.envelope_ps), f.fitted_ps * 1.1 * (1 - 1e-12)) << f.name;
    EXPECT_LT(double(f.envelope_ps), f.fitted_ps * 1.1 + 1) << f.name;
  }
  EXPECT_NEAR(double(term(c, "fixed").envelope_ps), 1'358'024.0, 1'358'024.0 * 2e-3);
}

// Medians scattered below the generating form (up to 9%): the envelope covers every target of every pass with the
// headroom.
TEST(Calibrate, TheEnvelopeCoversEveryTargetWithItsHeadroom) {
  std::vector<SweepPoint> points = growing_sweep();
  for (std::size_t i = 0; i < points.size(); ++i) {
    SweepPoint& p = points[i];
    const double slack = double(i * 37 % 10) / 110.0;
    for (std::uint64_t& s : p.samples_ns) s = kB + std::uint64_t(double(s - kB) * (1 - slack));
    p.median_ps = median_of_ns(p.samples_ns);
  }
  const CostCalibration c = calibrate_cost(points, spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  for (const SweepPoint& p : points)
    EXPECT_GE(envelope_at(c, p), target_of(c, p) * 1.1L * (1 - 1e-9L)) << p.shape << " K=" << p.chunks;
}

// One outlying point raises only the terms that bind it, never every term by one multiplier: at least one term is not
// raised, and the summed envelope is below a uniform raise's.
TEST(Calibrate, AnOutlierRaisesOnlyTheTermsThatBindIt) {
  const std::vector<SweepPoint> exact_points = split_sweep();
  const CostCalibration exact = calibrate_cost(exact_points, spec());
  std::vector<SweepPoint> points = exact_points;
  // The largest radius's 4K frame in 36 chunks in pass 0, 50% slower (not a growing shape, so B stands).
  SweepPoint* worst = nullptr;
  for (SweepPoint& p : points)
    if (p.pass == 0 && p.shape == "split.3840x2160.r4" && p.chunks == 36) worst = &p;
  ASSERT_TRUE(worst);
  for (std::uint64_t& s : worst->samples_ns) s = kB + (s - kB) * 3 / 2;
  worst->median_ps = median_of_ns(worst->samples_ns);
  const CostCalibration c = calibrate_cost(points, spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_GE(envelope_at(c, *worst), target_of(c, *worst));
  std::size_t raised = 0;
  long double total = 0, uniform = 0;
  for (const SweepPoint& p : points) total += envelope_at(c, p), uniform += envelope_at(exact, p) * 1.5L;
  std::string terms;
  for (const TermFit& f : c.fit) {
    raised += f.envelope_ps > term(exact, f.name).envelope_ps;
    terms += f.name + " " + std::to_string(f.envelope_ps) + " (exact " + std::to_string(term(exact, f.name).envelope_ps) + "); ";
  }
  EXPECT_GE(raised, 1u) << terms << ": the outlier binds a term";
  EXPECT_LT(raised, c.fit.size()) << terms << ": not every term is raised";
  EXPECT_LT(total, uniform) << "a uniform raise prices every point 50% higher";
}

// A column collinear with another over the sweep (one radius: taps is 26 texels everywhere) leaves its term unfitted,
// named, and the Cost Provisional.
TEST(Calibrate, CollinearColumnsAreRefused) {
  std::vector<SweepPoint> points;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (std::uint32_t k : kGrowK) points.push_back(growing(1920, 16, 2, k, pass)), points.push_back(growing(2560, 8, 2, k, pass));
  const CostCalibration c = calibrate_cost(points, spec());
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_FALSE(term(c, "texels").fitted);
  EXPECT_NE(c.refusal.find("term 'texels' unfitted: its column is collinear with fixed, taps"), std::string::npos) << c.refusal;
  // A column constant over the sweep is indistinguishable from the bracket constant.
  std::vector<SweepPoint> one;
  for (std::uint32_t pass = 0; pass < 2; ++pass) one.push_back(split(2560, 1440, 1, 1, pass)), one.push_back(split(2560, 1440, 1, 4, pass));
  EXPECT_NE(calibrate_cost(one, spec()).refusal.find("constant over the sweep"), std::string::npos);
}

// One pass over the sweep is never Calibrated, by name; the fit is still printed.
TEST(Calibrate, ASinglePassIsRefusedAsCalibrated) {
  const CostCalibration c = calibrate_cost(growing_sweep(1), spec());
  EXPECT_FALSE(c.refused);
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_NE(c.refusal.find("a single-pass input is never Calibrated"), std::string::npos) << c.refusal;
}

// A term the envelope prices at 0 (a sweep whose kernel shows no texel term) is zero-priced: Provisional, named.
TEST(Calibrate, ATermAtZeroLeavesTheCostProvisional) {
  Truth t = kTruth;
  t["texels"] = 0;
  const CostCalibration c = calibrate_cost(growing_sweep(2, t), spec());
  EXPECT_EQ(term(c, "texels").envelope_ps, 0u);
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_NE(c.refusal.find("term 'texels' zero-priced"), std::string::npos) << c.refusal;
  // Fitted without it, the rest is Calibrated.
  EXPECT_EQ(calibrate_cost(growing_sweep(2, t), spec({"fixed", "taps"})).provenance, Cost::Provenance::Calibrated);
}

// A small price on a large count is kept: 0.000743 ps a tap over 1e10 taps is 7.4 us, so rounding keeps it as 1 ps
// rather than dropping a term every target needs.
TEST(Calibrate, ASmallPriceOnALargeCountIsKept) {
  std::vector<SweepPoint> points;
  const Truth t{{"fixed", 4'000'000}, {"taps", 0.000743}};
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (std::uint64_t scale : {1ull, 3ull})
      for (std::uint32_t k : kGrowK)
        points.push_back(make_point("huge" + std::to_string(scale), true, pass,
                                    std::vector<std::vector<std::uint64_t>>(k, {1, 16, scale * 10'000'000'000ull, 30'720}), t));
  const CostCalibration c = calibrate_cost(points, spec({"fixed", "taps"}));
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(term(c, "taps").envelope_ps, 1u) << all_lines(c);
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
}

// ---- B ---------------------------------------------------------------------------------------------------------

// B = min((i) the empty bracket's median, (ii) each growing shape's intercept), in both orders: a smaller empty bracket
// is taken, and a larger one is never taken where the intercept is smaller.
TEST(Calibrate, BIsTheSmallerOfTheEmptyBracketAndTheIntercept) {
  const CostCalibration small = calibrate_cost(growing_sweep(2, kTruth, 5'000), spec());
  EXPECT_EQ(small.bracket_ns, 5'000u);
  EXPECT_NE(small.bracket_source.find("(i)"), std::string::npos) << small.bracket_source;
  EXPECT_EQ(small.provenance, Cost::Provenance::Calibrated) << small.refusal;
  const CostCalibration large = calibrate_cost(growing_sweep(2, kTruth, 9'000), spec());
  EXPECT_NEAR(double(large.bracket_ns), double(kB), 1.0) << "the intercept, 6 us, below the empty bracket's 9 us";
  EXPECT_NE(large.bracket_source.find("(ii)"), std::string::npos) << large.bracket_source;
  EXPECT_EQ(large.empty_median_ns, std::optional<std::uint64_t>(9'000));
  for (const BracketReading& r : large.intercepts) EXPECT_NEAR(r.intercept_ns, double(kB), 1.0) << r.shape;
  EXPECT_NE(all_lines(large).find("(ii) grow.1920x16.r4"), std::string::npos) << all_lines(large);
}

// No growing shape (K equal chunks of fixed content at two K or more) at a granularity the points use: B is unconfirmed
// and nothing is Calibrated.
TEST(Calibrate, NoGrowingShapeIsRefusedAsCalibrated) {
  std::vector<SweepPoint> points;
  for (const SweepPoint& p : split_sweep())
    if (!p.growing) points.push_back(p);
  const CostCalibration c = calibrate_cost(points, spec());
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_NE(c.refusal.find("no growing shape read at node granularity"), std::string::npos) << c.refusal;
}

// An intercept more than a factor of 2 from the empty bracket's median: the disagreement is named and nothing is
// Calibrated (a stop for the coordinator); B is still the smaller.
TEST(Calibrate, AnInterceptThatDisagreesWithTheEmptyBracketIsRefused) {
  const CostCalibration c = calibrate_cost(growing_sweep(2, kTruth, 20'000), spec());
  EXPECT_NEAR(double(c.bracket_ns), double(kB), 1.0);
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_NE(c.refusal.find("B disagrees: the empty bracket's median (i) 20000 ns against the intercept (ii) 6000 ns"),
            std::string::npos)
      << c.refusal;
}

// A mixed run (chunks of unequal content, not a growing shape) is an ordinary point: the envelope covers it.
TEST(Calibrate, AMixedRunConstrainsTheEnvelope) {
  std::vector<SweepPoint> points = split_sweep();
  const CostCalibration before = calibrate_cost(points, spec());
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    points.push_back(make_point("mixed", false, pass, {chunk_cols(1920, 64, 4), chunk_cols(640, 8, 1), chunk_cols(3840, 2, 2)},
                                kTruth, 1.2));
  const CostCalibration c = calibrate_cost(points, spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
  for (const SweepPoint& p : points)
    if (p.shape == "mixed") {
      EXPECT_GE(envelope_at(c, p), target_of(c, p));
      EXPECT_LT(envelope_at(before, p), target_of(c, p)) << "the mixed run binds";
    }
}

// A mixed run's chunks enter the recorded ranges one by one, at their extremes (not the run's average): a chunk of 8
// texels and one of 4147200, the second recording 2 dispatches, so the fixed term's chunk range reaches 2.
TEST(Calibrate, AMixedRunsChunksBoundTheRangesAtTheirExtremes) {
  std::vector<SweepPoint> points = split_sweep();
  for (SweepPoint& p : points) p.declared_dispatches = 2;
  for (std::uint32_t pass = 0; pass < 2; ++pass) {
    SweepPoint m = make_point("mixed", false, pass, {chunk_cols(8, 1, 1), chunk_cols(3840, 1080, 4)}, kTruth, 1.2, kB, 1, 2);
    m.chunk_dispatches[1] = 2;
    m.columns[0].second += 1;  // the fixed column: 1 + 2 recorded dispatches
    points.push_back(m);
  }
  CalibrationSpec two = spec();
  two.dispatches = 2;
  const CostCalibration c = calibrate_cost(points, two);
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(term(c, "texels").chunk_min, 8.0);
  EXPECT_EQ(term(c, "texels").chunk_max, 4'147'200.0);
  EXPECT_EQ(term(c, "fixed").chunk_min, 1.0);
  EXPECT_EQ(term(c, "fixed").chunk_max, 2.0) << "a per-dispatch column times the chunk's recorded count";
}

// The two-pass floor holds whatever the spec asks: min_passes below 2 is raised to 2.
TEST(Calibrate, AMinPassesBelowTwoStillNeedsTwoPasses) {
  CalibrationSpec one = spec();
  one.min_passes = 1;
  const CostCalibration c = calibrate_cost(growing_sweep(1), one);
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_NE(c.refusal.find("a single-pass input is never Calibrated"), std::string::npos) << c.refusal;
}

// D is the measured template's declaration: the spec's must match it, D = 0 is refused, and so is a chunk recording
// more than D, each by name (a Cost declaring fewer than its chunks record would total under its own targets).
TEST(Calibrate, TheDeclaredDispatchesBoundTheRecordedAndMatchTheSpec) {
  const auto refused = [](std::vector<SweepPoint> points, const CalibrationSpec& s, const std::string& says) {
    const CostCalibration c = calibrate_cost(points, s);
    EXPECT_TRUE(c.refused) << says;
    EXPECT_NE(c.refusal.find(says), std::string::npos) << c.refusal;
    EXPECT_EQ(c.provenance, Cost::Provenance::Provisional) << says;
  };
  std::vector<SweepPoint> p = growing_sweep();
  p[3].chunk_dispatches.assign(p[3].chunks, 2);  // records 2 against a declared 1
  refused(p, spec(), "a chunk recorded 2 dispatches, above the declared Cost::dispatches 1");
  p = growing_sweep();
  for (SweepPoint& x : p) x.declared_dispatches = 2;
  refused(p, spec(), "the measured template declares 2 dispatches, the spec 1");
  p = growing_sweep();
  p[0].declared_dispatches = 0;
  refused(p, spec(), "declares 0 dispatches (Cost::dispatches unknown or 0)");
  p = growing_sweep();
  p[6].declared_dispatches = 3;
  refused(p, spec(), "points declare different Cost::dispatches");
  CalibrationSpec zero = spec();
  zero.dispatches = 0;
  refused(growing_sweep(), zero, "the spec declares 0 dispatches");
}

// ---- The recorded dispatches and the single check ----------------------------------------------------------------

// A kernel declaring 3 dispatches whose chunks record 1: charged at the recorded count, the fixed term comes out true;
// charged at the declared 3, it comes out a third, and the single check at the K=1 one-dispatch runs catches it.
TEST(Calibrate, TheFixedTermIsChargedAtTheRecordedDispatches) {
  const auto sweep = [](bool at_declared) {
    std::vector<SweepPoint> out;
    for (std::uint32_t pass = 0; pass < 2; ++pass)
      for (std::uint32_t r : kRadii)
        for (std::uint32_t k : kGrowK)
          for (const auto [w, h] : {std::pair{1920u, 16u}, std::pair{2560u, 8u}})
            out.push_back(make_point("grow." + std::to_string(w) + ".r" + std::to_string(r), true, pass,
                                     std::vector<std::vector<std::uint64_t>>(k, chunk_cols(w, h, r)), kTruth, 1.0, kB, 1, 3,
                                     at_declared));
    return out;
  };
  CalibrationSpec three = spec();
  three.dispatches = 3;
  const CostCalibration recorded = calibrate_cost(sweep(false), three);
  EXPECT_EQ(recorded.provenance, Cost::Provenance::Calibrated) << recorded.refusal;
  EXPECT_NEAR(term(recorded, "fixed").fitted_ps, kTruth.at("fixed"), 1e3);
  EXPECT_EQ(recorded.envelope.dispatches, 3u) << "the envelope declares the template's D";
  const CostCalibration declared = calibrate_cost(sweep(true), three);
  EXPECT_NEAR(term(declared, "fixed").fitted_ps, kTruth.at("fixed") / 3, 1e3) << "a third, charged at the declared 3";
  EXPECT_EQ(declared.provenance, Cost::Provenance::Provisional);
  EXPECT_NE(declared.refusal.find("the single check fails at grow.1920.r1 K=1"), std::string::npos) << declared.refusal;
}

// With no K=1 one-dispatch run in a pass, the per-dispatch terms (the fixed term here) stay Provisional, named.
TEST(Calibrate, NoOneDispatchRunLeavesThePerDispatchTermsProvisional) {
  std::vector<SweepPoint> points;
  for (const SweepPoint& p : growing_sweep())
    if (!(p.chunks == 1 && p.pass == 1)) points.push_back(p);
  // Pass 1 lost its K=1 runs, so pass 0 must lose them too to keep the passes complete.
  std::vector<SweepPoint> kept;
  for (const SweepPoint& p : points)
    if (p.chunks != 1) kept.push_back(p);
  const CostCalibration c = calibrate_cost(kept, spec());
  EXPECT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_FALSE(term(c, "fixed").calibrated);
  EXPECT_TRUE(term(c, "taps").calibrated);
  EXPECT_NE(c.refusal.find("term 'fixed' a per-dispatch term with neither form of the single check (a K=1 one-dispatch run, "
                           "or a K=1 whole-chunk bound) in sweep pass 0, 1"),
            std::string::npos)
      << c.refusal;
  EXPECT_EQ(c.single_forms, (std::map<std::uint32_t, SingleForm>{{0, SingleForm::None}, {1, SingleForm::None}}));
}

// ---- The single check's second form: the whole-chunk bound -------------------------------------------------------

/// The growing design for a template declaring 2 dispatches, its chunks in sweep pass `pass` each recording
/// `recorded(pass)` (the truth pays the fixed term per recorded dispatch), with a third, small chunk content (80 x 2):
/// the whole-chunk bound prices the fixed term once in the single figure and twice in a run, so with large chunks
/// alone the envelope covers it more cheaply through texels and leaves the fixed term zero-priced (Provisional, named).
std::vector<SweepPoint> two_dispatch_sweep(const std::function<std::uint32_t(std::uint32_t)>& recorded) {
  std::vector<SweepPoint> out;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (std::uint32_t r : kRadii)
      for (std::uint32_t k : kGrowK)
        for (const auto [w, h] : {std::pair{1920u, 16u}, std::pair{2560u, 8u}, std::pair{80u, 2u}})
          out.push_back(make_point("grow." + std::to_string(w) + "x" + std::to_string(h) + ".r" + std::to_string(r), true, pass,
                                   std::vector<std::vector<std::uint64_t>>(k, chunk_cols(w, h, r)), kTruth, 1.0, kB,
                                   recorded(pass), 2));
  return out;
}
/// The row's single figure at a K = 1 point's chunk (its columns at one dispatch).
long double single_at(const CostCalibration& c, const SweepPoint& p) {
  long double e = 0;
  for (const TermFit& f : c.fit)
    for (std::size_t k = 0; k < p.columns.size(); ++k)
      if (p.columns[k].first == f.name) e += (long double)f.envelope_ps * (long double)p.chunk_columns[0][k];
  return e;
}

// A template whose every chunk records 2 dispatches (grid and seam on each record call, no split in production) has
// no one-dispatch run: its K = 1 whole-chunk bracket bounds each dispatch inside it, so single >= median - B there,
// entered as a constraint of the envelope, proves `single` in each pass, recorded as that form.
TEST(Calibrate, ATwoDispatchTemplatesOneChunkRunProvesSingleByTheWholeChunkBound) {
  CalibrationSpec two = spec();
  two.dispatches = 2;
  const std::vector<SweepPoint> points = two_dispatch_sweep([](std::uint32_t) { return 2u; });
  const CostCalibration c = calibrate_cost(points, two);
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
  EXPECT_EQ(c.single_forms, (std::map<std::uint32_t, SingleForm>{{0, SingleForm::WholeChunkBound}, {1, SingleForm::WholeChunkBound}}));
  std::size_t ones = 0;
  for (const SweepPoint& p : points)
    if (p.chunks == 1) {
      ++ones;
      EXPECT_GE(single_at(c, p), target_of(c, p)) << p.shape << " pass " << p.pass;
    }
  EXPECT_EQ(ones, 2u * 3 * 3);
  EXPECT_NE(all_lines(c).find("single proved in sweep pass 0 by the whole-chunk bound"), std::string::npos) << all_lines(c);
}

// One pass proved each way (its K = 1 runs recording one dispatch in pass 0, two in pass 1): recorded as such.
TEST(Calibrate, AMixedRowRecordsEachPassesFormOfTheSingleCheck) {
  CalibrationSpec two = spec();
  two.dispatches = 2;
  const std::vector<SweepPoint> points = two_dispatch_sweep([](std::uint32_t pass) { return pass == 0 ? 1u : 2u; });
  const CostCalibration c = calibrate_cost(points, two);
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
  EXPECT_EQ(c.single_forms, (std::map<std::uint32_t, SingleForm>{{0, SingleForm::OneDispatchRun}, {1, SingleForm::WholeChunkBound}}));
  const std::string lines = all_lines(c);
  EXPECT_NE(lines.find("single proved in sweep pass 0 by a one-dispatch run"), std::string::npos) << lines;
  EXPECT_NE(lines.find("single proved in sweep pass 1 by the whole-chunk bound"), std::string::npos) << lines;
}

// ---- The input, refused ------------------------------------------------------------------------------------------

TEST(Calibrate, IneligibleOrMalformedInputIsRefused) {
  const auto refused = [](std::vector<SweepPoint> points, const std::string& says) {
    const CostCalibration c = calibrate_cost(points, spec());
    EXPECT_TRUE(c.refused) << says;
    EXPECT_NE(c.refusal.find(says), std::string::npos) << c.refusal;
    EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  };
  std::vector<SweepPoint> p = growing_sweep();
  p[3].eligible = false;
  p[3].device = "apple_tile trace, validation off";
  refused(p, "ineligible timings (apple_tile trace");
  p = growing_sweep();
  p[2].device_class = gpu::DeviceClass::VulkanCore;
  refused(p, "measured on vulkan_core, not apple_tile");
  p = growing_sweep();
  p[2].samples_ns.pop_back();
  p[2].median_ps = median_of_ns(p[2].samples_ns);
  refused(p, "6 samples, fewer than 7");
  p = growing_sweep();
  p[4].median_ps = 0;
  refused(p, "a median of 0 ps, its samples' is");
  p = growing_sweep();
  p[4].median_ps.reset();
  refused(p, "no median");
  p = growing_sweep();
  p[5].chunk_dispatches.clear();
  refused(p, "a chunk whose recorded dispatch count is unknown");
  p = growing_sweep();
  p[5].refusal = "grow K=4: execution 0: submission 0 makes 13 commits";
  refused(p, "a point not measured");
  p = growing_sweep();
  p.erase(p.end() - 1);
  refused(p, "they differ (an incomplete sweep)");
  p = growing_sweep();
  p.push_back(p[0]);
  refused(p, "the point twice in one pass over the sweep");
  p = growing_sweep();
  p[1].columns.clear();
  refused(p, "no run-sum columns");
}

// ---- The linear program ------------------------------------------------------------------------------------------

/// The least summed estimate over every vertex of {c >= 0, X c >= t}: an independent solve of the envelope's program.
double brute_minimum(const std::vector<std::vector<double>>& X, const std::vector<double>& t) {
  const std::size_t n = X[0].size(), m = X.size();
  std::vector<std::vector<double>> A = X;
  std::vector<double> b = t;
  for (std::size_t i = 0; i < n; ++i) {
    std::vector<double> e(n, 0.0);
    e[i] = 1;
    A.push_back(e);
    b.push_back(0);
  }
  double best = std::numeric_limits<double>::infinity();
  const std::size_t rows = A.size();
  std::vector<std::size_t> pick(n);
  std::function<void(std::size_t, std::size_t)> choose = [&](std::size_t at, std::size_t from) {
    if (at == n) {
      // Solve the n x n system by Gaussian elimination.
      std::vector<std::vector<double>> M(n, std::vector<double>(n + 1));
      for (std::size_t r = 0; r < n; ++r) {
        for (std::size_t c = 0; c < n; ++c) M[r][c] = A[pick[r]][c];
        M[r][n] = b[pick[r]];
      }
      for (std::size_t c = 0; c < n; ++c) {
        std::size_t piv = c;
        for (std::size_t r = c; r < n; ++r)
          if (std::fabs(M[r][c]) > std::fabs(M[piv][c])) piv = r;
        if (std::fabs(M[piv][c]) < 1e-12) return;
        std::swap(M[piv], M[c]);
        for (std::size_t r = 0; r < n; ++r)
          if (r != c) {
            const double f = M[r][c] / M[c][c];
            for (std::size_t k = c; k <= n; ++k) M[r][k] -= f * M[c][k];
          }
      }
      std::vector<double> x(n);
      for (std::size_t c = 0; c < n; ++c) x[c] = M[c][n] / M[c][c];
      for (double v : x)
        if (v < -1e-9) return;
      double sum = 0;
      for (std::size_t j = 0; j < m; ++j) {
        double e = 0;
        for (std::size_t c = 0; c < n; ++c) e += X[j][c] * x[c];
        if (e < t[j] * (1 - 1e-9) - 1e-9) return;
        sum += e;
      }
      best = std::min(best, sum);
      return;
    }
    for (std::size_t r = from; r < rows; ++r) pick[at] = r, choose(at + 1, r + 1);
  };
  choose(0, 0);
  return best;
}

// The envelope is the tightest: its summed estimate equals the best feasible vertex, found by enumeration, on small
// noisy cases; a least-squares fit raised to cover the largest residual (a uniform raise) is looser.
TEST(Calibrate, TheEnvelopeIsTheTightest) {
  std::mt19937 rng(7);
  for (int trial = 0; trial < 5; ++trial) {
    std::vector<std::vector<double>> X;
    std::vector<double> t;
    for (int j = 0; j < 16; ++j) {
      const double k = double(1 + rng() % 200), w = double(1 + rng() % 5000) * k;
      X.push_back({3.0, k, w});
      t.push_back((20'000.0 * 3 + 9'000.0 * k + 40.0 * w) * (1 + double(rng() % 400) / 1000.0));
    }
    const EnvelopeSolution c = envelope_lp(X, t);
    ASSERT_TRUE(c) << c.why;
    double sum = 0;
    for (std::size_t j = 0; j < X.size(); ++j) {
      double e = 0;
      for (std::size_t i = 0; i < 3; ++i) e += X[j][i] * c.terms[i];
      EXPECT_GE(e, t[j] * (1 - 1e-9)) << "trial " << trial << " point " << j;
      sum += e;
    }
    const double best = brute_minimum(X, t);
    EXPECT_NEAR(sum, best, best * 1e-6) << "trial " << trial;
    // A merely feasible envelope: least squares (its normal equations, solved), raised to cover the largest residual.
    double N[3][4] = {};
    for (std::size_t j = 0; j < X.size(); ++j)
      for (int a = 0; a < 3; ++a) {
        for (int b = 0; b < 3; ++b) N[a][b] += X[j][a] * X[j][b];
        N[a][3] += X[j][a] * t[j];
      }
    for (int col = 0; col < 3; ++col)
      for (int r = 0; r < 3; ++r)
        if (r != col) {
          const double f = N[r][col] / N[col][col];
          for (int k = col; k < 4; ++k) N[r][k] -= f * N[col][k];
        }
    double ls[3];
    for (int a = 0; a < 3; ++a) ls[a] = N[a][3] / N[a][a];
    double raise = 0, uni = 0;
    for (std::size_t j = 0; j < X.size(); ++j)
      raise = std::max(raise, t[j] / (ls[0] * X[j][0] + ls[1] * X[j][1] + ls[2] * X[j][2]));
    for (std::size_t j = 0; j < X.size(); ++j) uni += raise * (ls[0] * X[j][0] + ls[1] * X[j][1] + ls[2] * X[j][2]);
    EXPECT_GT(uni, best * 1.01) << "trial " << trial;
  }
  // A positive target on a row of zeros is infeasible.
  EXPECT_EQ(envelope_lp({{0, 0}, {1, 2}}, {5, 1}).status, EnvelopeSolution::Status::Infeasible);
}

// The limiting row is never skipped for its small scaled pivot: c1 >= 1e9 (row 0) leaves 1e8 c0 >= 1e12 - 1e9 (row 2),
// so c0 = 9990; skipping row 2's small entry for row 1's would step to (1e-10, 1e12), feasible but 9.9 times the
// optimum's summed estimate.
TEST(Calibrate, TheLimitingRowIsNeverSkippedForASmallPivot) {
  const EnvelopeSolution c = envelope_lp({{0, 1}, {1e14, 0}, {1e8, 1}, {0, 1e7}}, {1e9, 1e4, 1e12, 1e3});
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Optimal) << c.why;
  EXPECT_NEAR(c.terms[0], 9990.0, 1e-6);
  EXPECT_NEAR(c.terms[1], 1e9, 1e9 * 1e-12);
}

/// An independent oracle: the least objective (the first `objective_rows` rows' summed estimate) over every vertex of
/// {c >= 0, X c >= t}, each vertex solved on columns scaled to their largest entry with partial pivoting.
double oracle_minimum(const std::vector<std::vector<double>>& X, const std::vector<double>& t, std::size_t objective_rows) {
  const std::size_t n = X[0].size(), m = X.size();
  std::vector<double> scale(n, 0.0);
  for (const std::vector<double>& row : X)
    for (std::size_t i = 0; i < n; ++i) scale[i] = std::max(scale[i], row[i]);
  // Constraints a.u >= b on u = c * scale: each row with a positive target, then each bound u_i >= 0.
  std::vector<std::vector<double>> A;
  std::vector<double> b;
  for (std::size_t j = 0; j < m; ++j)
    if (t[j] > 0) {
      std::vector<double> a(n);
      for (std::size_t i = 0; i < n; ++i) a[i] = scale[i] > 0 ? X[j][i] / scale[i] : 0.0;
      A.push_back(a);
      b.push_back(t[j]);
    }
  for (std::size_t i = 0; i < n; ++i) {
    std::vector<double> e(n, 0.0);
    e[i] = 1;
    A.push_back(e);
    b.push_back(0);
  }
  double best = std::numeric_limits<double>::infinity();
  std::vector<std::size_t> pick(n);
  std::function<void(std::size_t, std::size_t)> choose = [&](std::size_t at, std::size_t from) {
    if (at < n) {
      for (std::size_t r = from; r < A.size(); ++r) pick[at] = r, choose(at + 1, r + 1);
      return;
    }
    std::vector<std::vector<double>> M(n, std::vector<double>(n + 1));
    for (std::size_t r = 0; r < n; ++r) {
      double big = 0;
      for (std::size_t c = 0; c < n; ++c) big = std::max(big, std::fabs(A[pick[r]][c]));
      for (std::size_t c = 0; c < n; ++c) M[r][c] = A[pick[r]][c] / big;
      M[r][n] = b[pick[r]] / big;
    }
    for (std::size_t c = 0; c < n; ++c) {
      std::size_t piv = c;
      for (std::size_t r = c; r < n; ++r)
        if (std::fabs(M[r][c]) > std::fabs(M[piv][c])) piv = r;
      if (std::fabs(M[piv][c]) < 1e-13) return;
      std::swap(M[piv], M[c]);
      for (std::size_t r = 0; r < n; ++r)
        if (r != c) {
          const double f = M[r][c] / M[c][c];
          for (std::size_t k = c; k <= n; ++k) M[r][k] -= f * M[c][k];
        }
    }
    std::vector<double> c(n);
    for (std::size_t i = 0; i < n; ++i) {
      const double u = M[i][n] / M[i][i];
      if (u < 0) {
        double umax = 0;
        for (std::size_t k = 0; k < n; ++k) umax = std::max(umax, std::fabs(M[k][n] / M[k][k]));
        if (u < -1e-9 * umax) return;
      }
      c[i] = scale[i] > 0 ? std::max(0.0, u) / scale[i] : 0.0;
    }
    double sum = 0;
    for (std::size_t j = 0; j < m; ++j) {
      double e = 0;
      for (std::size_t i = 0; i < n; ++i) e += X[j][i] * c[i];
      if (t[j] > 0 && e < t[j] * (1 - 1e-9)) return;
      if (j < objective_rows) sum += e;
    }
    best = std::min(best, sum);
  };
  choose(0, 0);
  return best;
}

// Many small programs whose entries and targets spread over 15 decades, some entries 0, in both row orders and with
// the objective summing only the first rows: the envelope's optimum equals the oracle's.
TEST(Calibrate, TheEnvelopeMatchesVertexEnumerationOnSpreadPrograms) {
  std::mt19937 rng(11);
  std::uniform_real_distribution<double> decade(0.0, 15.0), unit(1.0, 10.0), coin(0.0, 1.0);
  std::size_t solved = 0;
  for (int trial = 0; trial < 300; ++trial) {
    const std::size_t n = 1 + rng() % 3, m = 2 + rng() % 7;
    std::vector<std::vector<double>> X(m, std::vector<double>(n));
    std::vector<double> t(m);
    for (std::size_t j = 0; j < m; ++j) {
      for (std::size_t i = 0; i < n; ++i) X[j][i] = coin(rng) < 0.3 ? 0.0 : std::pow(10.0, decade(rng)) * unit(rng);
      X[j][rng() % n] = std::pow(10.0, decade(rng)) * unit(rng);  // every row reaches a column
      t[j] = coin(rng) < 0.1 ? 0.0 : std::pow(10.0, decade(rng)) * unit(rng);
    }
    const std::size_t objective_rows = trial % 3 == 0 ? 1 + rng() % m : m;
    for (const bool flip : {false, true}) {
      std::vector<std::vector<double>> Y = X;
      std::vector<double> u = t;
      if (flip) {
        std::reverse(Y.begin(), Y.begin() + std::ptrdiff_t(objective_rows));
        std::reverse(u.begin(), u.begin() + std::ptrdiff_t(objective_rows));
        std::reverse(Y.begin() + std::ptrdiff_t(objective_rows), Y.end());
        std::reverse(u.begin() + std::ptrdiff_t(objective_rows), u.end());
      }
      const EnvelopeSolution c = envelope_lp(Y, u, objective_rows);
      ASSERT_EQ(c.status, EnvelopeSolution::Status::Optimal) << "trial " << trial << " flip " << flip << ": " << c.why;
      double sum = 0;
      for (std::size_t j = 0; j < m; ++j) {
        double e = 0;
        for (std::size_t i = 0; i < n; ++i) e += Y[j][i] * c.terms[i];
        EXPECT_GE(e, u[j] * (1 - 1e-9)) << "trial " << trial << " flip " << flip << " row " << j;
        if (j < objective_rows) sum += e;
      }
      const double best = oracle_minimum(Y, u, objective_rows);
      EXPECT_NEAR(sum, best, std::max(best, 1e-300) * 1e-6) << "trial " << trial << " flip " << flip << " n " << n << " m " << m;
      ++solved;
    }
  }
  EXPECT_EQ(solved, 600u);
}

// Columns of very different magnitude across rows leave a scaled pivot of 1e-12: still feasible, its optimum 1.
TEST(Calibrate, ASmallScaledPivotIsNotReadAsInfeasible) {
  const EnvelopeSolution c = envelope_lp({{1}, {1e12}}, {1, 1});
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Optimal) << "feasible: c = 1 covers both rows; " << c.why;
  EXPECT_NEAR(c.terms[0], 1.0, 1e-9);
  // The same shape at other spreads, both orders of the rows.
  for (const double big : {1e3, 1e6, 1e9, 1e15})
    for (const bool flip : {false, true}) {
      const std::vector<std::vector<double>> X = flip ? std::vector<std::vector<double>>{{big}, {1}} : std::vector<std::vector<double>>{{1}, {big}};
      const EnvelopeSolution e = envelope_lp(X, {1, 1});
      ASSERT_TRUE(e) << big << ": " << e.why;
      EXPECT_NEAR(e.terms[0], 1.0, 1e-9) << big;
    }
}

// ---- measure_point's metadata: the first judged execution's ----------------------------------------------------

/// One synthetic execution: its unit's empty bracket (1 ns) and run "x" (1 chunk of 10 units recording one dispatch,
/// 5 ns), declaring `declared` dispatches.
RunExecution synthetic_execution(std::uint32_t declared) {
  RunTimes t;
  t.timestamps = true;
  RunTime empty;
  empty.empty = true;
  empty.label = "empty bracket";
  empty.measured_ns = 1;
  RunTime r;
  r.label = "x";
  r.chunks = 1;
  r.units = 10;
  r.recorded = true;
  r.chunk_dispatches = {1};
  r.declared_dispatches = declared;
  r.columns = {{"fixed", 1}, {"unit", 10}};
  r.per_dispatch = {"fixed"};
  r.chunk_columns = {{1, 10}};
  r.measured_ns = 5;
  t.runs = {empty, r};
  return RunExecution{{t}, ""};
}

// A declaration that changes between judged executions while the recorded counts stay the same is refused by name; a
// warm-up's differing declaration is discarded with the warm-up, the point taking the first judged execution's.
TEST(Calibrate, MeasurePointTakesTheJudgedExecutionsDeclarationAndRefusesOneThatChanges) {
  World w;
  const PointShape shape{"x", true, RunGranularity::Node, [](const RunTime& r) { return r.label == "x"; }};
  std::uint32_t call = 0;
  const SweepPoint changed = measure_point(w.td->device(), [&] { return synthetic_execution(call++ == 3 ? 2 : 1); }, 10, 1, 0, shape);
  EXPECT_NE(changed.refusal.find("its declared Cost::dispatches changes across the judged executions (1 in execution 1, 2 in "
                                 "execution 3)"),
            std::string::npos)
      << changed.refusal;
  call = 0;
  const SweepPoint warm = measure_point(w.td->device(), [&] { return synthetic_execution(call++ == 0 ? 2 : 1); }, 10, 1, 0, shape);
  EXPECT_EQ(warm.refusal, "");
  EXPECT_EQ(warm.declared_dispatches, 1u) << "the first judged execution's, not the warm-up's";
}

// ---- On the trace device: the brackets measured through ----------------------------------------------------------

constexpr gpu::Access R = gpu::Access::Read, W = gpu::Access::Write;
constexpr std::uint32_t kC = gpu::kStageCompute;

/// A frame kind reading `in` with its entity kept.
NodeKind frame_kind(std::string id, std::vector<ParamDecl> params) {
  NodeKind k;
  k.id = std::move(id);
  k.stage = Stage::Frame;
  k.inputs = {port("in", display())};
  k.params = std::move(params);
  k.output = as_port(0);
  k.entity = EntityRule::Keep;
  return k;
}

/// Beside register_exec's kinds:
///   t.three  `items`: three passes "a", "b", "c", each cut along the count `items` (finest 8; 1 us and 10 us an item),
///            each from the last's scratch into its own, and a "combine" into the output (1 us): three templates of
///            nearly the same K, as M3's expression node has
///   t.deep   `calls`: one compute pass whose Cost declares 3 dispatches (1 us each) and whose record call makes `calls`
void register_calibration_kinds(Registry& r) {
  const PortForms rgba{"t.rgba16", "", {}};
  r.add_kind(frame_kind("t.three", {u32("items")}));
  Implementation three = impl("t.three", "t.three", "", rgba, [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.slots = {bytes("a"), bytes("b"), bytes("c")};
    f.passes = {pass("a", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                pass("b", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::own(1), W, kC)}),
                pass("c", gpu::PassKind::Compute, {use(SlotRef::own(1), R, kC), use(SlotRef::own(2), W, kC)}),
                pass("combine", gpu::PassKind::Compute, {use(SlotRef::own(2), R, kC), use(SlotRef::output(), W, kC)})};
    for (std::size_t t = 0; t < 3; ++t) {
      f.passes[t].cost = Cost{1'000'000, 10'000'000, {}};
      f.passes[t].cut = CutAxis{"items", 8, std::nullopt};
    }
    f.passes[3].cost = Cost{1'000'000, 0, {}};
    return f;
  });
  three.exec.record = [](RecordContext& c) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    if (!c.pipelines.empty()) e->dispatch(c.pipelines[0], nullptr, 0, 1);
    e->end();
  };
  three.exec.sizes = [](const SizeContext& c) {
    Sizes z;
    z.slots = {64, 64, 64};
    z.counts = {{"items", c.nodes[0]->params[0].u, std::nullopt}};
    return z;
  };
  add(r, std::move(three));
  line(r, "t.three", {"t.three"});

  r.add_kind(frame_kind("t.deep", {u32("calls")}));
  Implementation deep = impl("t.deep", "t.deep", "", rgba, [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
    f.passes[0].cost = Cost{1'000'000, 0, {}};
    f.passes[0].cost->dispatches = 3;
    return f;
  });
  deep.exec.record = [](RecordContext& c) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    for (std::uint32_t k = 0; k < c.nodes[0]->params[0].u && !c.pipelines.empty(); ++k) e->dispatch(c.pipelines[0], nullptr, 0, 1);
    e->end();
  };
  add(r, std::move(deep));
  line(r, "t.deep", {"t.deep"});
}

Params items(std::uint32_t n) { return {Value::u32(n)}; }

/// Brackets around t.three alone (InstanceContext::bracket_only): its run and the empty pair within the commit cap.
bool three_only(const Work& w) { return w.implementation == "t.three"; }

/// A world with the calibration kinds (and register_exec's regional ones, for a run whose bands interleave).
struct CalWorld : World {
  CalWorld() : World(false, gpu::DeviceClass::VulkanCore, options()) { register_calibration_kinds(r); }
  static ExecOptions options() {
    ExecOptions o;
    o.regional = true;
    return o;
  }
};

/// A graph instantiated in a CalWorld, run `executions` times on the trace device, each execution's frame-unit
/// run_times read in its wait with its recorded counts.
struct Measured {
  CalWorld w;
  Graph g;
  ResolvedPreset pr;
  Planned p;
  std::unique_ptr<FixedResolver> res;
  InstanceContext ctx;
  Instantiated in;
  std::vector<std::vector<std::uint32_t>> recorded;  // per unit, per pass
  Measured(const std::vector<std::pair<std::string, Params>>& mids, const std::vector<std::pair<std::string, std::uint64_t>>& tuning,
           const std::function<void(InstanceContext&)>& more) {
    g = chain(*w.snapshot(), mids);
    pr = w.preset(tuning);
    p = plan_of(g, pr, w.r);
    if (!p.plan) {
      ADD_FAILURE() << p.error;
      return;
    }
    res = std::make_unique<FixedResolver>(w.td->device(), Answer::Keep);
    ctx = w.context(g, p.canonical, *p.plan, pr, *res);
    if (more) more(ctx);
    ctx.recorded_dispatches = [this](std::uint32_t u, std::uint32_t pass, std::uint64_t n) {
      recorded[u][pass] = std::uint32_t(n);
    };
    in = instantiate(ctx);
  }
  /// One execution: run_times of every unit at `g`, with the recorded counts where they were counted.
  RunExecution execute(RunGranularity granularity) {
    RunExecution x;
    if (!in.instance) {
      x.error = in.error;
      return x;
    }
    recorded.assign(in.instance->units.size(), {});
    for (std::size_t u = 0; u < recorded.size(); ++u) recorded[u].assign(in.instance->units[u].passes.size(), 0);
    Runner run(*w.td);
    std::string e;
    if (run.run(*in.instance, ctx, &e).empty()) {
      x.error = e;
      return x;
    }
    for (std::uint32_t u = 0; u < in.instance->units.size(); ++u)
      x.units.push_back(run_times(w.td->device(), *in.instance, u, *run.recordings[u], "measured", granularity,
                                  ctx.count_dispatches ? &recorded[u] : nullptr));
    run.release();
    return x;
  }
};

// Per-pass brackets on a three-pass node: one Timestamp pair around each template's four chunks, nothing inside, so
// run_times at Pass granularity reads three runs of four (and the combine's of one), and judge_runs gives three medians.
// Bracketing every node too (g.fill's and g.encode's) would pass the commit cap: 15 commits, refused by name.
TEST(CalibrateTrace, PerPassBracketsOnAThreePassNodeGiveThreeMedians) {
  {
    Measured all({{"t.three", items(100)}}, {{"dispatch_ns", 330'000}}, [](InstanceContext& c) {
      c.time_each_pass = true;
      c.empty_bracket = true;
    });
    ASSERT_TRUE(all.in.instance) << all.in.error;
    const RunExecution x = all.execute(RunGranularity::Pass);
    ASSERT_FALSE(x.units.empty());
    EXPECT_NE(x.units.back().error.find("makes 15 commits"), std::string::npos) << x.units.back().error;
  }
  Measured m({{"t.three", items(100)}}, {{"dispatch_ns", 330'000}}, [](InstanceContext& c) {
    c.time_each_pass = true;
    c.empty_bracket = true;
    c.count_dispatches = true;
    c.bracket_only = three_only;
  });
  ASSERT_TRUE(m.in.instance) << m.in.error;
  std::vector<std::vector<RunTime>> executions;
  for (std::size_t e = 0; e < kTimingWarmups + kTimingRepeats; ++e) {
    const RunExecution x = m.execute(RunGranularity::Pass);
    ASSERT_EQ(x.error, "");
    std::vector<RunTime> runs;
    for (const RunTimes& t : x.units) {
      ASSERT_EQ(t.error, "");
      runs.insert(runs.end(), t.runs.begin(), t.runs.end());
    }
    executions.push_back(runs);
  }
  std::map<std::string, const RunTime*> three;
  for (const RunTime& r : executions.back())
    if (r.implementation == "t.three") three[r.label.substr(r.label.rfind('.') + 1)] = &r;
  ASSERT_EQ(three.size(), 4u) << "a, b, c and combine";
  for (const char* t : {"a", "b", "c"}) {
    EXPECT_EQ(three[t]->chunks, 4u) << t;
    EXPECT_EQ(three[t]->measured_ns, std::optional<std::uint64_t>(5)) << t << ": four chunks between its two stamps";
    EXPECT_EQ(three[t]->chunk_dispatches, (std::vector<std::uint32_t>{1, 1, 1, 1})) << t;
    ASSERT_FALSE(three[t]->columns.empty()) << t;
    EXPECT_EQ(three[t]->columns[0], (std::pair<std::string, std::uint64_t>{"fixed", 4})) << t;
    EXPECT_EQ(three[t]->columns[1], (std::pair<std::string, std::uint64_t>{"unit", 100})) << t << ": 32, 32, 32 and 4 items";
  }
  EXPECT_EQ(three["combine"]->chunks, 1u);
  const RunJudgement j = judge_runs(m.w.td->device(), "three", executions, RunGranularity::Pass, RunJudgeOptions{1});
  EXPECT_EQ(j.error, "");
  std::size_t medians = 0;
  for (const RunVerdict& v : j.runs)
    if (v.run.implementation == "t.three" && v.run.chunks == 4) {
      ++medians;
      EXPECT_EQ(v.median_ps, std::optional<std::uint64_t>(5'000));
      EXPECT_EQ(v.empty_median_ps, std::optional<std::uint64_t>(1'000));
    }
  EXPECT_EQ(medians, 3u);
}

// Where a template's dispatches interleave with another's (a run's stages, band by band), time_each_pass refuses the
// instance by name rather than reorder production.
TEST(CalibrateTrace, InterleavedChunksAreRefused) {
  CalWorld w;
  const Graph g = chain(*w.snapshot(), {{"t.blur", amount(1)}, {"t.tint", tint(0.3f)}, {"t.blur", amount(2)}});
  const ResolvedPreset pr = w.preset({{"band_bytes", 1}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  {
    const Instantiated plain = instantiate(ctx);
    ASSERT_TRUE(plain.instance) << plain.error;
    ASSERT_FALSE(plain.instance->units.back().runs.empty()) << "a run of the three, banded";
    ASSERT_GT(plain.instance->units.back().runs[0].bands, 1u);
  }
  ctx.time_each_pass = true;
  const Instantiated in = instantiate(ctx);
  ASSERT_FALSE(in.instance);
  EXPECT_NE(in.error.find("time_each_pass"), std::string::npos) << in.error;
  EXPECT_NE(in.error.find("not consecutive in the unit's order"), std::string::npos) << in.error;
}

// A node bracketed only in part is never read as a node's run: per pass (each bracket one template's 4 of the node's
// 13 dispatches), read at Node granularity, refused by name. (Per dispatch, 26 stamps, it passes the commit cap first.)
TEST(CalibrateTrace, ANodeBracketedInPartIsNotReadAsARun) {
  Measured m({{"t.three", items(100)}}, {{"dispatch_ns", 330'000}}, [&](InstanceContext& c) {
    c.time_each_pass = true;
    c.bracket_only = three_only;
  });
  ASSERT_TRUE(m.in.instance) << m.in.error;
  const RunExecution x = m.execute(RunGranularity::Node);
  ASSERT_EQ(x.error, "");
  std::string errors;
  for (const RunTimes& t : x.units) errors += t.error;
  EXPECT_NE(errors.find("holds 4 of its nodes' 13 dispatches"), std::string::npos) << errors;
  EXPECT_NE(errors.find("not a node's bracket"), std::string::npos) << errors;
}

// The fixed column is charged at the dispatches each chunk recorded: t.deep declares 3 and records 1, so its run's
// fixed column is 1 (its site's estimate still charges the declared 3); without the counts, 3.
TEST(CalibrateTrace, TheFixedColumnCountsTheRecordedDispatches) {
  for (const bool counted : {true, false}) {
    Measured m({{"t.deep", items(1)}}, {{"timed", 1}}, [&](InstanceContext& c) {
      c.empty_bracket = true;
      c.count_dispatches = counted;
    });
    ASSERT_TRUE(m.in.instance) << m.in.error;
    const RunExecution x = m.execute(RunGranularity::Node);
    ASSERT_EQ(x.error, "");
    const RunTime* deep = nullptr;
    for (const RunTimes& t : x.units)
      for (const RunTime& r : t.runs)
        if (r.implementation == "t.deep") deep = &r;
    ASSERT_TRUE(deep);
    EXPECT_EQ(deep->recorded, counted);
    ASSERT_FALSE(deep->columns.empty());
    EXPECT_EQ(deep->columns[0].second, counted ? 1u : 3u) << "counted " << counted;
    EXPECT_EQ(deep->estimate_ps, 3'000'000u) << "the totals keep the declared 3";
    EXPECT_EQ(deep->declared_dispatches, 3u) << "D, the template's declaration, carried for the fit";
    EXPECT_EQ(deep->chunk_columns, (std::vector<std::vector<std::uint64_t>>{{1, 0}}));
  }
}

// measure_point on the trace device: measured over 1 + 7 executions, but ineligible (a trace device's timings are never
// fitted); refused by name where the recording exceeds 12 commits or a chunk's recorded count is unknown.
TEST(CalibrateTrace, MeasurePointMeasuresRefusesAndMarksTraceTimingsIneligible) {
  const auto pick = [](const RunTime& r) { return r.implementation == "t.three"; };
  {
    Measured m({{"t.three", items(100)}}, {{"dispatch_ns", 330'000}, {"timed", 1}}, [](InstanceContext& c) {
      c.empty_bracket = true;
      c.count_dispatches = true;
      c.bracket_only = three_only;
    });
    ASSERT_TRUE(m.in.instance) << m.in.error;
    std::size_t calls = 0;
    const SweepPoint p = measure_point(m.w.td->device(), [&] { return ++calls, m.execute(RunGranularity::Node); }, 301, 13, 1,
                                       PointShape{"three", false, RunGranularity::Node, pick});
    EXPECT_EQ(p.refusal, "");
    EXPECT_EQ(calls, kTimingWarmups + kTimingRepeats);
    EXPECT_EQ(p.samples_ns.size(), kTimingRepeats);
    EXPECT_EQ(p.median_ps, std::optional<std::uint64_t>(14'000)) << "13 dispatches between the stamps";
    EXPECT_EQ(p.empty_median_ps, std::optional<std::uint64_t>(1'000));
    EXPECT_FALSE(p.eligible);
    EXPECT_NE(p.device.find("trace"), std::string::npos) << p.device;
    EXPECT_EQ(p.chunk_dispatches.size(), 13u);
    EXPECT_TRUE(calibrate_cost(std::vector<SweepPoint>{p}, spec({"fixed", "unit"})).refused);
  }
  {
    Measured m({{"t.three", items(100)}}, {{"dispatch_ns", 330'000}, {"timed", 1}}, [](InstanceContext& c) {
      c.empty_bracket = true;
      c.bracket_only = three_only;
    });
    const SweepPoint p = measure_point(m.w.td->device(), [&] { return m.execute(RunGranularity::Node); }, 301, 13, 0,
                                       PointShape{"three", false, RunGranularity::Node, pick});
    EXPECT_NE(p.refusal.find("a chunk whose recorded dispatch count is unknown"), std::string::npos) << p.refusal;
  }
  {
    // Seven nodes, each bracketed, and the empty pair: 16 stamps in one submission.
    Measured m({{"t.three", items(100)}, {"t.blur", amount(1)}, {"t.blur", amount(1)}, {"t.blur", amount(1)}, {"t.blur", amount(1)}},
               {{"dispatch_ns", 330'000}, {"timed", 1}, {"band_bytes", 0}}, [](InstanceContext& c) {
                 c.empty_bracket = true;
                 c.count_dispatches = true;
               });
    ASSERT_TRUE(m.in.instance) << m.in.error;
    std::size_t calls = 0;
    const SweepPoint p = measure_point(m.w.td->device(), [&] { return ++calls, m.execute(RunGranularity::Node); }, 301, 13, 0,
                                       PointShape{"three", false, RunGranularity::Node, pick});
    EXPECT_NE(p.refusal.find("above kCalibrationMaxCommits (12"), std::string::npos) << p.refusal;
    EXPECT_EQ(calls, 1u) << "refused at the first execution: the point is not measured";
    EXPECT_TRUE(p.samples_ns.empty());
  }
}

}  // namespace
}  // namespace palladion::graph::check
