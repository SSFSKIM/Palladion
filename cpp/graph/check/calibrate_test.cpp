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
  // An unscattered tiny shape reads B (the scattered long shapes' intercepts do not qualify).
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (std::uint32_t r : kRadii)
      for (std::uint32_t k : kGrowK) points.push_back(growing(80, 2, r, k, pass));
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
  // A column constant over the sweep is indistinguishable from the bracket constant: here a positive run total of 36 at
  // every point, spread as 36 / K over its K chunks (the growing shapes confirm B).
  std::vector<SweepPoint> idle = growing_sweep();
  for (SweepPoint& p : idle) {
    p.columns.push_back({"idle", 36});
    for (std::vector<std::uint64_t>& c : p.chunk_columns) c.push_back(36 / p.chunks);
  }
  const CostCalibration constant = calibrate_cost(idle, spec({"fixed", "taps", "texels", "idle"}));
  EXPECT_NE(constant.refusal.find("term 'idle' unfitted: its column is constant over the sweep"), std::string::npos)
      << constant.refusal;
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
  EXPECT_TRUE(c.refused) << "the bracket stop stops the fit";
  EXPECT_TRUE(c.fit.empty());
  EXPECT_NE(c.refusal.find("no qualifying intercept at node granularity"), std::string::npos) << c.refusal;
}

// A growing sweep at two K alone reads no standard error, so no intercept qualifies: the fit stops before any envelope,
// the bracket reason kept, every reading printed.
TEST(Calibrate, AGrowingSweepAtTwoKIsStoppedBeforeTheFit) {
  std::vector<SweepPoint> points;
  for (const SweepPoint& p : growing_sweep())
    if (p.chunks == 4 || p.chunks == 12) points.push_back(p);
  const CostCalibration c = calibrate_cost(points, spec());
  EXPECT_TRUE(c.refused) << c.refusal;
  EXPECT_TRUE(c.fit.empty());
  EXPECT_EQ(c.envelope.fixed_ps, 0u);
  EXPECT_NE(c.refusal.find("no qualifying intercept at node granularity"), std::string::npos) << c.refusal;
  EXPECT_NE(all_lines(c).find("fewer than 3 points, no standard error"), std::string::npos) << all_lines(c);
}

