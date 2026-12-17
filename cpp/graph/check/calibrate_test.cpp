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
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "../tests/support.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/check/keep_awake.h"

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
      if (name == f.name) e += (long double)f.envelope_fs * (long double)v;
  return e / 1000;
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
      const double want = v * 1100;
      EXPECT_NEAR(double(term(c, name).envelope_fs), want, want * 1e-3 + 1) << design << " " << name;
      EXPECT_TRUE(term(c, name).calibrated) << design << " " << name;
    }
    EXPECT_EQ(c.envelope.provenance, Cost::Provenance::Calibrated);
    EXPECT_EQ(c.envelope.fixed.value(), term(c, "fixed").envelope_fs);
    ASSERT_EQ(c.envelope.counts.size(), 2u);
    EXPECT_EQ(c.envelope.counts[0].name, "taps");
    EXPECT_EQ(c.envelope.counts[1].name, "texels");
    EXPECT_EQ(c.passes, (std::vector<std::uint32_t>{0, 1}));
    EXPECT_NE(all_lines(c).find("from run test-run, passes 0 and 1"), std::string::npos) << all_lines(c);
  }
}

// Rounding is up, to a whole femtosecond, after the headroom: with medians off the nanosecond grid (a fixed term of
// 1,234,567 ps), every term is the least whole femtosecond at or above its fit plus 10%.
TEST(Calibrate, EveryTermIsRoundedUpAfterTheHeadroom) {
  Truth t = kTruth;
  t["fixed"] = 1'234'567;
  t["taps"] = 33.3;
  const CostCalibration c = calibrate_cost(growing_sweep(2, t), spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  for (const TermFit& f : c.fit) {
    EXPECT_GE(double(f.envelope_fs), f.fitted_ps * 1100 * (1 - 1e-12)) << f.name;
    EXPECT_LT(double(f.envelope_fs), f.fitted_ps * 1100 + 1) << f.name;
  }
  EXPECT_NEAR(double(term(c, "fixed").envelope_fs), 1'358'024'000.0, 1'358'024'000.0 * 2e-3);
}

// The rounding factor (TermFit::rounding): each term's whole-femtosecond ceiling over its fit times the headroom, on its
// term line; a term raised more than 5% (taps at 2.5 fs: 2.75 to 3, x1.09) is a finding by name, one under it (texels
// at 19.45 fs: 21.395 to 22, x1.03) is not, and neither refuses.
TEST(Calibrate, ARoundingAbove5PercentIsAFindingByName) {
  Truth t = kTruth;
  t["taps"] = 0.0025;
  t["texels"] = 0.01945;
  std::vector<SweepPoint> points;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (std::uint32_t r : kRadii)
      for (std::uint32_t k : kGrowK)
        for (std::uint32_t w : {2000u, 4000u}) points.push_back(growing(w, 10000, r, k, pass, t));
  const CostCalibration c = calibrate_cost(points, spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
  const std::string lines = all_lines(c);
  for (const TermFit& f : c.fit) {
    ASSERT_TRUE(f.rounding) << f.name;
    EXPECT_DOUBLE_EQ(*f.rounding, double(f.envelope_fs) / (f.fitted_ps * 1100)) << f.name;
    EXPECT_NE(lines.find("term " + f.name + ": "), std::string::npos) << lines;
  }
  EXPECT_GT(*term(c, "taps").rounding, 1.05);
  EXPECT_LT(*term(c, "texels").rounding, 1.05);
  EXPECT_GT(*term(c, "texels").rounding, 1.0);
  EXPECT_NE(lines.find(", rounding x1."), std::string::npos) << lines;
  EXPECT_NE(lines.find("finding: term taps rounded up by"), std::string::npos) << lines;
  EXPECT_EQ(lines.find("finding: term texels"), std::string::npos) << lines;
  EXPECT_EQ(lines.find("finding: term fixed"), std::string::npos) << lines;
}

// The rounding factor is the final row's: a term under one femtosecond after the headroom (texels at
// 0.0005 ps, its 1 fs ceiling x1.818) is dropped to 0 where every target stays covered, so its factor is 0 and it is
// no finding. Chunks of 2,000,000 and 4,000,000 pixels keep every median a whole nanosecond, so the fit is exact.
TEST(Calibrate, ADroppedTermIsNoRoundingFinding) {
  Truth t = kTruth;
  t["texels"] = 0.0005;
  std::vector<SweepPoint> points;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (std::uint32_t r : kRadii)
      for (std::uint32_t k : kGrowK) {
        points.push_back(growing(2000, 1000, r, k, pass, t));
        points.push_back(growing(2000, 2000, r, k, pass, t));
      }
  const CostCalibration c = calibrate_cost(points, spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  const TermFit& x = term(c, "texels");
  EXPECT_GT(x.fitted_ps, 0.0) << all_lines(c);
  EXPECT_EQ(x.envelope_fs, 0u) << all_lines(c);
  ASSERT_TRUE(x.rounding);
  EXPECT_EQ(*x.rounding, 0.0);
  EXPECT_EQ(all_lines(c).find("finding: term texels"), std::string::npos) << all_lines(c);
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
  // The largest radius's 4K frame in 36 chunks, 50% slower in both passes (not a growing shape, so B stands; in one
  // pass alone the passes' spread would refuse it).
  SweepPoint* worst = nullptr;
  for (SweepPoint& p : points)
    if (p.shape == "split.3840x2160.r4" && p.chunks == 36) {
      worst = &p;
      for (std::uint64_t& s : p.samples_ns) s = kB + (s - kB) * 3 / 2;
      p.median_ps = median_of_ns(p.samples_ns);
    }
  ASSERT_TRUE(worst);
  const CostCalibration c = calibrate_cost(points, spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_GE(envelope_at(c, *worst), target_of(c, *worst));
  std::size_t raised = 0;
  long double total = 0, uniform = 0;
  for (const SweepPoint& p : points) total += envelope_at(c, p), uniform += envelope_at(exact, p) * 1.5L;
  std::string terms;
  for (const TermFit& f : c.fit) {
    raised += f.envelope_fs > term(exact, f.name).envelope_fs;
    terms += f.name + " " + std::to_string(f.envelope_fs) + " (exact " + std::to_string(term(exact, f.name).envelope_fs) + "); ";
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
  EXPECT_EQ(term(c, "texels").envelope_fs, 0u);
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_NE(c.refusal.find("term 'texels' zero-priced"), std::string::npos) << c.refusal;
  // Fitted without it, the rest is Calibrated.
  EXPECT_EQ(calibrate_cost(growing_sweep(2, t), spec({"fixed", "taps"})).provenance, Cost::Provenance::Calibrated);
}

// A small price on a large count is kept: 0.000743 ps a tap over 1e10 taps is 7.4 us, so rounding keeps it as 1 fs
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
  EXPECT_EQ(term(c, "taps").envelope_fs, 1u) << all_lines(c);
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
  EXPECT_NEAR(double(large.bracket_overcharge_ns), 3'000.0, 1.0) << "(i) 9 us less B 6 us, a bracket";
}

// (i) is the tiny shapes' own empty brackets (the growing shapes of the fewest units a chunk, here 2560 x 8), never
// the sitting's pooled median, which is printed only: long shapes' empty brackets read higher beside their work.
TEST(Calibrate, BReadsTheTinyShapesEmptyBracketNotThePooledOne) {
  std::vector<SweepPoint> points = growing_sweep();
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (std::uint32_t r : kRadii)
      for (std::uint32_t k : kGrowK) points.push_back(growing(80, 2, r, k, pass));
  for (SweepPoint& p : points) {
    const std::uint64_t e = p.shape.rfind("grow.80x2", 0) == 0 ? 3'000 : 9'000;
    p.empty_samples_ns.assign(kTimingRepeats, e);
    p.empty_median_ps = median_of_ns(p.empty_samples_ns);
  }
  const CostCalibration c = calibrate_cost(points, spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.empty_median_ns, std::optional<std::uint64_t>(3'000));
  EXPECT_EQ(c.pooled_empty_median_ns, 9'000u);
  EXPECT_EQ(c.bracket_ns, 3'000u) << c.bracket_source;
  EXPECT_EQ(c.bracket_overcharge_ns, 0u);
  EXPECT_NE(all_lines(c).find("the sitting's pooled empty median 9000 ns"), std::string::npos) << all_lines(c);
}

// No growing shape (K equal chunks of fixed content) at all: there is no tiny shape's empty bracket, so no B: refused.
TEST(Calibrate, NoGrowingShapeIsRefusedAsCalibrated) {
  std::vector<SweepPoint> points;
  for (const SweepPoint& p : split_sweep())
    if (!p.growing) points.push_back(p);
  const CostCalibration c = calibrate_cost(points, spec());
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_TRUE(c.refused);
  EXPECT_TRUE(c.fit.empty());
  EXPECT_NE(c.refusal.find("no growing shape"), std::string::npos) << c.refusal;
}

// A growing sweep at two K alone reads no standard error, so no intercept qualifies: B is (i), and the row says so,
// every reading printed.
TEST(Calibrate, NoQualifyingInterceptTakesTheTinyEmptyMedian) {
  std::vector<SweepPoint> points;
  for (const SweepPoint& p : growing_sweep())
    if (p.chunks == 4 || p.chunks == 12) points.push_back(p);
  const CostCalibration c = calibrate_cost(points, spec());
  EXPECT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.bracket_ns, kB) << c.bracket_source;
  EXPECT_NE(c.bracket_source.find("(i)"), std::string::npos) << c.bracket_source;
  EXPECT_NE(c.bracket_source.find("no intercept qualifying"), std::string::npos) << c.bracket_source;
  EXPECT_NE(all_lines(c).find("fewer than 3 points, no standard error"), std::string::npos) << all_lines(c);
}

// An intercept far below (i) (formerly a stop past a factor of 2) is taken as B and fitted: the over-charge a bracket
// is recorded, never refused.
TEST(Calibrate, AnInterceptFarBelowTheEmptyBracketIsTakenWithItsOverCharge) {
  const CostCalibration c = calibrate_cost(growing_sweep(2, kTruth, 20'000), spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
  EXPECT_NEAR(double(c.bracket_ns), double(kB), 1.0);
  EXPECT_NEAR(double(c.bracket_overcharge_ns), 14'000.0, 1.0);
  EXPECT_NE(all_lines(c).find("over-charge a bracket (tiny empty median - B) 1400"), std::string::npos) << all_lines(c);
}

// The row records each term's swept range at one dispatch (a per-dispatch column a dispatch, a volume column a chunk)
// and the points its fitted row meets within kTightWithin, and says it claims nothing outside those ranges.
TEST(Calibrate, TheRowRecordsItsSweptRangesAndTightPoints) {
  const CostCalibration c = calibrate_cost(growing_sweep(), spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  ASSERT_EQ(c.swept.size(), 3u);
  EXPECT_EQ(c.swept[0].name, "fixed");
  EXPECT_TRUE(c.swept[0].per_dispatch);
  EXPECT_EQ(c.swept[0].min, 1u);
  EXPECT_EQ(c.swept[0].max, 1u);
  EXPECT_EQ(c.swept[1].name, "taps");
  EXPECT_FALSE(c.swept[1].per_dispatch);
  EXPECT_EQ(c.swept[1].min, taps_of(1) * 2560 * 8);   // radius 1's 2560 x 8 chunk
  EXPECT_EQ(c.swept[1].max, taps_of(4) * 1920 * 16);  // radius 4's 1920 x 16 chunk
  EXPECT_EQ(c.swept[2].min, 2560u * 8);
  EXPECT_EQ(c.swept[2].max, 1920u * 16);
  EXPECT_FALSE(c.tight.empty()) << "an exact sweep: the fitted row meets its targets";
  const std::string lines = all_lines(c);
  EXPECT_NE(lines.find("swept range fixed: 1 to 1 a dispatch"), std::string::npos) << lines;
  EXPECT_NE(lines.find("swept range texels: 20480 to 30720 a chunk"), std::string::npos) << lines;
  EXPECT_NE(lines.find(": tight grow."), std::string::npos) << lines;
  EXPECT_NE(lines.find("Calibrated inside the swept ranges (fixed 1 to 1 a dispatch, taps "), std::string::npos) << lines;
  EXPECT_NE(lines.find(") and claiming nothing outside them"), std::string::npos) << lines;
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
      if (p.columns[k].first == f.name) e += (long double)f.envelope_fs * (long double)p.chunk_columns[0][k];
  return e / 1000;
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

// ---- Between passes: the larger pass, and the sitting's bounds on disagreeing points ----------------------------

/// Every sample of `p` at `ns`.
void set_median(SweepPoint& p, std::uint64_t ns) {
  p.samples_ns.assign(kTimingRepeats, ns);
  p.median_ps = median_of_ns(p.samples_ns);
}
/// The point (shape, K) of sweep pass `pass`.
SweepPoint& at(std::vector<SweepPoint>& points, const std::string& shape, std::uint32_t k, std::uint32_t pass) {
  for (SweepPoint& p : points)
    if (p.shape == shape && p.chunks == k && p.pass == pass) return p;
  ADD_FAILURE() << "no point " << shape << " K=" << k << " pass " << pass;
  static SweepPoint none;
  return none;
}
/// Scales the median of (shape, K) in sweep pass `pass` by `f`.
void scale(std::vector<SweepPoint>& points, const std::string& shape, std::uint32_t k, std::uint32_t pass, double f) {
  SweepPoint& p = at(points, shape, k, pass);
  set_median(p, std::uint64_t(std::llround(double(*p.median_ps) / 1000.0 * f)));
}
/// The fit's point lines (one per row it fitted).
std::size_t point_lines(const CostCalibration& c) {
  std::size_t n = 0;
  for (const std::string& l : c.lines) n += l.find(": point ") != std::string::npos;
  return n;
}
/// The growing design widened to 40 points a pass: the tiny 80 x 2 shape at each radius, and 640 x 4 at radius 1.
std::vector<SweepPoint> forty_sweep() {
  std::vector<SweepPoint> out = growing_sweep();
  for (std::uint32_t pass = 0; pass < 2; ++pass) {
    for (std::uint32_t r : kRadii)
      for (std::uint32_t k : kGrowK) out.push_back(growing(80, 2, r, k, pass));
    for (std::uint32_t k : kGrowK) out.push_back(growing(640, 4, 1, k, pass));
  }
  return out;
}

// Each point enters the fit once, at the larger of its passes' corrected medians, in the run rows and the single check
// alike: the two-pass fit is the one-pass fit of the larger points, with one point line a point, each naming the pass
// it entered at. B is (i) at 5 us (every intercept reads 6 us or more), so no raise below moves B.
TEST(Calibrate, EachPointEntersTheFitOnceAtItsLargerPass) {
  std::vector<SweepPoint> points = split_sweep(2, kTruth, 5'000);
  scale(points, "split.2560x1440.r2", 12, 0, 1.08);  // pass 0 the larger
  scale(points, "split.3840x2160.r4", 36, 1, 1.06);  // pass 1 the larger
  scale(points, "split.2560x1440.r1", 4, 1, 0.95);   // pass 0 the larger
  scale(points, "grow.1920x16.r1", 1, 1, 1.09);      // the single check's one-dispatch run: pass 1 the larger
  std::vector<SweepPoint> larger;
  for (const SweepPoint& p : points)
    if (p.pass == 0) {
      SweepPoint q = p;
      for (const SweepPoint& o : points)
        if (o.pass == 1 && o.shape == p.shape && o.chunks == p.chunks && *o.median_ps > *p.median_ps) q = o;
      q.pass = 0;
      larger.push_back(q);
    }
  const CostCalibration c = calibrate_cost(points, spec());
  const CostCalibration one = calibrate_cost(larger, spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  ASSERT_FALSE(one.refused) << one.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
  EXPECT_TRUE(c.disagreeing.empty());
  EXPECT_EQ(c.bracket_ns, 5'000u);
  EXPECT_EQ(one.bracket_ns, 5'000u);
  for (const TermFit& f : one.fit) EXPECT_EQ(term(c, f.name).envelope_fs, f.envelope_fs) << f.name;
  EXPECT_DOUBLE_EQ(c.slack, one.slack) << "the slack sums one row a point";
  EXPECT_EQ(point_lines(c), points.size() / 2) << all_lines(c);
  const std::string lines = all_lines(c);
  EXPECT_NE(lines.find("point split.2560x1440.r2 K=12 (node, sweep pass 0)"), std::string::npos) << lines;
  EXPECT_EQ(lines.find("point split.2560x1440.r2 K=12 (node, sweep pass 1)"), std::string::npos) << lines;
  EXPECT_NE(lines.find("point split.3840x2160.r4 K=36 (node, sweep pass 1)"), std::string::npos) << lines;
  EXPECT_NE(lines.find("point split.2560x1440.r1 K=4 (node, sweep pass 0)"), std::string::npos) << lines;
  EXPECT_NE(lines.find("point grow.1920x16.r1 K=1 (node, sweep pass 1)"), std::string::npos) << lines;
  EXPECT_NE(lines.find("every point's passes within 10%"), std::string::npos) << lines;
  // The single check holds the one-dispatch run to its larger pass.
  EXPECT_GE(single_at(c, at(points, "grow.1920x16.r1", 1, 1)), target_of(c, at(points, "grow.1920x16.r1", 1, 1)));
}

// A disagreeing point is listed by name with both passes' figures (median and corrected) and the figure it entered
// at, on the record and in the lines; two of forty (5%) fit.
TEST(Calibrate, DisagreeingPointsAreListedWithBothPassesAndTheFigureEachEntered) {
  std::vector<SweepPoint> points = forty_sweep();
  scale(points, "grow.80x2.r1", 1, 0, 1.2);
  scale(points, "grow.80x2.r2", 1, 1, 1.25);
  const CostCalibration c = calibrate_cost(points, spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
  ASSERT_EQ(c.disagreeing.size(), 2u) << all_lines(c);
  const std::string lines = all_lines(c);
  EXPECT_NE(lines.find("2 of 40 points' passes differ by more than 10%"), std::string::npos) << lines;
  for (const auto& [shape, slower] : {std::pair{std::string("grow.80x2.r1"), 0u}, std::pair{std::string("grow.80x2.r2"), 1u}}) {
    const PassDisagreement* d = nullptr;
    for (const PassDisagreement& x : c.disagreeing)
      if (x.shape == shape) d = &x;
    ASSERT_TRUE(d) << shape;
    EXPECT_EQ(d->chunks, 1u);
    ASSERT_EQ(d->readings.size(), 2u);
    std::string want = "passes disagree at " + shape + " K=1 (node)";
    for (std::uint32_t pass = 0; pass < 2; ++pass) {
      const SweepPoint& p = at(points, shape, 1, pass);
      EXPECT_EQ(d->readings[pass].pass, pass);
      EXPECT_EQ(d->readings[pass].median_ps, *p.median_ps) << shape << " pass " << pass;
      const std::uint64_t b = std::min(kB, c.bracket_ns);  // min(its empty median, B) a bracket
      EXPECT_EQ(d->readings[pass].corrected_ps, std::int64_t(*p.median_ps) - std::int64_t(b) * 1000) << shape << " pass " << pass;
      want += std::string(pass ? ", " : ": ") + "sweep pass " + std::to_string(pass) + " median " +
              std::to_string(*p.median_ps / 1000) + " ns (corrected " + std::to_string(*p.median_ps / 1000 - b) + " ns)";
    }
    EXPECT_EQ(d->slower_pass, slower) << shape;
    EXPECT_EQ(d->entered_pass, slower) << shape;
    EXPECT_EQ(d->entered_ps, std::uint64_t(d->readings[slower].corrected_ps)) << shape;
    const std::size_t line = lines.find(want);
    EXPECT_NE(line, std::string::npos) << want << "\n" << lines;
    const std::string entered = "% apart, slower in sweep pass " + std::to_string(slower) + "; entered the fit at sweep pass " +
                                std::to_string(slower) + "'s " + std::to_string(d->entered_ps / 1000) + " ns\n";
    EXPECT_EQ(lines.find(entered, line), lines.find('\n', line) + 1 - entered.size()) << entered << "\n" << lines;
  }
}

// (a): more than 5% of the points disagreeing refuses the sitting, named, B's readings printed first and no envelope
// fitted; exactly 5% (2 of 40) and under fit.
TEST(Calibrate, MoreThanFivePercentOfThePointsDisagreeingRefusesTheSitting) {
  const auto with = [](std::size_t n) {
    std::vector<SweepPoint> points = forty_sweep();
    const std::uint32_t radii[] = {1, 2, 4};
    for (std::size_t i = 0; i < n; ++i) scale(points, "grow.80x2.r" + std::to_string(radii[i]), 1, std::uint32_t(i % 2), 1.2);
    return calibrate_cost(points, spec());
  };
  for (std::size_t n : {0u, 1u, 2u}) {
    const CostCalibration c = with(n);
    EXPECT_FALSE(c.refused) << n << ": " << c.refusal;
    EXPECT_EQ(c.disagreeing.size(), n);
  }
  const CostCalibration apart = with(3);
  EXPECT_TRUE(apart.refused);
  EXPECT_EQ(apart.disagreeing.size(), 3u);
  EXPECT_NE(apart.refusal.find("(a) 3 of 40 points' passes differ by more than 10%, more than 5% of the points"), std::string::npos)
      << apart.refusal;
  EXPECT_EQ(apart.refusal.find("(b)"), std::string::npos) << apart.refusal;
  EXPECT_EQ(apart.refusal.find("(c)"), std::string::npos) << apart.refusal;
  EXPECT_EQ(apart.empty_median_ns, std::optional<std::uint64_t>(kB));
  EXPECT_FALSE(apart.intercepts.empty());
  EXPECT_TRUE(apart.fit.empty());
  const std::string lines = all_lines(apart);
  EXPECT_NE(lines.find("(i) the tiny shapes' empty-bracket median 6000 ns"), std::string::npos) << lines;
  EXPECT_LT(lines.find("(ii) grow.2560x8.r1"), lines.find("refused: ")) << lines;
  EXPECT_LT(lines.find("passes disagree at grow.80x2.r4 K=1"), lines.find("refused: ")) << lines;
  // Refused, no point entered a fit: the lines say where each would have.
  EXPECT_NE(lines.find("; each point would enter the fit once, at its larger pass"), std::string::npos) << lines;
  EXPECT_NE(lines.find("; would enter the fit at sweep pass "), std::string::npos) << lines;
  EXPECT_EQ(lines.find("entered the fit"), std::string::npos) << lines;
}

// (c): a disagreeing point whose larger median is 1 ms or more refuses the sitting, named; just under fits.
TEST(Calibrate, ADisagreeingPointAtOneMillisecondRefusesTheSitting) {
  const auto with = [](std::uint64_t ns) {
    std::vector<SweepPoint> points = growing_sweep();
    set_median(at(points, "grow.1920x16.r2", 12, 1), ns);  // about 626 us in pass 0
    return calibrate_cost(points, spec());
  };
  const CostCalibration at_ms = with(1'000'000);
  EXPECT_TRUE(at_ms.refused);
  EXPECT_NE(at_ms.refusal.find("(c) 1 disagreeing point with a larger median of 1 ms or more: grow.1920x16.r2 K=12 (1000000 ns)"),
            std::string::npos)
      << at_ms.refusal;
  EXPECT_EQ(at_ms.refusal.find("(a)"), std::string::npos) << at_ms.refusal;
  const CostCalibration under = with(999'999);
  EXPECT_FALSE(under.refused) << under.refusal;  // fitted (the outlier zero-prices the fixed term: Provisional, named)
  ASSERT_EQ(under.disagreeing.size(), 1u);
  EXPECT_EQ(under.disagreeing[0].entered_pass, 1u);
}

// (b), the sign test at its thresholds: two-sided, exact, p < 0.01 refuses.
TEST(Calibrate, TheSamePassSkewIsATwoSidedExactSignTest) {
  EXPECT_TRUE(same_pass_skew_refuses(12, 1)) << "12 of 13: p = 0.0034";
  EXPECT_TRUE(same_pass_skew_refuses(1, 12)) << "two-sided";
  EXPECT_FALSE(same_pass_skew_refuses(7, 0)) << "7 of 7: p = 0.0156";
  EXPECT_FALSE(same_pass_skew_refuses(0, 7));
  EXPECT_TRUE(same_pass_skew_refuses(8, 0)) << "8 of 8: p = 0.0078";
  EXPECT_TRUE(same_pass_skew_refuses(0, 8));
  EXPECT_FALSE(same_pass_skew_refuses(11, 2)) << "11 of 13: p = 0.0225";
  for (std::uint32_t n = 0; n < 8; ++n)
    for (std::uint32_t k = 0; k <= n; ++k) EXPECT_FALSE(same_pass_skew_refuses(k, n - k)) << k << " of " << n;
  // 16 of 20: 2 x 6196 / 2^20 = 0.0118; 17 of 20: 2 x 1351 / 2^20 = 0.0026.
  EXPECT_FALSE(same_pass_skew_refuses(16, 4));
  EXPECT_TRUE(same_pass_skew_refuses(17, 3));
  // Past 64 bits: 130 of 200 (p about 2e-5) refuses, 115 of 200 (p about 0.04) and an even split do not.
  EXPECT_TRUE(same_pass_skew_refuses(130, 70));
  EXPECT_FALSE(same_pass_skew_refuses(115, 85));
  EXPECT_FALSE(same_pass_skew_refuses(100, 100));
}

// (b) is wired: eight disagreeing points all slower in one pass refuse the sitting, named beside (a); split four and
// four, or seven of seven, (b) stays silent.
TEST(Calibrate, DisagreeingPointsSkewedToOnePassRefuseTheSitting) {
  const auto with = [](std::size_t n, std::size_t in_pass1) {
    std::vector<SweepPoint> points = growing_sweep();
    const std::pair<std::string, std::uint32_t> eight[] = {{"grow.1920x16.r1", 1}, {"grow.1920x16.r2", 1}, {"grow.1920x16.r4", 1},
                                                           {"grow.2560x8.r1", 1},  {"grow.2560x8.r2", 1},  {"grow.2560x8.r4", 1},
                                                           {"grow.1920x16.r1", 4}, {"grow.2560x8.r1", 4}};
    for (std::size_t i = 0; i < n; ++i) scale(points, eight[i].first, eight[i].second, i < in_pass1 ? 1 : 0, 1.2);
    return calibrate_cost(points, spec());
  };
  const CostCalibration skewed = with(8, 0);
  EXPECT_TRUE(skewed.refused);
  EXPECT_NE(skewed.refusal.find("(b) 8 of 8 disagreeing points slower in sweep pass 0: a two-sided exact sign test gives p < 0.01"),
            std::string::npos)
      << skewed.refusal;
  EXPECT_NE(skewed.refusal.find("(a) 8 of 24 points"), std::string::npos) << skewed.refusal;
  const CostCalibration skewed1 = with(8, 8);
  EXPECT_NE(skewed1.refusal.find("(b) 8 of 8 disagreeing points slower in sweep pass 1"), std::string::npos) << skewed1.refusal;
  const CostCalibration even = with(8, 4);
  EXPECT_TRUE(even.refused) << "(a)";
  EXPECT_EQ(even.refusal.find("(b)"), std::string::npos) << even.refusal;
  EXPECT_EQ(with(7, 0).refusal.find("(b)"), std::string::npos) << with(7, 0).refusal;
}

/// `n` points, the first `apart` of them disagreeing (pass `slower` 20% above the other, both under 1 ms); named
/// `prefix` and an index.
std::vector<PassPoint> pass_points(const std::string& prefix, std::size_t n, std::size_t apart, std::uint32_t slower = 0) {
  std::vector<PassPoint> out;
  for (std::size_t i = 0; i < n; ++i) {
    PassPoint p;
    p.shape = prefix + std::to_string(i);
    p.chunks = 1;
    for (std::uint32_t pass = 0; pass < 2; ++pass) {
      const std::uint64_t ps = i < apart && pass == slower ? 120'000'000 : 100'000'000;
      p.readings.push_back({pass, ps, std::int64_t(ps) - 6'000'000});
    }
    out.push_back(std::move(p));
  }
  return out;
}

// Two recorded filter pairs. Both differ by >10%; only the 2667 ns gap clears a
// 2375 ns preflight spread. The 2374 ns gap counts only below its strict boundary.
TEST(Calibrate, DisagreementMustAlsoExceedTheSittingsWorkSpread) {
  const std::vector<PassPoint> points{
      {"grow.80x2.r1", 2, RunGranularity::Node, {{0, 14'791'000}, {1, 12'417'000}}},
      {"grow.2560x8.r1", 1, RunGranularity::Node, {{0, 15'333'000}, {1, 12'666'000}}}};
  std::vector<AwakeSample> samples(kPreflightExecutions, {12'000, 5'000, 11'000});
  samples.front() = {50'000, 9'000, 13'375};  // neither the hand-over nor the empty pair sets the spread
  const auto preflight = judge_preflight(samples);
  ASSERT_EQ(preflight.verdict, "pass");
  ASSERT_EQ(preflight.work_spread_ns, 2'375u);
  const auto sitting = judge_sitting(points, preflight.work_spread_ns);
  ASSERT_EQ(sitting.disagreeing.size(), 1u);
  EXPECT_EQ(sitting.disagreeing.front().shape, "grow.2560x8.r1");
  EXPECT_EQ(judge_sitting(points, 2'374).disagreeing.size(), 1u);
  EXPECT_EQ(judge_sitting(points, 2'373).disagreeing.size(), 2u);
  EXPECT_EQ(judge_sitting(points).disagreeing.size(), 2u);  // no live preflight

  // One outlier can clear the 95% awake gate, but cannot excuse a gap over 20 us.
  samples.front().work_ns = 100'000;
  const auto wide = judge_preflight(samples);
  ASSERT_EQ(wide.verdict, "pass");
  auto boundary = pass_points("cap.", 2, 2);
  ++boundary[1].readings[0].median_ps;  // 20 us + 1 ps
  const auto capped = judge_sitting(boundary, wide.work_spread_ns);
  EXPECT_EQ(capped.preflight_spread_ns, 20'000u);
  ASSERT_EQ(capped.disagreeing.size(), 1u);
  EXPECT_EQ(capped.disagreeing.front().shape, "cap.1");
}

std::vector<PassPoint> pooled(std::vector<PassPoint> a, const std::vector<PassPoint>& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

// The sitting's bounds judge every point it measured, across every artifact it wrote. Pooled, (a) is over the pooled
// count: 3 of 20 refuse alone and fit beside 40 agreeing points (3 of 60). Two sets that each pass (a) never fail it
// pooled (the pooled share lies between theirs), but (b) can: 7 of 7 slower in pass 0 (140 points) and 1 of 1 (20
// points) each pass, and pooled, 8 of 8 slower in one pass refuse (b), with (a) at 8 of 160, exactly 5%.
TEST(Calibrate, TheSittingsBoundsJudgeItsPooledPoints) {
  const std::vector<PassPoint> few = pass_points("a.", 20, 3), many = pass_points("b.", 40, 0);
  const SittingVerdict alone = judge_sitting(few);
  EXPECT_TRUE(alone.a.has_value()) << alone.refusal();
  EXPECT_NE(alone.refusal().find("(a) 3 of 20 points' passes differ by more than 10%"), std::string::npos) << alone.refusal();
  const SittingVerdict together = judge_sitting(pooled(few, many));
  EXPECT_FALSE(together.refused()) << together.refusal();
  EXPECT_EQ(together.points, 60u);
  EXPECT_EQ(together.disagreeing.size(), 3u);

  const std::vector<PassPoint> seven = pass_points("c.", 140, 7), one = pass_points("d.", 20, 1);
  EXPECT_FALSE(judge_sitting(seven).refused()) << judge_sitting(seven).refusal();
  EXPECT_FALSE(judge_sitting(one).refused()) << judge_sitting(one).refusal();
  const SittingVerdict skewed = judge_sitting(pooled(seven, one));
  EXPECT_FALSE(skewed.a.has_value()) << skewed.refusal();
  ASSERT_TRUE(skewed.b.has_value());
  EXPECT_NE(skewed.b->find("(b) 8 of 8 disagreeing points slower in sweep pass 0"), std::string::npos) << *skewed.b;
  EXPECT_FALSE(skewed.c.has_value());
  ASSERT_EQ(skewed.disagreeing.size(), 8u);
  const PassDisagreement& d = skewed.disagreeing.back();
  EXPECT_EQ(d.shape, "d.0");
  EXPECT_EQ(d.readings[0].median_ps, 120'000'000u);
  EXPECT_EQ(d.readings[1].median_ps, 100'000'000u);
  EXPECT_EQ(d.entered_pass, 0u);
  EXPECT_EQ(d.entered_ps, 114'000'000u);
  // (c) is per point: a pooled long point refuses wherever it sits.
  std::vector<PassPoint> long_one = pass_points("e.", 20, 1);
  long_one[0].readings[0].median_ps = 1'000'000'000;
  EXPECT_TRUE(judge_sitting(pooled(many, long_one)).c.has_value());
}

// One run's two artifacts pooled: 204 points, 8 disagreeing (5 slower in pass 0, 3 in pass 1), none at 1 ms. (a)
// holds at 8 of 204 (3.9%), (b) at p = 2 x 93 / 256 = 186 / 256, (c) is clear: the sitting passes.
TEST(Calibrate, ARunsTwoArtifactsPooledWithinTheBoundsPass) {
  const SittingVerdict v = judge_sitting(pooled(pass_points("f.", 100, 5, 0), pass_points("g.", 104, 3, 1)));
  EXPECT_FALSE(v.refused()) << v.refusal();
  EXPECT_EQ(v.refusal(), "");
  EXPECT_EQ(v.points, 204u);
  ASSERT_EQ(v.disagreeing.size(), 8u);
  std::size_t in_pass0 = 0;
  for (const PassDisagreement& d : v.disagreeing) in_pass0 += d.slower_pass == 0;
  EXPECT_EQ(in_pass0, 5u);
}

// A K = 1 multi-dispatch point is a single row where either of its passes makes it one: here pass 0 proves single by
// a one-dispatch run (so there the point is an ordinary run point) and pass 1 by the whole-chunk bound, and the point
// is larger in pass 0. Its whole-chunk constraint still binds, at that larger target, and raises the fit.
TEST(Calibrate, AOneChunkPointIsASingleRowWhereEitherPassMakesItOne) {
  CalibrationSpec two = spec();
  two.dispatches = 2;
  std::vector<SweepPoint> points = two_dispatch_sweep([](std::uint32_t) { return 2u; });
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    points.push_back(make_point("one", false, pass, {chunk_cols(80, 2, 1)}, kTruth, 1.0, kB, pass == 0 ? 1u : 2u, 2));
  // Its pass-1 run (two dispatches, another run than pass 0's) reads short, so its own whole-chunk bound is slack: only
  // the paired points' bounds can raise the fit.
  set_median(at(points, "one", 1, 1), kB + 1'000);
  for (SweepPoint& p : points)
    if (p.chunks == 1 && p.pass == 0 && p.shape != "one") set_median(p, std::uint64_t(std::llround(double(*p.median_ps) / 1000.0 * 1.05)));
  const CostCalibration c = calibrate_cost(points, two);
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.single_forms, (std::map<std::uint32_t, SingleForm>{{0, SingleForm::OneDispatchRun}, {1, SingleForm::WholeChunkBound}}));
  std::size_t held = 0;
  for (const SweepPoint& p : points)
    if (p.chunks == 1 && p.pass == 0 && p.shape != "one") {
      ++held;
      EXPECT_GE(single_at(c, p), target_of(c, p)) << p.shape << ": the whole-chunk bound at its larger (pass 0) target";
    }
  EXPECT_EQ(held, 9u);
  EXPECT_TRUE(term(c, "fixed").raised_from_ps.has_value()) << all_lines(c);
  EXPECT_NE(all_lines(c).find("term fixed raised by the single check"), std::string::npos) << all_lines(c);
}

// A pair matched by shape, K, granularity and recorded counts whose passes measured different work (other run
// columns, or other brackets) is refused by name, never collapsed.
TEST(Calibrate, APairThatMeasuredDifferentWorkIsRefusedByName) {
  std::vector<SweepPoint> columns = growing_sweep();
  SweepPoint& p = at(columns, "grow.1920x16.r1", 4, 1);
  for (auto& [name, v] : p.columns)
    if (name == "texels") v += 4;
  for (std::vector<std::uint64_t>& c : p.chunk_columns) c[3] += 1;
  const CostCalibration a = calibrate_cost(columns, spec());
  EXPECT_TRUE(a.refused);
  EXPECT_NE(a.refusal.find("a point's passes measured different work: grow.1920x16.r1 K=4 (node), sweep passes 0 and 1 differ in "
                           "their run columns"),
            std::string::npos)
      << a.refusal;
  std::vector<SweepPoint> brackets = growing_sweep();
  at(brackets, "grow.2560x8.r2", 12, 0).brackets = 2;
  const CostCalibration b = calibrate_cost(brackets, spec());
  EXPECT_TRUE(b.refused);
  EXPECT_NE(b.refusal.find("a point's passes measured different work: grow.2560x8.r2 K=12 (node), sweep passes 0 and 1 differ in "
                           "their brackets"),
            std::string::npos)
      << b.refusal;
}

/// Pass pairs of a fit's own points, as a caller pooling a sitting hands them to judge_sitting.
std::vector<PassPoint> pairs_of(const std::vector<SweepPoint>& points) {
  std::vector<PassPoint> out;
  for (const SweepPoint& p : points) {
    PassPoint* q = nullptr;
    for (PassPoint& o : out)
      if (o.shape == p.shape && o.chunks == p.chunks) q = &o;
    if (!q) q = &out.emplace_back(PassPoint{p.shape, p.chunks, p.granularity, {}});
    q->readings.push_back({p.pass, *p.median_ps, std::int64_t(*p.median_ps) - std::int64_t(*p.empty_median_ps)});
  }
  return out;
}
/// Twenty points a pass: 1920 x 16 and 2560 x 8 at radius 1 and 2, and the tiny 80 x 2 at radius 1, K in {1, 4, 12, 36}.
std::vector<SweepPoint> twenty_sweep() {
  std::vector<SweepPoint> out;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (std::uint32_t k : kGrowK) {
      for (std::uint32_t r : {1u, 2u}) out.push_back(growing(1920, 16, r, k, pass)), out.push_back(growing(2560, 8, r, k, pass));
      out.push_back(growing(80, 2, 1, k, pass));
    }
  return out;
}

// A fit that is part of a sitting takes (a) and (b) from the sitting's pooled verdict (CalibrationSpec::sitting): 3 of
// its 20 points disagree, which refuses on (a) alone, and fits beside 40 agreeing points of the same sitting (3 of 60).
// (c) stays per point, on the fit's own points; and a pooled verdict that refuses on (b) refuses a fit whose own
// points agree.
TEST(Calibrate, APooledVerdictJudgesAAndBForAFitThatIsPartOfTheSitting) {
  std::vector<SweepPoint> points = twenty_sweep();
  scale(points, "grow.80x2.r1", 1, 0, 1.2);
  scale(points, "grow.80x2.r1", 4, 1, 1.2);
  scale(points, "grow.1920x16.r1", 1, 0, 1.2);
  const CostCalibration alone = calibrate_cost(points, spec());
  EXPECT_TRUE(alone.refused);
  EXPECT_NE(alone.refusal.find("(a) 3 of 20 points' passes differ by more than 10%"), std::string::npos) << alone.refusal;
  CalibrationSpec part = spec();
  part.sitting = judge_sitting(pooled(pairs_of(points), pass_points("other.", 40, 0)));
  ASSERT_FALSE(part.sitting->refused()) << part.sitting->refusal();
  const CostCalibration c = calibrate_cost(points, part);
  ASSERT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.provenance, Cost::Provenance::Calibrated) << c.refusal;
  EXPECT_EQ(c.disagreeing.size(), 3u) << "the fit lists its own disagreeing points";
  EXPECT_EQ(point_lines(c), 20u);
  EXPECT_NE(all_lines(c).find("(a) and (b) judged over the sitting's 60 points"), std::string::npos) << all_lines(c);
  std::vector<SweepPoint> long_one = points;
  set_median(at(long_one, "grow.1920x16.r1", 1, 0), 1'000'000);
  const CostCalibration l = calibrate_cost(long_one, part);
  EXPECT_TRUE(l.refused);
  EXPECT_NE(l.refusal.find("(c) 1 disagreeing point with a larger median of 1 ms or more: grow.1920x16.r1 K=1"), std::string::npos)
      << l.refusal;
  CalibrationSpec skewed = spec();
  skewed.sitting = judge_sitting(pass_points("skew.", 200, 8, 1));
  ASSERT_TRUE(skewed.sitting->b.has_value());
  const CostCalibration s = calibrate_cost(growing_sweep(), skewed);
  EXPECT_TRUE(s.refused);
  EXPECT_NE(s.refusal.find("(b) 8 of 8 disagreeing points slower in sweep pass 1"), std::string::npos) << s.refusal;
}

// The between-pass bounds compare exactly two passes: a fit over three passes is refused by name, and judge_sitting
// refuses a sitting of three pass ids, or a point whose readings are not one each of two passes, without computing (b).
TEST(Calibrate, MoreThanTwoPassesAreRefusedByName) {
  const CostCalibration three = calibrate_cost(growing_sweep(3), spec());
  EXPECT_TRUE(three.refused);
  EXPECT_NE(three.refusal.find("3 passes over the sweep (0, 1, 2): the between-pass rule compares exactly two"), std::string::npos)
      << three.refusal;
  std::vector<PassPoint> ps = pass_points("p.", 200, 8, 0);
  for (std::size_t i = 100; i < 200; ++i)
    for (PassDisagreement::Reading& r : ps[i].readings) r.pass += 1;  // passes 1 and 2
  const SittingVerdict v = judge_sitting(ps);
  ASSERT_TRUE(v.pairing.has_value());
  EXPECT_NE(v.pairing->find("3 passes over the sweep (0, 1, 2)"), std::string::npos) << *v.pairing;
  EXPECT_FALSE(v.b.has_value()) << "no sign test over other than two passes";
  EXPECT_TRUE(v.refused());
  std::vector<PassPoint> twice = pass_points("t.", 20, 0);
  twice[3].readings[1].pass = 0;
  const SittingVerdict w = judge_sitting(twice);
  ASSERT_TRUE(w.pairing.has_value());
  EXPECT_NE(w.pairing->find("t.3 K=1: its readings are not one each of two passes (0, 0)"), std::string::npos) << *w.pairing;
}

// The pass a point enters at is its larger corrected median, not its larger raw one: pass 0 is slower as measured
// (13.3% apart: it disagrees), but pass 1's empty bracket reads 1 us, so pass 1's corrected median is the larger.
TEST(Calibrate, TheLargerPassIsTheLargerCorrectedMedianNotTheLargerRaw) {
  std::vector<SweepPoint> points = forty_sweep();
  SweepPoint& p1 = at(points, "grow.640x4.r1", 1, 1);
  ASSERT_EQ(*p1.median_ps, 11'920'000u);
  set_median(at(points, "grow.640x4.r1", 1, 0), 13'500);
  p1.empty_samples_ns.assign(kTimingRepeats, 1'000);
  p1.empty_median_ps = median_of_ns(p1.empty_samples_ns);
  const CostCalibration c = calibrate_cost(points, spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  ASSERT_EQ(c.bracket_ns, kB) << c.bracket_source;
  ASSERT_EQ(c.disagreeing.size(), 1u);
  const PassDisagreement& d = c.disagreeing[0];
  EXPECT_EQ(d.slower_pass, 0u);
  EXPECT_EQ(d.readings[0].corrected_ps, 7'500'000);   // 13.5 us less B
  EXPECT_EQ(d.readings[1].corrected_ps, 10'920'000);  // 11.92 us less its own empty median, 1 us
  EXPECT_EQ(d.entered_pass, 1u);
  EXPECT_EQ(d.entered_ps, 10'920'000u);
  const std::string lines = all_lines(c);
  EXPECT_NE(lines.find("point grow.640x4.r1 K=1 (node, sweep pass 1) growing: fixed=1 unit=4 taps=25600 texels=2560 median 11920 ns, "
                       "empty 1000 ns, target 10920 ns"),
            std::string::npos)
      << lines;
  EXPECT_NE(lines.find("slower in sweep pass 0; entered the fit at sweep pass 1's 10920 ns"), std::string::npos) << lines;
}

// ---- The judge's subtraction, the exact program, negative targets -----------------------------------------------

using Rows = std::vector<std::vector<std::int64_t>>;
/// Term i of the program's optimum is exactly num / den.
::testing::AssertionResult term_is(const EnvelopeSolution& c, std::size_t i, std::int64_t num, std::int64_t den) {
  if (!c) return ::testing::AssertionFailure() << "not fitted: " << c.why;
  if (c.row.num[i] * LpInt(den) == LpInt(num) * c.row.den) return ::testing::AssertionSuccess();
  return ::testing::AssertionFailure() << "term " << i << " is " << c.row.num[i].to_string() << " / " << c.row.den.to_string()
                                       << ", not " << num << " / " << den;
}
/// Independent weights for the small vertex oracle: how many doublings before each target reaches the
/// top octave? These programs use the default 1 us floor.
std::vector<std::int64_t> weights(const std::vector<std::int64_t>& t, std::size_t rows = SIZE_MAX) {
  rows = std::min(rows, t.size());
  std::int64_t top = 1;
  for (std::size_t j = 0; j < rows; ++j)
    while (2 * top <= std::max<std::int64_t>(1'000'000, t[j])) top *= 2;
  std::vector<std::int64_t> w(rows, 1);
  for (std::size_t j = 0; j < rows; ++j)
    while (w[j] * std::max<std::int64_t>(1'000'000, t[j]) < top) w[j] *= 2;
  return w;
}

/// Every row covered exactly (X num >= t den), and the optimum's weighted sum over the objective rows exactly
/// num / den.
::testing::AssertionResult optimum_is(const EnvelopeSolution& c, const Rows& X, const std::vector<std::int64_t>& t,
                                      std::int64_t num, std::int64_t den, std::size_t objective_rows = SIZE_MAX) {
  if (!c) return ::testing::AssertionFailure() << "not fitted: " << c.why;
  const auto w = weights(t, objective_rows);
  LpInt sum(0);
  for (std::size_t j = 0; j < X.size(); ++j) {
    LpInt e(0);
    for (std::size_t i = 0; i < X[j].size(); ++i) e += LpInt(X[j][i]) * c.row.num[i];
    if (e < LpInt(t[j]) * c.row.den) return ::testing::AssertionFailure() << "row " << j << " uncovered";
    if (j < objective_rows) sum += e * LpInt(w[j]);
  }
  if (sum != c.row.objective) return ::testing::AssertionFailure() << "the weighted estimate is not the program's objective";
  if (sum * LpInt(den) != LpInt(num) * c.row.den)
    return ::testing::AssertionFailure() << "the optimum is " << sum.to_string() << " / " << c.row.den.to_string() << ", not "
                                         << num << " / " << den;
  return ::testing::AssertionSuccess();
}

// At B = 0 even a zero target weighs no more than one at 1 us. The first three rows have weights
// 16, 2 and 1; the last constrains only, so it must not enter even the normalisation. Thus g = (17, 5):
// buy the whole 2^23 in the second term. An absolute objective splits it equally.
TEST(Calibrate, RelativeWeightsAreExactAndFloorEvenAtAZeroBracket) {
  const Rows X{{1, 0}, {0, 2}, {1, 1}, {0, 1024}};
  const std::vector<std::int64_t> t{0, 1 << 22, 1 << 23, 1LL << 32};
  const EnvelopeSolution c = envelope_lp(X, t, 3);
  ASSERT_TRUE(c) << c.why;
  EXPECT_TRUE(term_is(c, 0, 0, 1));
  EXPECT_TRUE(term_is(c, 1, 1 << 23, 1));
  EXPECT_EQ(c.row.objective, LpInt(5 << 23) * c.row.den);
  // At B = 5 us, weights 2, 2, 1 give g = (3, 5). Buy only the 2^22 the last constraint demands in y.
  const EnvelopeSolution b = envelope_lp(X, t, 3, 5000);
  ASSERT_TRUE(b) << b.why;
  EXPECT_TRUE(term_is(b, 0, 1 << 22, 1));
  EXPECT_TRUE(term_is(b, 1, 1 << 22, 1));
  EXPECT_EQ(b.row.objective, LpInt(8 << 22) * b.row.den);
}

// A flags-like scan spans tiny and frame-sized chunks. Each pass and each point carries its own noise;
// charging long runs absolutely can make fixed absorb that noise. The device's 20 ps a unit is primary;
// 900 ps is the high-contrast stress arm, where even the fixed term must stay within 1.4 of truth.
TEST(Calibrate, ANoisyScanRecoversBothDeviceAndStressPrices) {
  std::vector<SweepPoint> plan;
  for (std::uint32_t pass = 0; pass < 2; ++pass) {
    // Read B on the tiny shape alone: a long growing scan's noisy intercept can swamp the fixed price.
    for (std::uint32_t k : {1u, 2u, 4u, 8u})
      plan.push_back(make_point("tiny", true, pass, std::vector<std::vector<std::uint64_t>>(k, {1, 256, 0, 0})));
    for (std::uint64_t units : {36u * 4096, 36u * 65536, 36u * 262144})
      for (std::uint32_t k : kGrowK)
        plan.push_back(make_point("scan." + std::to_string(units), false, pass,
                                  std::vector<std::vector<std::uint64_t>>(k, {1, units / k, 0, 0})));
  }
  for (double price : {20.0, 900.0}) {
    SyntheticSitting s;
    s.truth_ps = {{"fixed", 4e6}, {"unit", price}};
    s.pass_scale = {0.98, 1.02};
    s.point_noise = 0.01;
    std::map<std::string, std::pair<double, double>> ratios;
    for (s.seed = 1; s.seed <= 16; ++s.seed) {
      s.empty_offset_ns = s.seed % 2 ? 1 : -1;
      const PlanRecovery r = plan_recovery(plan, spec({"fixed", "unit"}), s, price == 900 ? 1.4 : 1.2);
      ASSERT_EQ(r.fit.provenance, Cost::Provenance::Calibrated) << r.fit.refusal;
      for (const TermRecovery& t : r.terms) {
        EXPECT_TRUE(t.ok && (t.name == "fixed" || t.ratio <= 1.2)) << price << " ps, seed " << s.seed << ", "
                                                                   << t.name << " recovered at " << t.ratio;
        auto& [lo, hi] = ratios.try_emplace(t.name, t.ratio, t.ratio).first->second;
        lo = std::min(lo, t.ratio), hi = std::max(hi, t.ratio);
      }
    }
    for (const auto& [name, range] : ratios)
      std::printf("scan at %.0f ps: %s recovered at %.6f to %.6f\n", price, name.c_str(), range.first, range.second);
  }
}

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
    EXPECT_FALSE(run_over_estimate(*p.median_ps, subtracted, c.envelope.fixed.value() / 1000 * p.chunks))
        << p.shape << " K=" << p.chunks << ": the judge would fail it at " << c.envelope.fixed.value() << " fs a dispatch";
  }
  EXPECT_EQ(c.envelope.fixed.value(), 5'500'000'000u) << "5 us, the K = 1 run's corrected median, +10%";
}

// A near-collinear sweep, M = 2e6 and 1e5, targets 1, 2, 1, 1, 1 ns, whose ratio test meets a tiny entry at a ratio of
// about 1 (a float simplex's relative pivot floor skipped it at M = 1e5 and left a row uncovered): exactly at its
// optimum, (1000 / M, 1000 / (M - 1), 1000) ps (as an exact enumeration of the vertices finds).
TEST(Calibrate, TheRatioTestTakesEveryPositiveEntry) {
  for (const std::int64_t M : {2'000'000, 100'000}) {
    const Rows X{{M, M - 1, 0}, {M + 1, M, 1}, {0, 0, 1}, {M, 0, 0}, {0, M - 1, 0}};
    const std::vector<std::int64_t> t{1000, 2000, 1000, 1000, 1000};
    const EnvelopeSolution c = envelope_lp(X, t);
    ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
    EXPECT_TRUE(term_is(c, 0, 1000, M)) << "M " << M;
    EXPECT_TRUE(term_is(c, 1, 1000, M - 1)) << "M " << M;
    EXPECT_TRUE(term_is(c, 2, 1000, 1)) << "M " << M;
    // Its summed estimate, the column sums (3M + 1, 3M - 2, 2) priced: 1000 (3M + 1) / M + 1000 (3M - 2) / (M - 1) + 2000
    // = (8000 M^2 - 6000 M - 1000) / (M (M - 1)).
    const std::int64_t num = 8000 * M * M - 6000 * M - 1000, den = M * (M - 1);
    EXPECT_TRUE(optimum_is(c, X, t, num, den)) << "M " << M;
  }
}

// A growing sweep's per-dispatch count proportional to fixed: when (6, 18) enters with (10, 30) basic, an entry that is
// exactly zero must not be taken for a positive one by rounding. Rows (fixed, count) in two passes, corrected targets
// in ns; every row covered.
TEST(Calibrate, ProportionalColumnsAreFitted) {
  const Rows rows{{1, 1}, {4, 4}, {12, 12}, {10, 30}, {3, 3}, {6, 18}, {10, 70}};
  const std::vector<std::int64_t> ns{197, 788, 2364, 2482, 514, 1668, 5785};
  Rows X;
  std::vector<std::int64_t> t;
  for (int pass = 0; pass < 2; ++pass)
    for (std::size_t j = 0; j < rows.size(); ++j) X.push_back(rows[j]), t.push_back(ns[j] * 1000);
  const EnvelopeSolution c = envelope_lp(X, t);
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
  // The optimum, (400250 / 3, 190750 / 3) ps, its weighted sum (g = 2 x (142, 290)) 224,306,000 / 3 ps; every row covered.
  EXPECT_TRUE(term_is(c, 0, 400250, 3));
  EXPECT_TRUE(term_is(c, 1, 190750, 3));
  EXPECT_TRUE(optimum_is(c, X, t, 224'306'000, 3));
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
  ASSERT_FALSE(fit.refused) << fit.refusal;
  EXPECT_EQ(fit.bracket_ns, 6'000u) << fit.bracket_source;
  // No single row short (the K = 1 row is tight), so the final row is the optimum + 10%, rounded up: 146,758,334 and
  // 69,941,667 fs.
  EXPECT_EQ(term(fit, "fixed").envelope_fs, 146'758'334u);
  EXPECT_EQ(term(fit, "count").envelope_fs, 69'941'667u);
  for (const SweepPoint& p : points) EXPECT_GE(envelope_at(fit, p), target_of(fit, p)) << p.shape << " K=" << p.chunks;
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
    EXPECT_EQ(f.envelope_fs, std::uint64_t(kOv.at(f.name) * 1100)) << f.name << ": fitted " << f.fitted_ps;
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
  for (const TermFit& f : c.fit) EXPECT_GE(double(f.envelope_fs), kOv.at(f.name) * 1100) << f.name;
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

// (a) Long shapes alone under 4.5% scatter (within the between-pass bound): no intercept reads B, so B is (i), the
// tiny shapes' empty median, said so. (At 3% one radius-1 shape qualifies by chance: a standard error is itself an
// estimate.)
TEST(Calibrate, NoisyLongShapesAloneTakeTheTinyEmptyMedian) {
  const CostCalibration c = calibrate_cost(noisy_growing_sweep(false, 0.045, 5), spec());
  ASSERT_FALSE(c.refused) << c.refusal;
  for (const BracketReading& r : c.intercepts) EXPECT_FALSE(r.qualified) << r.shape << " pass " << r.pass;
  EXPECT_EQ(c.bracket_ns, kB) << c.bracket_source;
  EXPECT_NE(c.bracket_source.find("no intercept qualifying"), std::string::npos) << c.bracket_source << "\n" << all_lines(c);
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

// (c) A negative intercept never makes B negative: floored at 0, the whole of (i) recorded as the over-charge.
TEST(Calibrate, ANegativeInterceptNeverMakesBNegative) {
  std::vector<SweepPoint> points = growing_sweep();
  for (SweepPoint& p : points) {
    p.samples_ns.assign(kTimingRepeats, p.samples_ns[0] - 8'000);  // the intercept at -2000 ns, the empty bracket 6000
    p.median_ps = median_of_ns(p.samples_ns);
  }
  const CostCalibration c = calibrate_cost(points, spec());
  EXPECT_EQ(c.bracket_ns, 0u) << c.bracket_source;
  EXPECT_NE(c.bracket_source.find("floored at 0"), std::string::npos) << c.bracket_source;
  EXPECT_FALSE(c.refused) << c.refusal;
  EXPECT_EQ(c.bracket_overcharge_ns, kB);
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
      EXPECT_EQ(t.final_fs, std::uint64_t(t.truth_ps * 1100)) << t.name << ", mixed " << (mixed ? "in" : "out");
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

/// The least weighted sum over every vertex of {c >= 0, X c >= t} (three columns), exactly as num / den: an
/// independent solve of the envelope's program by Cramer's rule over every triple of tight constraints.
std::pair<LpInt, LpInt> brute_minimum(const Rows& X, const std::vector<std::int64_t>& t) {
  const auto w = weights(t);
  Rows A = X;
  std::vector<std::int64_t> b = t;
  for (std::size_t i = 0; i < 3; ++i) {
    std::vector<std::int64_t> e(3, 0);
    e[i] = 1;
    A.push_back(e), b.push_back(0);
  }
  const auto det3 = [](const LpInt m[3][3]) {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
  };
  std::optional<std::pair<LpInt, LpInt>> best;
  for (std::size_t p = 0; p < A.size(); ++p)
    for (std::size_t q = p + 1; q < A.size(); ++q)
      for (std::size_t r = q + 1; r < A.size(); ++r) {
        const std::size_t pick[3] = {p, q, r};
        LpInt m[3][3];
        for (int i = 0; i < 3; ++i)
          for (int k = 0; k < 3; ++k) m[i][k] = LpInt(A[pick[i]][k]);
        LpInt d = det3(m);
        if (d.is_zero()) continue;
        LpInt x[3];
        for (int k = 0; k < 3; ++k) {
          LpInt mk[3][3];
          for (int i = 0; i < 3; ++i)
            for (int kk = 0; kk < 3; ++kk) mk[i][kk] = kk == k ? LpInt(b[pick[i]]) : m[i][kk];
          x[k] = det3(mk);
        }
        if (d.negative()) d = -d, x[0] = -x[0], x[1] = -x[1], x[2] = -x[2];
        bool feasible = true;
        LpInt sum(0);
        for (std::size_t j = 0; j < A.size() && feasible; ++j) {
          const LpInt e = LpInt(A[j][0]) * x[0] + LpInt(A[j][1]) * x[1] + LpInt(A[j][2]) * x[2];
          feasible = e >= LpInt(b[j]) * d;
          if (j < X.size()) sum += e * LpInt(w[j]);
        }
        if (feasible && (!best || sum * best->second < best->first * d)) best = {sum, d};
      }
  return *best;
}

// The envelope is the tightest: its weighted sum equals the best feasible vertex, found by enumeration, on small
// noisy cases; a least-squares fit raised to cover the largest residual (a uniform raise) is looser.
TEST(Calibrate, TheEnvelopeIsTheTightest) {
  std::mt19937 rng(7);
  for (int trial = 0; trial < 5; ++trial) {
    Rows Xi;
    std::vector<std::int64_t> ti;
    std::vector<std::vector<double>> X;
    std::vector<double> t;
    for (int j = 0; j < 16; ++j) {
      const std::int64_t k = 1 + std::int64_t(rng() % 200), w = (1 + std::int64_t(rng() % 5000)) * k;
      Xi.push_back({3, k, w});
      ti.push_back(std::llround((20'000.0 * 3 + 9'000.0 * double(k) + 40.0 * double(w)) * (1 + double(rng() % 400) / 1000.0)));
      X.push_back({3.0, double(k), double(w)});
      t.push_back(double(ti.back()));
    }
    const EnvelopeSolution c = envelope_lp(Xi, ti);
    ASSERT_TRUE(c) << c.why;
    const auto [best_num, best_den] = brute_minimum(Xi, ti);
    for (std::size_t j = 0; j < Xi.size(); ++j) {
      LpInt e(0);
      for (std::size_t i = 0; i < 3; ++i) e += LpInt(Xi[j][i]) * c.row.num[i];
      EXPECT_GE(e, LpInt(ti[j]) * c.row.den) << "trial " << trial << " point " << j;
    }
    EXPECT_EQ(c.row.objective * best_den, best_num * c.row.den) << "trial " << trial << ": the optimum is the least vertex";
    const double best = ratio_to_double(best_num, best_den);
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
    const auto w = weights(ti);
    for (std::size_t j = 0; j < X.size(); ++j)
      uni += double(w[j]) * raise * (ls[0] * X[j][0] + ls[1] * X[j][1] + ls[2] * X[j][2]);
    EXPECT_GT(uni, best) << "trial " << trial;
  }
  // A positive target on a row of zeros is infeasible.
  const EnvelopeSolution none = envelope_lp({{0, 0}, {1, 2}}, {5, 1});
  EXPECT_EQ(none.status, EnvelopeSolution::Status::Failed);
  EXPECT_NE(none.why.find("no row found: row 0 has a positive target on no column"), std::string::npos) << none.why;
  const EnvelopeSolution negative = envelope_lp({{1, -1}}, {1});
  EXPECT_NE(negative.why.find("a negative entry"), std::string::npos) << negative.why;
}

// Columns of very different magnitude across rows (counts of 1 and of 1e12): c = 1 exactly covers both rows.
TEST(Calibrate, ColumnsOfDifferentMagnitudeAreFitted) {
  const EnvelopeSolution c = envelope_lp({{1}, {1'000'000'000'000}}, {1, 1});
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
  EXPECT_TRUE(term_is(c, 0, 1, 1));
}

// A near-collinear sweep (M = 2^25: rows (M, M+1) and (M-1, M) on the first two columns, beside the axes) with 85 unit
// rows on two more columns: fitted, every row covered, at the optimum (1/M, 3/(M+1), 1, 1)'s summed estimate.
TEST(Calibrate, ANearCollinearSweepIsFitted) {
  const std::int64_t M = std::int64_t(1) << 25;
  Rows X{{M, M + 1, 0, 0}, {M - 1, M, 0, 0}, {M, 0, 0, 0}, {0, M + 1, 0, 0}, {1, 1, 0, 0}};
  std::vector<std::int64_t> t{1, 2, 1, 3, 0};
  for (int k = 0; k < 85; ++k) X.push_back(k % 2 ? std::vector<std::int64_t>{0, 0, 0, 1} : std::vector<std::int64_t>{0, 0, 1, 0}), t.push_back(1);
  const EnvelopeSolution c = envelope_lp(X, t);
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
  EXPECT_TRUE(term_is(c, 0, 1, M));
  EXPECT_TRUE(term_is(c, 1, 3, M + 1));
  EXPECT_TRUE(term_is(c, 2, 1, 1));
  EXPECT_TRUE(term_is(c, 3, 1, 1));
  EXPECT_TRUE(optimum_is(c, X, t, 97, 1));  // (3M + 1) / M + (3M + 3) / (M + 1) + 85 + 6 = 97 (and the oracle's)
}

// ---- The program's reds from three rounds of a float simplex, each at its exact optimum ------------------------

// One objective row beside a 2^34 count (admitted: up to 2^53) on a column the objective does not charge: the optimum
// is 1, at (1, 0, 1), the vertex Bland's rule reaches ((0, 2^-26, 2) is optimal too; an exact enumeration finds both).
TEST(Calibrate, OneObjectiveRowBesideA2To34Count) {
  const Rows X{{1, std::int64_t(1) << 26, 0}, {0, 1, std::int64_t(1) << 34}, {1, 0, 1}};
  const std::vector<std::int64_t> t{1, 1, 2};
  const EnvelopeSolution c = envelope_lp(X, t, 1);
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
  EXPECT_TRUE(optimum_is(c, X, t, 1, 1, 1));
  EXPECT_TRUE(term_is(c, 0, 1, 1));
  EXPECT_TRUE(term_is(c, 1, 0, 1));
  EXPECT_TRUE(term_is(c, 2, 1, 1));
}

// A 2^53 count (the admitted bound itself) on a zero-target row, one objective row: the optimum is 9/8, at (1, 1/8),
// the only optimal vertex.
TEST(Calibrate, A2To53CountOnAZeroTargetRow) {
  const Rows X{{1, 1}, {1, 0}, {1, 8}, {0, std::int64_t(1) << 53}};
  const std::vector<std::int64_t> t{0, 1, 2, 0};
  const EnvelopeSolution c = envelope_lp(X, t, 1);
  ASSERT_EQ(c.status, EnvelopeSolution::Status::Fitted) << c.why;
  EXPECT_TRUE(optimum_is(c, X, t, 9, 8, 1));
  EXPECT_TRUE(term_is(c, 0, 1, 1));
  EXPECT_TRUE(term_is(c, 1, 1, 8));
  // One past the bound is refused by name, before the solve.
  const EnvelopeSolution past = envelope_lp({{1, 1}, {1, 0}, {1, 8}, {0, (std::int64_t(1) << 53) + 1}}, t, 1);
  EXPECT_EQ(past.status, EnvelopeSolution::Status::Failed);
  EXPECT_EQ(past.why, "row 3: an entry of 9007199254740993, above the admitted 2^53");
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
      f.passes[t].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
      f.passes[t].cut = CutAxis{"items", 8, std::nullopt};
    }
    f.passes[3].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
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
    f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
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