// An intercept more than a factor of 2 from the empty bracket's median: the disagreement is named and nothing is
// Calibrated (a stop for the coordinator); B is still the smaller.
TEST(Calibrate, AnInterceptThatDisagreesWithTheEmptyBracketIsRefused) {
  const CostCalibration c = calibrate_cost(growing_sweep(2, kTruth, 20'000), spec());
  EXPECT_NEAR(double(c.bracket_ns), double(kB), 1.0);
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_TRUE(c.refused) << "the bracket stop stops the fit";
  EXPECT_TRUE(c.fit.empty());
  EXPECT_NE(c.refusal.find("B disagrees: the empty bracket's median (i) 20000 ns against the qualifying intercept (ii) 6000 ns"),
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
// charged at the declared 3, the runs fit it at a third, and the single check at the K=1 one-dispatch runs raises it.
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
  EXPECT_FALSE(term(recorded, "fixed").raised_from_ps) << "the one-dispatch rows hold: nothing raised";
  const CostCalibration declared = calibrate_cost(sweep(true), three);
  ASSERT_TRUE(term(declared, "fixed").raised_from_ps);
  EXPECT_NEAR(*term(declared, "fixed").raised_from_ps, kTruth.at("fixed") / 3, 1e3) << "a third, charged at the declared 3";
  EXPECT_NEAR(term(declared, "fixed").fitted_ps, kTruth.at("fixed"), 1e3) << "the single check raises it back";
  EXPECT_NE(all_lines(declared).find("term fixed raised by the single check"), std::string::npos) << all_lines(declared);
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

// ---- The judge's subtraction, the plain simplex, negative targets -----------------------------------------------

/// A fixed-only point in one-dispatch chunks: K chunks, its run's median `median_ns`, its unit's empty bracket
/// `empty_ns`.
SweepPoint fixed_point(const std::string& shape, std::uint32_t pass, std::uint32_t K, std::uint64_t median_ns, std::uint64_t empty_ns) {
  SweepPoint p;
  p.shape = shape;
  p.growing = true;
  p.pass = pass;
  p.chunks = K;
  p.eligible = true;
  p.device_class = gpu::DeviceClass::AppleTile;
  p.device = "apple_tile hardware, validation off";
  p.per_dispatch_columns = {"fixed"};
  p.declared_dispatches = 1;
  p.columns = {{"fixed", K}};
  for (std::uint32_t k = 0; k < K; ++k) p.chunk_dispatches.push_back(1), p.chunk_columns.push_back({1});
  p.samples_ns.assign(kTimingRepeats, median_ns);
  p.median_ps = median_of_ns(p.samples_ns);
  p.empty_samples_ns.assign(kTimingRepeats, empty_ns);
  p.empty_median_ps = median_of_ns(p.empty_samples_ns);
  p.extent = K;
  p.chunk_units = 1;
  return p;
}

// Each run's target subtracts what the judge subtracts, min(its own empty median, B) a bracket, not B: shape A (K = 1,
// 4, 12: 10, 22, 54 us) reads B = 6 us exactly, shape B's intercept (5 us, SE about 2.4 us) does not qualify, and the
// K = 1 run's empty bracket reads 5 us, so the judge holds that run to 10 - 5 = 5 us, which the final row covers.
TEST(Calibrate, EachTargetSubtractsWhatTheJudgeSubtracts) {
  std::vector<SweepPoint> points;
  for (std::uint32_t pass = 0; pass < 2; ++pass) {
    points.push_back(fixed_point("A", pass, 1, 10'000, 5'000));
    points.push_back(fixed_point("A", pass, 4, 22'000, 6'000));
    points.push_back(fixed_point("A", pass, 12, 54'000, 6'000));
    points.push_back(fixed_point("B", pass, 4, 19'500, 6'000));
    points.push_back(fixed_point("B", pass, 12, 55'000, 6'000));
    points.push_back(fixed_point("B", pass, 36, 148'500, 6'000));
  }
  const CostCalibration c = calibrate_cost(points, spec({"fixed"}));
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.bracket_ns, 6'000u) << c.bracket_source;
  for (const SweepPoint& p : points) {
    const std::uint64_t subtracted = std::min(*p.empty_median_ps, c.bracket_ns * 1000);
    EXPECT_FALSE(run_over_estimate(*p.median_ps, subtracted, c.envelope.fixed_ps * p.chunks))
        << p.shape << " K=" << p.chunks << ": the judge would fail it at " << c.envelope.fixed_ps << " ps a dispatch";
  }
  EXPECT_EQ(c.envelope.fixed_ps, 5'500'000u) << "5 us, the K = 1 run's corrected median, +10%";
}

// A near-collinear sweep, M = 1e5 and 2e6, whose ratio test meets a tiny entry at a ratio of about 1 (a relative
// pivot floor skipped it at M = 1e5 and left a row uncovered): the plain Bland test over every positive entry takes it,
// and every row is covered.
TEST(Calibrate, TheRatioTestTakesEveryPositiveEntry) {
  for (const double M : {1e5, 2e6}) {
    const std::vector<std::vector<double>> X{{M, M - 1, 0}, {M + 1, M, 1}, {0, 0, 1}, {M, 0, 0}, {0, M - 1, 0}};
    const std::vector<double> t{1, 2, 1, 1, 1};
    const EnvelopeSolution c = envelope_lp(X, t);
    ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
    for (std::size_t j = 0; j < X.size(); ++j) {
      double e = 0;
      for (std::size_t i = 0; i < 3; ++i) e += X[j][i] * c.terms[i];
      EXPECT_GE(e, t[j] * (1 - 1e-9)) << "M " << M << " row " << j;
    }
  }
}

// A growing sweep's per-dispatch count proportional to fixed: when (6, 18) enters with (10, 30) basic, an entry that is
// exactly zero must not be taken for a positive one by rounding. Rows (fixed, count) in two passes, corrected targets
// in ns; every row covered.
TEST(Calibrate, ProportionalColumnsAreFitted) {
  const std::vector<std::vector<double>> rows{{1, 1}, {4, 4}, {12, 12}, {10, 30}, {3, 3}, {6, 18}, {10, 70}};
  const std::vector<double> ns{197, 788, 2364, 2482, 514, 1668, 5785};
  std::vector<std::vector<double>> X;
  std::vector<double> t;
  for (int pass = 0; pass < 2; ++pass)
    for (std::size_t j = 0; j < rows.size(); ++j) X.push_back(rows[j]), t.push_back(ns[j] * 1000);
  const EnvelopeSolution c = envelope_lp(X, t);
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
  for (std::size_t j = 0; j < X.size(); ++j) EXPECT_GE(X[j][0] * c.terms[0] + X[j][1] * c.terms[1], t[j] * (1 - 1e-9)) << "row " << j;
  // Through calibrate_cost, with B confirmed by the growing shape (its first three rows) and an empty bracket of 6 us.
  std::vector<SweepPoint> points;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (std::size_t j = 0; j < rows.size(); ++j) {
      SweepPoint p = fixed_point(j < 3 ? "grow" : "other." + std::to_string(j), pass, std::uint32_t(rows[j][0]),
                                 std::uint64_t(ns[j]) + 6'000, 6'000);
      p.growing = j < 3;
      p.columns.push_back({"count", std::uint64_t(rows[j][1])});
      const std::uint64_t per = std::uint64_t(rows[j][1] / rows[j][0]);
      for (std::vector<std::uint64_t>& cc : p.chunk_columns) cc.push_back(per);
      points.push_back(p);
    }
  const CostCalibration fit = calibrate_cost(points, spec({"fixed", "count"}));
  EXPECT_FALSE(fit.refused) << fit.refusal;
}

// A negative target is refused at the LP's boundary, named; calibrate_cost clamps a corrected target at 0 (a median
// under the bracket subtraction is a legitimate zero-work target), so such a point is fitted, not refused.
TEST(Calibrate, ANegativeTargetIsClampedByTheFitAndRefusedByTheProgram) {
  const EnvelopeSolution none = envelope_lp({{1}}, {-1});
  EXPECT_EQ(none.status, EnvelopeSolution::Status::Failed);
  EXPECT_NE(none.why.find("a negative target"), std::string::npos) << none.why;
  std::vector<SweepPoint> points = growing_sweep();
  for (SweepPoint& p : points)
    if (p.shape == "grow.1920x16.r1" && p.chunks == 36) {
      p.samples_ns.assign(kTimingRepeats, 3'000);  // under the 6 us bracket: a zero-work target
      p.median_ps = median_of_ns(p.samples_ns);
    }
  const CostCalibration c = calibrate_cost(points, spec());
  EXPECT_FALSE(c.refused) << c.refusal;
}

// ---- The two-stage single check, against a known row -------------------------------------------------------------

struct OvChunk {
  std::uint64_t rows, depth, px;
};
/// The overlay's form: fixed and a per-dispatch depth (both charged per recorded dispatch in a run, once in single), and
/// an area term; ps a unit.
const Truth kOv{{"fixed", 4'000'000}, {"depth", 20'000}, {"px", 250}};
/// K equal chunks of `c`, each call recording `n` dispatches against a declared 2, its median the truth through the
/// fit's own run-sum columns plus kB (noise-free, whole ns).
SweepPoint ov_point(const std::string& shape, std::uint32_t pass, std::uint32_t K, OvChunk c, std::uint32_t n) {
  SweepPoint p;
  p.shape = shape;
  p.growing = true;
  p.pass = pass;
  p.chunks = K;
  p.eligible = true;
  p.device_class = gpu::DeviceClass::AppleTile;
  p.device = "apple_tile hardware, validation off";
  p.per_dispatch_columns = {"fixed", "depth"};
  p.declared_dispatches = 2;
  p.columns = {{"fixed", std::uint64_t(K) * n}, {"unit", K * c.rows}, {"depth", K * c.depth * n}, {"px", K * c.px}};
  for (std::uint32_t k = 0; k < K; ++k) p.chunk_dispatches.push_back(n), p.chunk_columns.push_back({1, c.rows, c.depth, c.px});
  long double ps = 0;
  for (const auto& [name, v] : p.columns)
    if (kOv.count(name)) ps += (long double)kOv.at(name) * (long double)v;
  p.samples_ns.assign(kTimingRepeats, std::uint64_t(std::llround(double(ps) / 1000.0)) + kB);
  p.median_ps = median_of_ns(p.samples_ns);
  p.empty_samples_ns.assign(kTimingRepeats, kB);
  p.empty_median_ps = median_of_ns(p.empty_samples_ns);
  p.extent = K * c.rows;
  p.chunk_units = c.rows;
  return p;
}
/// Three chunk contents at K = 1, 4, 12, 36 in two passes, every call recording `n` dispatches; with `whole_too`, a
/// fourth content whose K = 1 run records 2 (a mixed frame whole) beside them.
std::vector<SweepPoint> ov_sweep(std::uint32_t n, bool whole_too) {
  std::vector<SweepPoint> out;
  const std::vector<std::pair<std::string, OvChunk>> contents{{"a", {16, 8, 30720}}, {"b", {8, 3, 20480}}, {"c", {2, 1, 160}}};
  for (std::uint32_t pass = 0; pass < 2; ++pass) {
    for (const auto& [name, c] : contents)
      for (std::uint32_t K : {1u, 4u, 12u, 36u}) out.push_back(ov_point(name, pass, K, c, n));
    if (whole_too) out.push_back(ov_point("mixed-whole", pass, 1, {4, 5, 4096}, 2));
  }
  return out;
}
CalibrationSpec ov_spec() {
  CalibrationSpec s = spec({"fixed", "depth", "px"});
  s.dispatches = 2;
  return s;
}

// A pass whose one-dispatch K = 1 runs prove single uses no whole-chunk row: its K = 1 point recording 2 dispatches (a
// mixed frame whole) is an ordinary run point, and noise-free times give exactly the truth x 1.10, rounded up. (A
// whole-chunk row there demands single >= the two-dispatch chunk, which the truth breaks: the envelope then trades
// fixed up and depth down while still covering every point.)
TEST(Calibrate, AOneDispatchPassUsesNoWholeChunkRow) {
  const CostCalibration c = calibrate_cost(ov_sweep(1, true), ov_spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
  EXPECT_EQ(c.single_forms, (std::map<std::uint32_t, SingleForm>{{0, SingleForm::OneDispatchRun}, {1, SingleForm::OneDispatchRun}}));
  for (const TermFit& f : c.fit)
    EXPECT_EQ(f.envelope_ps, std::uint64_t(std::ceil(kOv.at(f.name) * 1.10 - 1e-9))) << f.name << ": fitted " << f.fitted_ps;
}

// Where every call records 2 dispatches (no one-dispatch run in either pass), the envelope is fitted on the runs
// alone, which recovers the truth, and the whole-chunk rows then raise only the per-dispatch terms, proportionally, by
// the least factor that covers them (here 2: single counts fixed and depth once, the chunk twice); nothing is lowered,
// and each raise is recorded.
TEST(Calibrate, TheWholeChunkBoundRaisesOnlyThePerDispatchTerms) {
  const CostCalibration c = calibrate_cost(ov_sweep(2, false), ov_spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
  EXPECT_EQ(c.single_forms, (std::map<std::uint32_t, SingleForm>{{0, SingleForm::WholeChunkBound}, {1, SingleForm::WholeChunkBound}}));
  EXPECT_NEAR(term(c, "fixed").fitted_ps, 2 * kOv.at("fixed"), 1.0);
  EXPECT_NEAR(term(c, "depth").fitted_ps, 2 * kOv.at("depth"), 1e-3);
  EXPECT_NEAR(term(c, "px").fitted_ps, kOv.at("px"), 1e-6) << "not per dispatch: never raised";
  for (const TermFit& f : c.fit) EXPECT_GE(double(f.envelope_ps), kOv.at(f.name) * 1.10) << f.name;
  const std::string lines = all_lines(c);
  EXPECT_NE(lines.find("term fixed raised by the single check from 4e+06 to 8e+06 ps"), std::string::npos) << lines;
  EXPECT_NE(lines.find("term depth raised by the single check from 20000 to 40000 ps"), std::string::npos) << lines;
}

// ---- B's qualifier: an intercept reads B only where its standard error is small ----------------------------------

/// The growing design (1920 x 16 and 2560 x 8 at radius 1, 2, 4; K = 1, 4, 12, 36; two passes), with `tiny` an 80 x 2
/// shape too (at most 170 us at K = 36), each point's work scaled by 1 + a uniform draw in +-`noise` (seeded): a
/// sitting's scatter, which a long shape's intercept at K -> 0 magnifies far past B.
std::vector<SweepPoint> noisy_growing_sweep(bool tiny, double noise, unsigned seed) {
  std::mt19937 rng(seed);
  std::uniform_real_distribution<double> d(-noise, noise);
  std::vector<SweepPoint> out;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (std::uint32_t r : kRadii)
      for (std::uint32_t k : kGrowK) {
        std::vector<std::pair<std::uint32_t, std::uint32_t>> shapes{{1920, 16}, {2560, 8}};
        if (tiny) shapes.push_back({80, 2});
        for (const auto [w, h] : shapes) {
          SweepPoint p = growing(w, h, r, k, pass);
          const std::uint64_t work = p.samples_ns[0] - kB;
          p.samples_ns.assign(kTimingRepeats, std::uint64_t(std::llround(double(work) * (1 + d(rng)))) + kB);
          p.median_ps = median_of_ns(p.samples_ns);
          out.push_back(p);
        }
      }
  return out;
}

// (a) Long shapes alone under 5% scatter: no intercept reads B, so nothing is Calibrated. (At 3% one radius-1 shape
// qualifies by chance: a standard error is itself an estimate.)
TEST(Calibrate, NoisyLongShapesAloneLeaveBUnconfirmed) {
  const CostCalibration c = calibrate_cost(noisy_growing_sweep(false, 0.05, 5), spec());
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional) << c.refusal;
  EXPECT_TRUE(c.refused && c.fit.empty()) << "the bracket stop stops the fit";
  EXPECT_NE(c.refusal.find("no qualifying intercept at node granularity"), std::string::npos) << c.refusal << "\n" << all_lines(c);
}

// (b) A tiny growing shape beside long ones under 1% scatter: its intercepts read B, the long shapes' at radius 4
// (about 5 ms at K = 36) are ordinary points, and the Cost is Calibrated with B near the constant.
TEST(Calibrate, ATinyShapeReadsBBesideNoisyLongShapes) {
  const CostCalibration c = calibrate_cost(noisy_growing_sweep(true, 0.01, 5), spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
  EXPECT_NEAR(double(c.bracket_ns), double(kB), 0.25 * double(kB)) << c.bracket_source;
  std::size_t tiny = 0;
  for (const BracketReading& r : c.intercepts) {
    const std::string at = r.shape + " pass " + std::to_string(r.pass) + ": intercept " + std::to_string(r.intercept_ns) +
                           " ns, SE " + std::to_string(r.se_ns);
    if (r.shape.rfind("grow.80x2", 0) == 0) {
      EXPECT_TRUE(r.qualified) << at;
      tiny += r.qualified;
    }
    if (r.shape.size() > 3 && r.shape.compare(r.shape.size() - 3, 3, ".r4") == 0 && r.shape.rfind("grow.80x2", 0) != 0)
      EXPECT_FALSE(r.qualified) << at;
  }
  EXPECT_EQ(tiny, 2u * 3u) << "each radius's tiny shape, in each pass";
  EXPECT_NE(all_lines(c).find(", standard error "), std::string::npos) << all_lines(c);
}

// (c) A negative intercept never makes B negative: floored at 0, and the disagreement keeps the Cost Provisional.
TEST(Calibrate, ANegativeInterceptNeverMakesBNegative) {
  std::vector<SweepPoint> points = growing_sweep();
  for (SweepPoint& p : points) {
    p.samples_ns.assign(kTimingRepeats, p.samples_ns[0] - 8'000);  // the intercept at -2000 ns, the empty bracket 6000
    p.median_ps = median_of_ns(p.samples_ns);
  }
  const CostCalibration c = calibrate_cost(points, spec());
  EXPECT_EQ(c.bracket_ns, 0u) << c.bracket_source;
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_TRUE(c.refused && c.fit.empty()) << "the bracket stop stops the fit";
  EXPECT_NE(c.refusal.find("B disagrees"), std::string::npos) << c.refusal;
}

// ---- The 2D overlay lane's plan: its mixed frames whole, beside one-dispatch runs ---------------------------------

struct OvlChunk {
  std::uint32_t dispatches;
  std::vector<std::uint64_t> single;
};
struct OvlPoint {
  const char* shape;
  int growing;
  std::uint64_t extent, chunk_units;
  std::vector<std::uint64_t> run;
  std::vector<OvlChunk> chunks;
};
const std::vector<OvlPoint>& overlay_plan() {
  static const std::vector<OvlPoint> plan = {
#include "calibrate_overlay_plan.inc"
  };
  return plan;
}
const std::vector<std::string> kOvlTerms{"fixed", "unit", "overlay2d.commands", "overlay2d.data_words",
                                         "overlay2d.depth_thread_commands", "overlay2d.depth_thread_data_words"};
const std::map<std::string, double> kOvlTruth{{"fixed", 5e6},
                                              {"unit", 3e4},
                                              {"overlay2d.commands", 5e3},
                                              {"overlay2d.data_words", 1e3},
                                              {"overlay2d.depth_thread_commands", 6e5},
                                              {"overlay2d.depth_thread_data_words", 4e6}};
/// The overlay's 96 points in two passes as its sweep hands them (Pass granularity, D 2, the depths per dispatch);
/// without `mixed_whole`, its four K = 1 mixed frames recording two dispatches are left out.
std::vector<SweepPoint> overlay_points(bool mixed_whole) {
  std::vector<SweepPoint> out;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (const OvlPoint& o : overlay_plan()) {
      if (!mixed_whole && o.chunks.size() == 1 && o.chunks[0].dispatches == 2) continue;
      SweepPoint p;
      p.shape = o.shape;
      p.growing = o.growing != 0;
      p.granularity = RunGranularity::Pass;
      p.extent = o.extent;
      p.chunks = std::uint32_t(o.chunks.size());
      p.chunk_units = o.chunk_units;
      p.pass = pass;
      for (std::size_t j = 0; j < kOvlTerms.size(); ++j) p.columns.push_back({kOvlTerms[j], o.run[j]});
      p.per_dispatch_columns = {"fixed", kOvlTerms[4], kOvlTerms[5]};
      for (const OvlChunk& c : o.chunks) p.chunk_dispatches.push_back(c.dispatches), p.chunk_columns.push_back(c.single);
      p.declared_dispatches = 2;
      p.eligible = true;
      p.device_class = gpu::DeviceClass::AppleTile;
      p.device = "apple_tile hardware, validation off (synthetic)";
      out.push_back(std::move(p));
    }
  return out;
}

// The overlay lane's case (its fixed 2.03 and depth 0.72 with full rank): its four K = 1 mixed frames recording two
// dispatches sit in passes whose one-dispatch K = 1 runs prove single, so they are ordinary run points and no
// whole-chunk row; noise-free (every price a whole ns a unit, so every run's median is exact), every term recovers
// exactly its truth x 1.10, rounded up, with them or without them.
TEST(Calibrate, TheOverlayPlansMixedFramesWholeAreOrdinaryRunPoints) {
  CalibrationSpec s = spec(kOvlTerms);
  s.dispatches = 2;
  SyntheticSitting exact;
  exact.truth_ps = kOvlTruth;
  for (const bool mixed : {false, true}) {
    const PlanRecovery r = plan_recovery(overlay_points(mixed), s, exact, 1.10 + 1e-9);
    std::string lines;
    for (const std::string& l : r.lines) lines += l + "\n";
    EXPECT_TRUE(r.ok) << "mixed frames whole " << (mixed ? "in" : "out") << ":\n" << lines;
    EXPECT_EQ(r.fit.provenance, Cost::Provenance::Calibrated) << r.fit.refusal;
    EXPECT_EQ(r.fit.single_forms,
              (std::map<std::uint32_t, SingleForm>{{0, SingleForm::OneDispatchRun}, {1, SingleForm::OneDispatchRun}}));
    for (const TermRecovery& t : r.terms) {
      EXPECT_EQ(t.final_ps, std::uint64_t(std::ceil(t.truth_ps * 1.10 - 1e-9))) << t.name << ", mixed " << (mixed ? "in" : "out");
      std::printf("overlay plan, mixed %s: %s ratio %.6f\n", mixed ? "in" : "out", t.name.c_str(), t.ratio);
    }
  }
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
  const EnvelopeSolution none = envelope_lp({{0, 0}, {1, 2}}, {5, 1});
  EXPECT_EQ(none.status, EnvelopeSolution::Status::Failed);
  EXPECT_NE(none.why.find("no row found: row 0 has a positive target on no column"), std::string::npos) << none.why;
  const EnvelopeSolution negative = envelope_lp({{1, -1}}, {1});
  EXPECT_NE(negative.why.find("a non-finite or negative entry"), std::string::npos) << negative.why;
}

// Columns of very different magnitude across rows (counts of 1 and of 1e12): c = 1 covers both rows.
TEST(Calibrate, ColumnsOfDifferentMagnitudeAreFitted) {
  const EnvelopeSolution c = envelope_lp({{1}, {1e12}}, {1, 1});
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
  EXPECT_NEAR(c.terms[0], 1.0, 1e-9);
}

// A near-collinear sweep (M = 2^25: rows (M, M+1) and (M-1, M) on the first two columns, beside the axes) with 85 unit
// rows on two more columns: fitted, every row covered, at the optimum (1/M, 3/(M+1), 1, 1)'s summed estimate.
TEST(Calibrate, ANearCollinearSweepIsFitted) {
  const double M = 33554432.0;
  std::vector<std::vector<double>> X{{M, M + 1, 0, 0}, {M - 1, M, 0, 0}, {M, 0, 0, 0}, {0, M + 1, 0, 0}, {1, 1, 0, 0}};
  std::vector<double> t{1, 2, 1, 3, 0};
  for (int k = 0; k < 85; ++k) X.push_back(k % 2 ? std::vector<double>{0, 0, 0, 1} : std::vector<double>{0, 0, 1, 0}), t.push_back(1);
  const EnvelopeSolution c = envelope_lp(X, t);
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
  const std::vector<double> best{1 / M, 3 / (M + 1), 1, 1};
  double sum = 0, optimum = 0;
  for (std::size_t j = 0; j < X.size(); ++j) {
    double e = 0, o = 0;
    for (std::size_t i = 0; i < 4; ++i) e += X[j][i] * c.terms[i], o += X[j][i] * best[i];
    EXPECT_GE(e, t[j] * (1 - 1e-9)) << "row " << j;
    sum += e, optimum += o;
  }
  EXPECT_NEAR(sum, optimum, optimum * 1e-6);
}

// ---- The program's reds from three rounds of a float simplex, each at its exact optimum ------------------------

/// The summed estimate of the first `objective_rows` rows at the row `c`.
double objective_at(const std::vector<std::vector<double>>& X, const std::vector<double>& c, std::size_t objective_rows) {
  double sum = 0;
  for (std::size_t j = 0; j < std::min(objective_rows, X.size()); ++j)
    for (std::size_t i = 0; i < c.size(); ++i) sum += X[j][i] * c[i];
  return sum;
}

// One objective row beside a 2^34 count on a column the objective does not charge: the optimum is 1, at (1, 0, 1) (and
// at (0, 2^-26, 2), also optimal).
TEST(Calibrate, OneObjectiveRowBesideA2To34Count) {
  const std::vector<std::vector<double>> X{{1, 67108864.0, 0}, {0, 1, 17179869184.0}, {1, 0, 1}};
  const std::vector<double> t{1, 1, 2};
  const EnvelopeSolution c = envelope_lp(X, t, 1);
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
  for (std::size_t j = 0; j < X.size(); ++j)
    EXPECT_GE(X[j][0] * c.terms[0] + X[j][1] * c.terms[1] + X[j][2] * c.terms[2], t[j] * (1 - 1e-9)) << "row " << j;
  EXPECT_NEAR(objective_at(X, c.terms, 1), 1.0, 1e-9);
}

// A 2^53 count on a zero-target row, one objective row: the optimum is 9/8, at (1, 1/8).
TEST(Calibrate, A2To53CountOnAZeroTargetRow) {
  const std::vector<std::vector<double>> X{{1, 1}, {1, 0}, {1, 8}, {0, 9007199254740992.0}};
  const std::vector<double> t{0, 1, 2, 0};
  const EnvelopeSolution c = envelope_lp(X, t, 1);
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
  EXPECT_NEAR(c.terms[0], 1.0, 1e-9);
  EXPECT_NEAR(c.terms[1], 0.125, 1e-9);
}

// The guard: generated growing sweeps in the filter plan's form and at its scales (calibrate_filter.h: chunks of 80 x 2
// to 2560 x 16 at radius 1 to 4, K = 1, 4, 12, 36, 4K and 1440p rasters split K ways), every column proportional to
// the fixed term along each growing shape, some shapes near-proportional (their last chunk a row short), and an
// overlay-form family whose per-dispatch count is proportional to fixed; random true rows, each pass's work within
// +-2%, each long point's within +-1%, the empty bracket 1 ns off B. Every sweep is Fitted: the program never refuses
// one, and the final row covers every point (calibrate_cost checks it exactly).
TEST(Calibrate, GeneratedProportionalSweepsAreAllFitted) {
  std::mt19937 rng(20261215);
  const auto uni = [&](double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(rng); };
  std::size_t sweeps = 0;
  for (int trial = 0; trial < 48; ++trial) {
    // The filter's form: fixed, unit, taps, texels; a tiny 80 x 2 growing shape for B, two or three longer ones.
    Truth truth{{"fixed", std::round(uni(2e6, 1.2e7))}, {"taps", std::round(uni(10, 80))}, {"texels", std::round(uni(0, 400))}};
    const double scales[2] = {uni(0.98, 1.02), uni(0.98, 1.02)};
    const std::int64_t empty_off = trial % 2 ? 1 : -1;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> shapes{{80, 2}};
    const std::pair<std::uint32_t, std::uint32_t> pool[] = {{1920, 16}, {2560, 8}, {640, 4}, {1280, 12}, {320, 6}};
    for (int s = 0; s < 2 + trial % 2; ++s) shapes.push_back(pool[(trial + s) % 5]);
    std::vector<SweepPoint> points;
    for (std::uint32_t pass = 0; pass < 2; ++pass) {
      std::mt19937 noise_rng(std::uint32_t(trial * 2 + pass));
      for (std::uint32_t r : kRadii)
        for (std::size_t s = 0; s < shapes.size(); ++s)
          for (std::uint32_t k : kGrowK) {
            const auto [w, h] = shapes[s];
            std::vector<std::vector<std::uint64_t>> chunks(k, chunk_cols(w, h, r));
            const bool near = s == 2 && k > 1;  // near-proportional: the last chunk a row short
            if (near) chunks.back() = chunk_cols(w, h - 1, r);
            SweepPoint p = make_point((near ? "near." : "grow.") + std::to_string(w) + "x" + std::to_string(h) + ".r" +
                                          std::to_string(r),
                                      !near, pass, chunks, truth, 1.0, std::uint64_t(std::int64_t(kB) + empty_off));
            const double point = s == 0 ? 1.0 : 1.0 + std::uniform_real_distribution<double>(-0.01, 0.01)(noise_rng);
            const std::uint64_t work = p.samples_ns[0] - kB;
            p.samples_ns.assign(kTimingRepeats, std::uint64_t(std::llround(double(work) * scales[pass] * point)) + kB);
            p.median_ps = median_of_ns(p.samples_ns);
            if (near) p.chunk_units = 0;
            points.push_back(p);
          }
      for (std::uint32_t r : kRadii)
        for (std::uint32_t k : kSplitK)
          for (const auto [w, h] : {std::pair<std::uint32_t, std::uint32_t>{2560, 1440}, {3840, 2160}}) {
            SweepPoint p = split(w, h, r, k, pass, truth, std::uint64_t(std::int64_t(kB) + empty_off));
            const std::uint64_t work = p.samples_ns[0] - kB;
            p.samples_ns.assign(kTimingRepeats,
                                std::uint64_t(std::llround(double(work) * scales[pass] *
                                                           (1.0 + std::uniform_real_distribution<double>(-0.01, 0.01)(noise_rng)))) +
                                    kB);
            p.median_ps = median_of_ns(p.samples_ns);
            points.push_back(p);
          }
    }
    for (const auto& terms : {std::vector<std::string>{"fixed", "taps", "texels"}, std::vector<std::string>{"fixed", "taps"}}) {
      const CostCalibration c = calibrate_cost(points, spec(terms));
      ++sweeps;
      EXPECT_FALSE(c.refused) << "trial " << trial << " (" << terms.size() << " terms): " << c.refusal;
      if (c.refused) continue;
      for (const SweepPoint& p : points)
        EXPECT_GE(envelope_at(c, p), target_of(c, p)) << "trial " << trial << " " << p.shape << " K=" << p.chunks;
    }
    // The overlay's form: fixed and a per-dispatch depth, both charged per recorded dispatch, beside an area term; its
    // growing shapes' depth proportional to fixed. Random contents and true rows, each pass's work within +-2%.
    std::vector<SweepPoint> ov;
    const OvChunk contents[3] = {{std::uint64_t(uni(8, 17)), std::uint64_t(uni(2, 10)), std::uint64_t(uni(1e4, 4e4))},
                                 {std::uint64_t(uni(4, 9)), std::uint64_t(uni(1, 5)), std::uint64_t(uni(4e3, 2.5e4))},
                                 {2, 1, 160}};
    for (std::uint32_t pass = 0; pass < 2; ++pass)
      for (int ci = 0; ci < 3; ++ci)
        for (std::uint32_t K : kGrowK) {
          SweepPoint p = ov_point("ov." + std::to_string(ci), pass, K, contents[ci], 1);
          const std::uint64_t work = p.samples_ns[0] - kB;
          p.samples_ns.assign(kTimingRepeats, std::uint64_t(std::llround(double(work) * scales[pass])) + kB);
          p.median_ps = median_of_ns(p.samples_ns);
          ov.push_back(p);
        }
    const CostCalibration o = calibrate_cost(ov, ov_spec());
    ++sweeps;
    EXPECT_FALSE(o.refused) << "trial " << trial << " (overlay form): " << o.refusal;
  }
  std::printf("generated proportional sweeps: %zu fitted\n", sweeps);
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
