// A pass's Cost calibrated on the stamp-free form (palladion/graph/check/calibrate.h).
#include "palladion/graph/check/calibrate.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <tuple>

#include "palladion/graph/check/keep_awake.h"

namespace palladion::graph::check {

namespace {

std::string fmt(const char* f, double v) {
  char b[64];
  std::snprintf(b, sizeof b, f, v);
  return b;
}

std::string granularity_name(RunGranularity g) { return g == RunGranularity::Pass ? "pass" : "node"; }

std::string point_name(const SweepPoint& p) {
  return p.shape + " K=" + std::to_string(p.chunks) + " (" + granularity_name(p.granularity) + ", sweep pass " +
         std::to_string(p.pass) + ")";
}

const std::uint64_t* column(const SweepPoint& p, const std::string& name) {
  for (const auto& [n, v] : p.columns)
    if (n == name) return &v;
  return nullptr;
}

}  // namespace

namespace {

// An unsigned integer as wide as it needs, little-endian 32-bit limbs, no leading zero limb: the sign test's exact
// sums (2^n, and its binomial tail) outgrow any fixed width the fit's point counts could reach.
using Big = std::vector<std::uint32_t>;
void trim(Big& a) {
  while (!a.empty() && a.back() == 0) a.pop_back();
}
void mul_small(Big& a, std::uint64_t m) {
  unsigned __int128 carry = 0;
  for (std::uint32_t& l : a) {
    const unsigned __int128 v = (unsigned __int128)l * m + carry;
    l = std::uint32_t(v);
    carry = v >> 32;
  }
  for (; carry; carry >>= 32) a.push_back(std::uint32_t(carry));
  trim(a);
}
// a / d, where d divides a (each use is an exact step of a binomial coefficient).
void div_exact(Big& a, std::uint64_t d) {
  unsigned __int128 rem = 0;
  for (std::size_t i = a.size(); i-- > 0;) {
    const unsigned __int128 v = (rem << 32) | a[i];
    a[i] = std::uint32_t(v / d);
    rem = v % d;
  }
  trim(a);
}
void add_to(Big& a, const Big& b) {
  if (a.size() < b.size()) a.resize(b.size(), 0);
  std::uint64_t carry = 0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    const std::uint64_t v = std::uint64_t(a[i]) + (i < b.size() ? b[i] : 0) + carry;
    a[i] = std::uint32_t(v);
    carry = v >> 32;
  }
  if (carry) a.push_back(std::uint32_t(carry));
}
bool less(const Big& a, const Big& b) {
  if (a.size() != b.size()) return a.size() < b.size();
  for (std::size_t i = a.size(); i-- > 0;)
    if (a[i] != b[i]) return a[i] < b[i];
  return false;
}

}  // namespace

bool same_pass_skew_refuses(std::uint32_t slower_first, std::uint32_t slower_second) {
  const std::uint64_t n = std::uint64_t(slower_first) + slower_second, k = std::max(slower_first, slower_second);
  // The tail sum_{i >= k} C(n, i), from C(n, n) = 1 down: C(n, i - 1) = C(n, i) x i / (n - i + 1), each division exact.
  Big c{1}, tail{1};
  for (std::uint64_t i = n; i > k; --i) {
    mul_small(c, i);
    div_exact(c, n - i + 1);
    add_to(tail, c);
  }
  // Two-sided p = 2 x tail / 2^n; p < 1/100 exactly where 200 x tail < 2^n.
  mul_small(tail, 200);
  Big two_n(std::size_t(n / 32 + 1), 0);
  two_n.back() = std::uint32_t(1) << (n % 32);
  return less(tail, two_n);
}

std::string SittingVerdict::refusal() const {
  std::string out;
  for (const std::optional<std::string>* r : {&pairing, &a, &b, &c})
    if (*r) out += (out.empty() ? "" : "; ") + **r;
  return out;
}

SittingVerdict judge_sitting(std::span<const PassPoint> points, std::uint64_t preflight_spread_ns) {
  SittingVerdict v;
  v.preflight_spread_ns = std::min(preflight_spread_ns, kAwakeBandNs);
  v.points = points.size();
  std::set<std::uint32_t> passes;
  for (const PassPoint& p : points)
    for (const PassDisagreement::Reading& r : p.readings) passes.insert(r.pass);
  const std::string spread = fmt("%.0f%%", kMaxBetweenPassSpread * 100) +
                             (v.preflight_spread_ns ? " and " + std::to_string(v.preflight_spread_ns) + " ns" : "");
  // The pairing the bounds stand on: exactly two passes over the sweep, each point's readings one each of them.
  std::vector<std::string> unpaired;
  if (passes.size() > 2) {
    std::string ids;
    for (std::uint32_t p : passes) ids += (ids.empty() ? "" : ", ") + std::to_string(p);
    unpaired.push_back(std::to_string(passes.size()) + " passes over the sweep (" + ids +
                       "): the between-pass rule compares exactly two");
  }
  for (const PassPoint& p : points) {
    if (p.readings.size() < 2) continue;
    if (p.readings.size() == 2 && p.readings[0].pass != p.readings[1].pass) continue;
    std::string ids;
    for (const PassDisagreement::Reading& r : p.readings) ids += (ids.empty() ? "" : ", ") + std::to_string(r.pass);
    unpaired.push_back(p.shape + " K=" + std::to_string(p.chunks) + ": its readings are not one each of two passes (" + ids + ")");
  }
  if (!unpaired.empty()) {
    std::string why;
    for (const std::string& u : unpaired) why += (why.empty() ? "" : "; ") + u;
    v.pairing = "the sitting's passes are not one pair: " + why;
  }
  for (const PassPoint& p : points) {
    if (p.readings.size() < 2) continue;
    std::vector<PassDisagreement::Reading> rs = p.readings;
    std::stable_sort(rs.begin(), rs.end(), [](const auto& x, const auto& y) { return x.pass < y.pass; });
    std::uint64_t lo = UINT64_MAX, hi = 0;
    const PassDisagreement::Reading* slower = &rs[0];
    const PassDisagreement::Reading* entered = &rs[0];
    for (const PassDisagreement::Reading& r : rs) {
      lo = std::min(lo, r.median_ps), hi = std::max(hi, r.median_ps);
      if (r.median_ps > slower->median_ps) slower = &r;
      if (r.corrected_ps > entered->corrected_ps) entered = &r;
    }
    if (double(hi) <= double(lo) * (1 + kMaxBetweenPassSpread) || hi - lo <= v.preflight_spread_ns * 1'000) continue;
    PassDisagreement d;
    d.shape = p.shape, d.chunks = p.chunks, d.granularity = p.granularity;
    d.spread = double(hi) / double(lo) - 1;
    d.slower_pass = slower->pass;
    d.entered_pass = entered->pass;
    d.entered_ps = std::uint64_t(std::max<std::int64_t>(entered->corrected_ps, 0));
    d.readings = std::move(rs);
    v.disagreeing.push_back(std::move(d));
  }
  const std::uint64_t apart = v.disagreeing.size(), total = v.points;
  // (a) Too many: more than kMaxDisagreeingPercent of the points, in integers.
  if (apart * 100 > kMaxDisagreeingPercent * total)
    v.a = "(a) " + std::to_string(apart) + " of " + std::to_string(total) + " points' passes differ by more than " + spread +
          ", more than " + std::to_string(kMaxDisagreeingPercent) + "% of the points";
  // (b) Skewed to one pass: which of the two passes was slower, a two-sided sign test. Only over one pair of passes
  // (the pairing holds): over more, no even null exists.
  if (!v.pairing && passes.size() == 2) {
    const std::uint32_t front = *passes.begin(), back = *passes.rbegin();
    std::uint32_t first = 0;
    for (const PassDisagreement& d : v.disagreeing) first += d.slower_pass == front;
    const std::uint32_t rest = std::uint32_t(apart) - first;
    if (same_pass_skew_refuses(first, rest))
      v.b = "(b) " + std::to_string(std::max(first, rest)) + " of " + std::to_string(apart) +
            " disagreeing points slower in sweep pass " + std::to_string(first >= rest ? front : back) +
            ": a two-sided exact sign test gives p < 0.01";
  }
  // (c) Long: a disagreeing point whose larger median is kDisagreeingMedianCeilingPs or more.
  std::string longs;
  std::size_t count = 0;
  for (const PassDisagreement& d : v.disagreeing) {
    std::uint64_t hi = 0;
    for (const PassDisagreement::Reading& r : d.readings) hi = std::max(hi, r.median_ps);
    if (hi < kDisagreeingMedianCeilingPs) continue;
    ++count;
    longs += (longs.empty() ? "" : ", ") + d.shape + " K=" + std::to_string(d.chunks) + " (" + fmt("%.0f", double(hi) / 1000.0) + " ns)";
  }
  if (count)
    v.c = "(c) " + std::to_string(count) + " disagreeing point" + (count == 1 ? "" : "s") + " with a larger median of " +
          fmt("%g", double(kDisagreeingMedianCeilingPs) / 1e9) + " ms or more: " + longs;
  return v;
}

EnvelopeSolution envelope_lp(const std::vector<std::vector<std::int64_t>>& X, const std::vector<std::int64_t>& t,
                             std::size_t objective_rows, std::uint64_t bracket_ns) {
  EnvelopeSolution out;
  if (std::string why = exact_envelope(X, t, objective_rows, out.row, kLpPivotBudget, bracket_ns); !why.empty()) {
    out.status = EnvelopeSolution::Status::Failed;
    out.why = std::move(why);
    return out;
  }
  for (const LpInt& v : out.row.num) out.terms.push_back(ratio_to_double(v, out.row.den));
  return out;
}

SweepPoint measure_point(const gpu::Device& device, const std::function<RunExecution()>& execute_once,
                         std::uint64_t extent, std::uint32_t chunks, std::uint32_t pass, const PointShape& shape) {
  SweepPoint p;
  p.shape = shape.shape;
  p.growing = shape.growing;
  p.granularity = shape.granularity;
  p.extent = extent;
  p.chunks = chunks;
  p.chunk_units = shape.growing && chunks ? extent / chunks : 0;
  p.pass = pass;
  const gpu::DeviceFacts& facts = device.facts();
  const gpu::ValidationState v = device.validationState();
  p.device_class = device.deviceClass();
  const bool trace = facts.adapter.rfind("trace", 0) == 0;
  p.eligible = facts.timestamps && !v.on() && facts.executor == gpu::Executor::Hardware && !trace;
  p.device = std::string(gpu::className(device.deviceClass())) + " " + (trace ? "trace" : facts.executor == gpu::Executor::Hardware ? "hardware" : "not hardware") +
             ", validation " + (v.on() ? "on" : "off") + (facts.timestamps ? "" : ", no timestamps");
  p.executor = trace ? "trace"
               : facts.executor == gpu::Executor::Hardware   ? "hardware"
               : facts.executor == gpu::Executor::Translated ? "translated"
                                                             : "cpu";
  p.validated = v.on();
  p.timestamps = facts.timestamps;
  const std::string where = point_name(p);
  const auto refuse = [&](const std::string& why) {
    p.refusal = where + ": " + why;
    p.samples_ns.clear();
    p.empty_samples_ns.clear();
    p.median_ps.reset();
    p.empty_median_ps.reset();
    return p;
  };
  if (!shape.select) return refuse("no selector for its run");
  for (std::size_t e = 0; e < kTimingWarmups + kTimingRepeats; ++e) {
    const RunExecution x = execute_once();
    const std::string at = "execution " + std::to_string(e);
    if (!x.error.empty()) return refuse(at + " failed: " + x.error);
    const RunTime* run = nullptr;
    const RunTime* empty = nullptr;
    std::size_t matched = 0;
    for (const RunTimes& u : x.units) {
      if (!u.error.empty()) return refuse(at + ": " + u.error);
      if (u.granularity != shape.granularity)
        return refuse(at + ": runs read at " + granularity_name(u.granularity) + " granularity, the point's is " +
                      granularity_name(shape.granularity));
      const RunTime* own_empty = nullptr;
      const RunTime* own = nullptr;
      for (const RunTime& r : u.runs) {
        if (r.empty) {
          own_empty = &r;
        } else if (shape.select(r)) {
          ++matched;
          own = &r;
        }
      }
      if (own) run = own, empty = own_empty;
    }
    if (matched != 1) return refuse(at + ": " + std::to_string(matched) + " runs match its selector, not one");
    if (!empty) return refuse(at + ": its run's unit holds no empty bracket (instantiate with InstanceContext::empty_bracket)");
    if (run->chunks != chunks || run->units != extent)
      return refuse(at + ": its run holds " + std::to_string(run->chunks) + " dispatches over " + std::to_string(run->units) +
                    " units, not " + std::to_string(chunks) + " over " + std::to_string(extent));
    // A growing shape's chunks are one content K times: chunks cut by running totals (Count::prefix) needn't be alike.
    if (shape.growing && std::ranges::any_of(run->chunk_units, [&](std::uint64_t n) { return n != p.chunk_units; }))
      return refuse(at + ": its chunks are not " + std::to_string(p.chunk_units) + " units each, and a growing shape's are alike");
    if (!run->recorded)
      return refuse(at + ": a chunk whose recorded dispatch count is unknown (instantiate with InstanceContext::"
                         "count_dispatches and hand run_times the counts)");
    if (e < kTimingWarmups) continue;  // a warm-up is discarded whole: its figures are neither read nor compared
    // The point's figures are the first judged execution's; a later judged one that declares or records otherwise is
    // refused by name.
    const std::string first = "execution " + std::to_string(kTimingWarmups);
    if (e > kTimingWarmups && run->declared_dispatches != p.declared_dispatches)
      return refuse("its declared Cost::dispatches changes across the judged executions (" + std::to_string(p.declared_dispatches) +
                    " in " + first + ", " + std::to_string(run->declared_dispatches) + " in " + at + ")");
    if (e > kTimingWarmups && run->chunk_dispatches != p.chunk_dispatches)
      return refuse(at + ": its chunks' recorded dispatch counts differ from " + first + "'s");
    if (e == kTimingWarmups) {
      p.columns = run->columns;
      p.per_dispatch_columns = run->per_dispatch;
      p.chunk_dispatches = run->chunk_dispatches;
      p.declared_dispatches = run->declared_dispatches;
      p.chunk_columns = run->chunk_columns;
      p.brackets = run->brackets;
      p.estimate_ps = run->estimate_ps;
      p.calibrated = run->calibrated;
    }
    if (!run->measured_ns) return refuse(at + ": its run's bracket was not answered");
    if (!empty->measured_ns) return refuse(at + ": its unit's empty bracket was not answered");
    p.samples_ns.push_back(*run->measured_ns);
    p.empty_samples_ns.push_back(*empty->measured_ns);
  }
  p.median_ps = median_of_ns(p.samples_ns);
  p.empty_median_ps = median_of_ns(p.empty_samples_ns);
  return p;
}

// The envelope it returns is test support, never lowered: a Calibrated row written from it must add Cost::swept,
// Cost::swept_run and Cost::provisional, or lowering refuses it (plan.cpp, check_swept).
CostCalibration calibrate_cost(std::span<const SweepPoint> points, const CalibrationSpec& spec,
                               std::uint64_t preflight_spread_ns) {
  CostCalibration out;
  out.run_id = spec.run_id;
  out.preflight_spread_ns = std::min(spec.sitting ? spec.sitting->preflight_spread_ns : preflight_spread_ns, kAwakeBandNs);
  out.points = points.size();
  out.envelope.dispatches = spec.dispatches;  // checked below against the measured template's D
  const auto refuse = [&](const std::string& why) {
    out.refused = true;
    out.refusal = why;
    out.provenance = Cost::Provenance::Provisional;
    out.envelope.provenance = Cost::Provenance::Provisional;
    out.lines.push_back("calibrate " + spec.run_id + ": refused: " + why);
    return out;
  };
  if (points.empty()) return refuse("no points");
  if (spec.terms.empty()) return refuse("no term to fit");
  if (spec.dispatches == 0) return refuse("the spec declares 0 dispatches (Cost::dispatches is at least 1)");
  if (!(spec.headroom >= 0 && spec.headroom <= 10)) return refuse("a headroom of " + fmt("%g", spec.headroom) + ", not within 0 to 10");

  // ---- The input, checked before anything is fitted ----------------------------------------------------------
  for (const SweepPoint& p : points) {
    const std::string w = point_name(p);
    if (!p.refusal.empty()) return refuse("a point not measured: " + p.refusal);
    if (!p.eligible) return refuse(w + ": ineligible timings (" + p.device + "): only an unvalidated hardware device's are fitted");
    if (spec.device_class && p.device_class != spec.device_class)
      return refuse(w + ": measured on " + (p.device_class ? std::string(gpu::className(*p.device_class)) : "no class") + ", not " +
                    gpu::className(*spec.device_class));
    if (p.samples_ns.size() < kTimingRepeats || p.empty_samples_ns.size() < kTimingRepeats)
      return refuse(w + ": " + std::to_string(std::min(p.samples_ns.size(), p.empty_samples_ns.size())) + " samples, fewer than " +
                    std::to_string(kTimingRepeats));
    if (!p.median_ps || !p.empty_median_ps) return refuse(w + ": no median");
    if (*p.median_ps != median_of_ns(p.samples_ns))
      return refuse(w + ": a median of " + std::to_string(*p.median_ps) + " ps, its samples' is " +
                    std::to_string(median_of_ns(p.samples_ns)));
    if (*p.empty_median_ps != median_of_ns(p.empty_samples_ns))
      return refuse(w + ": an empty-bracket median of " + std::to_string(*p.empty_median_ps) + " ps, its samples' is " +
                    std::to_string(median_of_ns(p.empty_samples_ns)));
    if (p.columns.empty()) return refuse(w + ": no run-sum columns (its chunks do not share one Cost)");
    for (const std::string& t : spec.terms)
      if (!column(p, t)) return refuse(w + ": no column '" + t + "'");
    if (p.chunks == 0) return refuse(w + ": no chunks");
    if (p.chunk_dispatches.size() != p.chunks || std::find(p.chunk_dispatches.begin(), p.chunk_dispatches.end(), 0u) != p.chunk_dispatches.end())
      return refuse(w + ": a chunk whose recorded dispatch count is unknown (" + std::to_string(p.chunk_dispatches.size()) +
                    " counts for " + std::to_string(p.chunks) + " chunks)");
    if (p.chunk_columns.size() != p.chunks)
      return refuse(w + ": " + std::to_string(p.chunk_columns.size()) + " chunks' columns for " + std::to_string(p.chunks) + " chunks");
    for (const std::vector<std::uint64_t>& c : p.chunk_columns)
      if (c.size() != p.columns.size()) return refuse(w + ": a chunk's columns are not the run's");
    // D, the measured template's declared Cost::dispatches: one over the points, never 0, and at least every chunk's
    // recorded count (a Cost declaring fewer than its chunks record would total under the targets its fit covers).
    if (p.declared_dispatches == 0)
      return refuse(w + ": declares 0 dispatches (Cost::dispatches unknown or 0): D is the measured template's declaration");
    if (p.declared_dispatches != points[0].declared_dispatches)
      return refuse(w + ": points declare different Cost::dispatches (" + std::to_string(points[0].declared_dispatches) + " at " +
                    point_name(points[0]) + ", " + std::to_string(p.declared_dispatches) + " here)");
    for (std::uint32_t d : p.chunk_dispatches)
      if (d > p.declared_dispatches)
        return refuse(w + ": a chunk recorded " + std::to_string(d) + " dispatches, above the declared Cost::dispatches " +
                      std::to_string(p.declared_dispatches));
  }
  if (points[0].declared_dispatches != spec.dispatches)
    return refuse("the measured template declares " + std::to_string(points[0].declared_dispatches) + " dispatches, the spec " +
                  std::to_string(spec.dispatches));
  // Completeness: the same points (shape, K, granularity) in every pass over the sweep, each once.
  using Key = std::tuple<std::string, std::uint32_t, RunGranularity>;
  std::map<std::uint32_t, std::set<Key>> by_pass;
  for (const SweepPoint& p : points)
    if (!by_pass[p.pass].insert({p.shape, p.chunks, p.granularity}).second)
      return refuse(point_name(p) + ": the point twice in one pass over the sweep");
  for (const auto& [pass, keys] : by_pass) {
    out.passes.push_back(pass);
    if (keys != by_pass.begin()->second)
      return refuse("pass " + std::to_string(pass) + " over the sweep holds " + std::to_string(keys.size()) + " points, pass " +
                    std::to_string(by_pass.begin()->first) + " " + std::to_string(by_pass.begin()->second.size()) +
                    "; they differ (an incomplete sweep)");
  }

  if (out.passes.size() > 2) {
    std::string ids;
    for (std::uint32_t p : out.passes) ids += (ids.empty() ? "" : ", ") + std::to_string(p);
    return refuse(std::to_string(out.passes.size()) + " passes over the sweep (" + ids +
                  "): the between-pass rule compares exactly two");
  }

  std::vector<std::string> provisional;  // why it is not Calibrated, each named
  const std::size_t min_passes = std::max<std::size_t>(2, spec.min_passes);  // the floor holds whatever the spec asks
  if (out.passes.size() < min_passes)
    provisional.push_back(std::to_string(out.passes.size()) + " pass over the sweep, fewer than " + std::to_string(min_passes) +
                          ": a single-pass input is never Calibrated");

  // ---- B: min((i), the qualifying (ii)), floored at 0 -----------------------------------------------------------
  // (i) is the tiny shapes' own empty brackets: at each granularity, the growing shapes of the fewest units a chunk.
  // The empty bracket around nothing reads differently beside long work, so the sitting's pooled median is printed
  // only.
  std::vector<std::uint64_t> pooled;
  for (const SweepPoint& p : points) pooled.insert(pooled.end(), p.empty_samples_ns.begin(), p.empty_samples_ns.end());
  const double pooled_ns = double(median_of_ns(pooled)) / 1000.0;
  out.pooled_empty_median_ns = std::uint64_t(std::llround(pooled_ns));
  std::map<RunGranularity, std::uint64_t> least_units;
  for (const SweepPoint& p : points)
    if (p.growing) {
      auto [it, fresh] = least_units.try_emplace(p.granularity, p.chunk_units);
      if (!fresh) it->second = std::min(it->second, p.chunk_units);
    }
  std::vector<std::uint64_t> tiny_empty;
  std::set<std::string> tiny_shapes;
  for (const SweepPoint& p : points)
    if (p.growing && p.chunk_units == least_units[p.granularity]) {
      tiny_empty.insert(tiny_empty.end(), p.empty_samples_ns.begin(), p.empty_samples_ns.end());
      tiny_shapes.insert(p.shape);
    }
  if (tiny_empty.empty())
    return refuse("no growing shape (K equal chunks of fixed content): B has no tiny shape's empty bracket to read");
  const double empty_ns = double(median_of_ns(tiny_empty)) / 1000.0;
  out.empty_median_ns = std::uint64_t(std::llround(empty_ns));
  std::map<std::tuple<std::string, std::uint32_t, RunGranularity>, std::vector<std::pair<double, double>>> growing;
  for (const SweepPoint& p : points)
    if (p.growing) growing[{p.shape, p.pass, p.granularity}].push_back({double(p.chunks), double(*p.median_ps) / 1000.0});
  // An intercept qualifies for B only where its least-squares standard error is under a quarter of (i): a long
  // shape's intercept under a percent of noise spreads far wider than B, and is an ordinary point. None qualifying, B
  // is (i), said so.
  double b = empty_ns;
  bool any_qualified = false;
  out.bracket_source = "(i) the tiny shapes' empty-bracket median";
  for (const auto& [key, xy] : growing) {
    BracketReading r;
    r.shape = std::get<0>(key), r.pass = std::get<1>(key), r.granularity = std::get<2>(key);
    std::set<double> ks;
    for (const auto& [k, y] : xy) ks.insert(k);
    r.ks = ks.size();
    if (r.ks < 2 || xy.size() < 3) {
      r.why = xy.size() < 3 ? "fewer than 3 points, no standard error" : "one K, no intercept";
      out.intercepts.push_back(r);
      continue;
    }
    const double N = double(xy.size());
    double mx = 0, my = 0;
    for (const auto& [k, y] : xy) mx += k, my += y;
    mx /= N, my /= N;
    double sxx = 0, sxy = 0;
    for (const auto& [k, y] : xy) sxx += (k - mx) * (k - mx), sxy += (k - mx) * (y - my);
    const double slope = sxy / sxx;
    r.intercept_ns = my - slope * mx;
    double ssr = 0;
    for (const auto& [k, y] : xy) ssr += (y - r.intercept_ns - slope * k) * (y - r.intercept_ns - slope * k);
    r.se_ns = std::sqrt(ssr / (N - 2) * (1.0 / N + mx * mx / sxx));
    r.qualified = r.se_ns < empty_ns / 4;
    if (!r.qualified) r.why = "its standard error " + fmt("%.1f", r.se_ns) + " ns is not under a quarter of the tiny empty median";
    out.intercepts.push_back(r);
    if (!r.qualified) continue;
    any_qualified = true;
    if (r.intercept_ns < b) {
      b = r.intercept_ns;
      out.bracket_source = "(ii) the intercept of " + r.shape + " (sweep pass " + std::to_string(r.pass) + ")";
    }
  }
  if (!any_qualified) out.bracket_source += ", no intercept qualifying";
  if (b < 0) b = 0, out.bracket_source += ", floored at 0";
  out.bracket_ns = std::uint64_t(std::floor(b + 1e-6));  // down to a whole ns (B errs small), past rounding noise
  out.bracket_overcharge_ns = out.empty_median_ns.value_or(0) > out.bracket_ns ? *out.empty_median_ns - out.bracket_ns : 0;
  std::string tiny;
  for (const std::string& t : tiny_shapes) tiny += (tiny.empty() ? "" : ", ") + t;
  out.lines.push_back("calibrate " + spec.run_id + ": B = " + std::to_string(out.bracket_ns) + " ns, " + out.bracket_source +
                      "; (i) the tiny shapes' empty-bracket median " + fmt("%.0f", empty_ns) + " ns over " +
                      std::to_string(tiny_empty.size()) + " samples (" + tiny + "); the sitting's pooled empty median " +
                      fmt("%.0f", pooled_ns) + " ns over " + std::to_string(pooled.size()) + " samples (printed only); " +
                      "over-charge a bracket (tiny empty median - B) " + std::to_string(out.bracket_overcharge_ns) + " ns");
  for (const BracketReading& r : out.intercepts)
    out.lines.push_back("calibrate " + spec.run_id + ": (ii) " + r.shape + " (" + granularity_name(r.granularity) + ", sweep pass " +
                        std::to_string(r.pass) + ", " + std::to_string(r.ks) + " K): " +
                        (r.ks < 2 || r.se_ns < 0 ? r.why
                                                 : fmt("%.1f ns", r.intercept_ns) + ", standard error " + fmt("%.1f ns", r.se_ns) +
                                                       (r.qualified ? ", qualifies" : ", does not qualify")));
  // Each run's target subtracts what the judge subtracts (judge_runs): min(its own empty-bracket median, B) a bracket,
  // the corrected median clamped at 0 (a run under the subtraction is a zero-work target).
  const auto exact_target = [&](const SweepPoint& p) {
    const __int128 subtracted = std::min<__int128>(__int128(*p.empty_median_ps), __int128(out.bracket_ns) * 1000);
    return __int128(*p.median_ps) - subtracted * __int128(p.brackets);
  };

  // ---- Between passes: one row a point, at its larger pass; the disagreeing points listed; the sitting bounded ------
  // A pass slower for a reason the sitting did not see is still work the row must cover, so each point enters once, at
  // the larger of its passes' corrected medians (its target), in the run rows and the single check alike. Only the same
  // work is one point: a point whose chunks recorded other dispatch counts in another pass is another run there, its
  // own row. The points whose passes' medians exceed both disagreement thresholds are listed by name; the whole
  // sitting is refused, each rule named, where they are too many (a), skewed to one pass (b), or long (c): a device
  // not yet warm, or a sitting disturbed, is not measurement. The refusal comes after B's readings and the list.
  const std::span<const SweepPoint> measured = points;  // every pass's points: the single check's forms read them
  std::vector<std::size_t> original;  // the measured point behind each row, for checking its lowered charge
  std::vector<SweepPoint> rows;                         // one a point, at its larger pass, in the order first met
  std::vector<std::vector<std::uint32_t>> row_passes;   // per row, the passes it pairs (the single check reads each)
  std::vector<PassPoint> sitting;                       // the same points, as judge_sitting reads them
  {
    std::map<std::pair<Key, std::vector<std::uint32_t>>, std::size_t> group_of;
    std::vector<std::vector<const SweepPoint*>> groups;
    for (const SweepPoint& p : points) {
      const auto [it, fresh] = group_of.try_emplace({{p.shape, p.chunks, p.granularity}, p.chunk_dispatches}, groups.size());
      if (fresh) groups.emplace_back();
      groups[it->second].push_back(&p);
    }
    for (std::vector<const SweepPoint*>& ps : groups) {
      std::stable_sort(ps.begin(), ps.end(), [](const SweepPoint* a, const SweepPoint* b) { return a->pass < b->pass; });
      // One point only where its passes measured the same work: matching shape, K, granularity and recorded counts does
      // not prove the columns and the charging the row is priced through.
      for (const SweepPoint* p : ps) {
        const SweepPoint& f = *ps[0];
        const char* differs = p->columns != f.columns                             ? "their run columns"
                              : p->chunk_columns != f.chunk_columns               ? "their chunks' columns"
                              : p->per_dispatch_columns != f.per_dispatch_columns ? "which columns are charged a dispatch"
                              : p->declared_dispatches != f.declared_dispatches   ? "their declared Cost::dispatches"
                              : p->brackets != f.brackets                         ? "their brackets"
                              : p->extent != f.extent                             ? "their extent"
                                                                                  : nullptr;
        if (differs)
          return refuse("a point's passes measured different work: " + f.shape + " K=" + std::to_string(f.chunks) + " (" +
                        granularity_name(f.granularity) + "), sweep passes " + std::to_string(f.pass) + " and " +
                        std::to_string(p->pass) + " differ in " + differs);
      }
      // The largest corrected median (the first pass where several are), as judge_sitting names it.
      const SweepPoint* entered = ps[0];
      for (const SweepPoint* p : ps)
        if (exact_target(*p) > exact_target(*entered)) entered = p;
      original.push_back(std::size_t(entered - measured.data()));
      rows.push_back(*entered);
      row_passes.emplace_back();
      for (const SweepPoint* p : ps) row_passes.back().push_back(p->pass);
      PassPoint pp;
      pp.shape = entered->shape, pp.chunks = entered->chunks, pp.granularity = entered->granularity;
      for (const SweepPoint* p : ps)
        pp.readings.push_back({p->pass, *p->median_ps, std::int64_t(std::clamp<__int128>(exact_target(*p), INT64_MIN, INT64_MAX))});
      sitting.push_back(std::move(pp));
    }
  }
  // One path: the sitting's verdict gives the pairing, (a) and (b); the fit's own judgment gives its disagreeing points
  // and (c), which is per point. Only where no verdict is passed in (CalibrationSpec::sitting unset) are the fit's own
  // points the whole sitting, and its own judgment the sitting's (the filter: one artifact is one sitting).
  const SittingVerdict own = judge_sitting(sitting, out.preflight_spread_ns);
  const SittingVerdict& whole = spec.sitting ? *spec.sitting : own;
  out.disagreeing = own.disagreeing;
  SittingVerdict bounds;
  bounds.points = whole.points;
  bounds.pairing = whole.pairing, bounds.a = whole.a, bounds.b = whole.b, bounds.c = own.c;
  const bool enters = !bounds.refused();
  const std::string enter = enters ? "entered" : "would enter";
  const std::string spread_pct = fmt("%.0f%%", kMaxBetweenPassSpread * 100);
  const std::string band = std::to_string(own.preflight_spread_ns) + " ns";
  if (out.disagreeing.empty())
    out.lines.push_back("calibrate " + spec.run_id + ": every point's passes within " + spread_pct +
                        (own.preflight_spread_ns ? " or " + band : "") + ": each of " +
                        std::to_string(rows.size()) + " points " + (enters ? "entered" : "would enter") +
                        " the fit once, at its larger pass");
  else
    out.lines.push_back("calibrate " + spec.run_id + ": " + std::to_string(out.disagreeing.size()) + " of " +
                        std::to_string(rows.size()) + " points' passes differ by more than " + spread_pct +
                        (own.preflight_spread_ns ? " and " + band : "") + "; each point " +
                        enter + " the fit once, at its larger pass");
  out.lines.push_back("calibrate " + spec.run_id + ": (a) and (b) judged over the sitting's " + std::to_string(whole.points) +
                      " points" + (spec.sitting ? " (its pooled verdict, passed in)" : " (this fit's own: one artifact, one sitting)") +
                      "; (c) over this fit's " + std::to_string(rows.size()));
  for (const PassDisagreement& d : out.disagreeing) {
    std::string readings;
    for (const PassDisagreement::Reading& r : d.readings)
      readings += (readings.empty() ? "" : ", ") + std::string("sweep pass ") + std::to_string(r.pass) + " median " +
                  fmt("%.0f", double(r.median_ps) / 1000.0) + " ns (corrected " + fmt("%.0f", double(r.corrected_ps) / 1000.0) +
                  " ns)";
    out.lines.push_back("calibrate " + spec.run_id + ": passes disagree at " + d.shape + " K=" + std::to_string(d.chunks) + " (" +
                        granularity_name(d.granularity) + "): " + readings + "; " + fmt("%.1f%%", d.spread * 100) +
                        " apart, slower in sweep pass " + std::to_string(d.slower_pass) + "; " + enter + " the fit at sweep pass " +
                        std::to_string(d.entered_pass) + "'s " + fmt("%.0f", double(d.entered_ps) / 1000.0) + " ns");
  }
  if (!enters)
    return refuse("the sitting's passes disagree past its bounds (a device not yet warm, or a sitting disturbed): " +
                  bounds.refusal());
  points = rows;  // from here the fit reads one row a point

  // ---- The columns: fitted only where each varies independently of the others -----------------------------------
  // Every column and target is an integer the exact program admits (exact_lp.h), refused by name beyond it.
  const std::size_t n = spec.terms.size(), m = points.size();
  if (n > kLpMaxTerms) return refuse(std::to_string(n) + " terms, above the " + std::to_string(kLpMaxTerms) + " the exact program admits");
  if (m > kLpMaxRows) return refuse(std::to_string(m) + " points, above the " + std::to_string(kLpMaxRows) + " the exact program admits");
  std::vector<std::vector<std::int64_t>> X(m, std::vector<std::int64_t>(n));
  std::vector<std::int64_t> target(m);
  for (std::size_t j = 0; j < m; ++j) {
    for (std::size_t i = 0; i < n; ++i) {
      const std::uint64_t v = *column(points[j], spec.terms[i]);
      if (v > std::uint64_t(kLpMaxValue))
        return refuse(point_name(points[j]) + ": its column '" + spec.terms[i] + "' is " + std::to_string(v) +
                      ", above the 2^53 the exact program admits");
      X[j][i] = std::int64_t(v);
    }
    const __int128 t = std::max<__int128>(exact_target(points[j]), 0);
    if (t > kLpMaxValue)
      return refuse(point_name(points[j]) + ": its target of " + std::to_string(std::uint64_t(std::min<__int128>(t, UINT64_MAX))) +
                    " ps is above the 2^53 the exact program admits");
    target[j] = std::int64_t(t);
  }
  out.fit.resize(n);
  std::vector<std::size_t> fitted;
  for (std::size_t i = 0; i < n; ++i) {
    TermFit& f = out.fit[i];
    f.name = spec.terms[i];
    std::int64_t hi = 0, lo = X[0][i];
    bool any_chunk = false;
    for (std::size_t j = 0; j < m; ++j) {
      hi = std::max(hi, X[j][i]), lo = std::min(lo, X[j][i]);
      // Per chunk, its own column (a per-dispatch one times the chunk's recorded count): a mixed run's extremes.
      const SweepPoint& p = points[j];
      std::size_t k = 0;
      while (k < p.columns.size() && p.columns[k].first != f.name) ++k;
      const bool per_dispatch =
          std::find(p.per_dispatch_columns.begin(), p.per_dispatch_columns.end(), f.name) != p.per_dispatch_columns.end();
      for (std::size_t c = 0; c < p.chunk_columns.size(); ++c) {
        const double v = double(p.chunk_columns[c][k]) * (per_dispatch ? double(p.chunk_dispatches[c]) : 1.0);
        f.chunk_min = any_chunk ? std::min(f.chunk_min, v) : v;
        f.chunk_max = any_chunk ? std::max(f.chunk_max, v) : v;
        any_chunk = true;
      }
    }
    f.run_min = std::uint64_t(lo), f.run_max = std::uint64_t(hi);
    if (hi == lo) {
      f.note = "its column is constant over the sweep, indistinguishable from the bracket constant";
      continue;
    }
    std::vector<std::size_t> with = fitted;
    with.push_back(i);
    std::string why;
    const std::size_t rank = exact_rank(X, with, why);
    if (!why.empty()) return refuse("the columns' exact rank: " + why);
    if (rank < with.size()) {
      std::string others;
      for (std::size_t k : fitted) others += (others.empty() ? "" : ", ") + spec.terms[k];
      f.note = "its column is collinear with " + others + " over the sweep";
      continue;
    }
    f.fitted = true;
    fitted.push_back(i);
  }
  for (const TermFit& f : out.fit)
    if (!f.fitted) provisional.push_back("term '" + f.name + "' unfitted: " + f.note);
  if (fitted.empty()) return refuse("no term's column varies over the sweep");

  // ---- The single rows: which form proves `single` in each pass ----------------------------------------------
  // A K = 1 run recording one dispatch brackets that dispatch: its single row is its run row. Where a pass holds no
  // such run, each K = 1 run recording several brackets them whole, and a bracket bounds each dispatch inside it, so
  // the row's single figure must cover that run's target (the whole-chunk bound). In a pass that has one-dispatch
  // runs, its multi-dispatch K = 1 points are ordinary run points and nothing more.
  std::vector<std::size_t> singles;  // points whose single row the final row must cover
  {
    std::map<std::uint32_t, std::string> proved_at;
    for (std::uint32_t pass : out.passes) out.single_forms[pass] = SingleForm::None;
    // The forms are read per pass over every pass's points. A row is a single row where any of the passes it pairs
    // makes it one (a pass with no one-dispatch run holds its multi-dispatch K = 1 run to the whole-chunk bound),
    // held at its larger target: the bound one pass proves binds the point, whichever pass measured it larger.
    for (const SweepPoint& p : measured)
      if (p.chunks == 1 && p.chunk_dispatches == std::vector<std::uint32_t>{1} && out.single_forms[p.pass] != SingleForm::OneDispatchRun)
        out.single_forms[p.pass] = SingleForm::OneDispatchRun, proved_at[p.pass] = point_name(p);
    for (const SweepPoint& p : measured)
      if (p.chunks == 1 && p.chunk_dispatches.size() == 1 && p.chunk_dispatches[0] != 1 &&
          out.single_forms[p.pass] == SingleForm::None)
        out.single_forms[p.pass] = SingleForm::WholeChunkBound, proved_at[p.pass] = point_name(p);
    for (std::size_t j = 0; j < m; ++j) {
      const SweepPoint& p = points[j];
      if (p.chunks != 1 || p.chunk_dispatches.size() != 1) continue;
      bool single = p.chunk_dispatches[0] == 1;
      for (std::uint32_t pass : row_passes[j]) single = single || out.single_forms[pass] != SingleForm::OneDispatchRun;
      if (single) singles.push_back(j);
    }
    for (const auto& [pass, form] : out.single_forms)
      out.lines.push_back("calibrate " + spec.run_id + ": single " +
                          (form == SingleForm::None
                               ? "not proved in sweep pass " + std::to_string(pass) + ": no K=1 run"
                               : "proved in sweep pass " + std::to_string(pass) + " by " +
                                     (form == SingleForm::OneDispatchRun ? "a one-dispatch run" : "the whole-chunk bound") +
                                     " at " + proved_at[pass]));
  }
  const auto per_dispatch = [&](const std::string& t) {
    for (const SweepPoint& p : points)
      if (std::find(p.per_dispatch_columns.begin(), p.per_dispatch_columns.end(), t) != p.per_dispatch_columns.end()) return true;
    return t == "fixed";
  };
  // Per point, the row's single-figure columns: its first chunk's at one dispatch, per spec term (PassCut::single's).
  const auto single_row = [&](const SweepPoint& p) {
    std::vector<std::uint64_t> row(n, 0);
    for (std::size_t i = 0; i < n; ++i)
      for (std::size_t k = 0; k < p.columns.size(); ++k)
        if (p.columns[k].first == spec.terms[i]) row[i] = p.chunk_columns[0][k];
    return row;
  };
  std::vector<std::vector<std::uint64_t>> run_rows(m, std::vector<std::uint64_t>(n));
  for (std::size_t j = 0; j < m; ++j)
    for (std::size_t i = 0; i < n; ++i) run_rows[j][i] = *column(points[j], spec.terms[i]);

  // ---- Stage 1: the envelope over the run points alone ----------------------------------------------------------
  std::vector<std::vector<std::int64_t>> Xf(m, std::vector<std::int64_t>(fitted.size()));
  for (std::size_t j = 0; j < m; ++j)
    for (std::size_t k = 0; k < fitted.size(); ++k) Xf[j][k] = X[j][fitted[k]];
  const EnvelopeSolution c = envelope_lp(Xf, target, m, out.bracket_ns);
  if (!c) return refuse("the envelope's linear program failed: " + c.why);
  // From here to the rounding every term is an exact ratio num / den (den > 0) at WideInt's width. Its derivation:
  // the 96-bit weighted objective changes the basis, not its minors' bounds: both the slack reduced costs P_i and
  // determinant D omit g (exact_lp.h). P_i <= 2^437 and D <= 2^436; a single row's entries and its target are
  // at most 2^53 (checked), so its estimate and per-dispatch part over D are at most 8 x 2^53 x 2^437 = 2^493 and T D
  // 2^489; a short row has b = pd <= all < T D, a = T D - (all - pd) <= T D (two factors compared: 2^978); P_i a / (D b)
  // at most 2^926 / 2^925; the fixed term's least raise sh / (D col), at most 2^489 / 2^489 (two compared: 2^978), assigned
  // whole (the fixed term is 0 where it applies); a change found by cross-multiplying a term before (stage 1's,
  // 2^437 / 2^436) and after (2^926 / 2^925), either product at most 2^1362; times the headroom's (10^6 + h) / 10^6 (h
  // at most 10^7: < 2^24), at most 2^950 / 2^945, and the conversion to fs (x 1000), at most 2^960. All
  // under WideInt's 2^1536.
  struct Ratio {
    WideInt num{0}, den{1};
  };
  const auto value = [](const Ratio& r) { return ratio_to_double(r.num, r.den); };
  std::vector<Ratio> term(n);
  std::vector<WideInt> P(n, WideInt(0));  // stage 1's numerators over the common denominator D
  const WideInt D = WideInt::from(c.row.den);
  for (std::size_t k = 0; k < fitted.size(); ++k) {
    P[fitted[k]] = WideInt::from(c.row.num[k]);
    term[fitted[k]] = {P[fitted[k]], D};
  }
  for (std::size_t i = 0; i < n; ++i) out.fit[i].fitted_ps = value(term[i]);

  // ---- Stage 2: the single rows raise the per-dispatch terms, never lowering any ------------------------------------
  // The per-dispatch terms (fixed and each per-dispatch count) are raised together by the least common factor that
  // covers every single row the stage-1 row leaves short: a chunk's further dispatches each pay them again, which a
  // single figure counts once. A short row whose per-dispatch part is 0 raises the fixed term alone, by the least
  // amount. Each raise is recorded. Exact: a row is short only where its estimate is under its target.
  std::vector<bool> negligible(n, false);  // a positive term under one femtosecond after the headroom
  try {
    Ratio factor{WideInt(1), WideInt(1)};
    std::vector<std::pair<std::size_t, WideInt>> flat;  // (point, its shortfall x D) where the per-dispatch part is 0
    for (std::size_t j : singles) {
      const std::vector<std::uint64_t> row = single_row(points[j]);
      WideInt all(0), pd(0);
      for (std::size_t i = 0; i < n; ++i) {
        if (row[i] > std::uint64_t(kLpMaxValue))
          return refuse(point_name(points[j]) + ": its single row's column '" + spec.terms[i] + "' is " + std::to_string(row[i]) +
                        ", above the 2^53 the exact program admits");
        const WideInt v = WideInt(row[i]) * P[i];
        all += v;
        if (per_dispatch(spec.terms[i])) pd += v;
      }
      const WideInt td = WideInt(target[j]) * D;
      if (all >= td) continue;
      if (pd.sign() > 0) {
        const WideInt a = td - (all - pd);
        if (a * factor.den > factor.num * pd) factor = {a, pd};
      } else {
        flat.push_back({j, td - all});
      }
    }
    const std::vector<Ratio> before = term;
    if (factor.num > factor.den)
      for (std::size_t i = 0; i < n; ++i)
        if (per_dispatch(spec.terms[i])) term[i] = {term[i].num * factor.num, term[i].den * factor.den};
    if (!flat.empty()) {
      std::size_t fixed = n;
      for (std::size_t i = 0; i < n; ++i)
        if (spec.terms[i] == "fixed" && out.fit[i].fitted) fixed = i;
      if (fixed == n) return refuse("a single row is short and holds no per-dispatch figure, with no fitted fixed term to raise");
      Ratio add;
      for (const auto& [j, short_d] : flat) {
        const std::uint64_t col = single_row(points[j])[fixed];
        if (col == 0) return refuse(point_name(points[j]) + ": its single row is short and charges no fixed term");
        const Ratio r{short_d, D * WideInt(col)};
        if (r.num * add.den > add.num * r.den) add = r;
      }
      // Such a row's per-dispatch part is 0 while it charges the fixed term (col > 0), so the fixed term is 0 here
      // (every term is non-negative); its least raise is then its whole figure, assigned (no sum widens the ratio).
      if (!term[fixed].num.is_zero()) return refuse("a solver defect: the fixed term is positive where a short row's per-dispatch part is 0");
      term[fixed] = add;
    }
    for (std::size_t i = 0; i < n; ++i)
      if (term[i].num * before[i].den != before[i].num * term[i].den) {
        out.fit[i].raised_from_ps = value(before[i]);
        out.fit[i].fitted_ps = value(term[i]);
        out.lines.push_back("calibrate " + spec.run_id + ": term " + spec.terms[i] + " raised by the single check from " +
                            fmt("%.6g", value(before[i])) + " to " + fmt("%.6g", value(term[i])) + " ps");
      }

    // ---- The final row: +headroom, rounded up, checked exactly ------------------------------------------------
    // Each term times (10^6 + h) / 10^6, h the headroom in millionths, in fs, rounded up once.
    const WideInt hnum(std::int64_t(1'000'000) + std::llround(spec.headroom * 1e6)), hden(std::int64_t(1'000'000));
    for (std::size_t i : fitted) {
      TermFit& f = out.fit[i];
      const WideInt num_fs = term[i].num * hnum * WideInt(1000), den = term[i].den * hden;
      const WideInt e = WideInt::ceil_div(num_fs, den);
      if (e > WideInt(std::uint64_t(UINT64_MAX)))
        return refuse("term '" + f.name + "' comes to " + e.to_string() + " fs after the headroom, above 2^64");
      f.envelope_fs = e.limb(0);
      negligible[i] = num_fs.sign() > 0 && num_fs < den;
    }
  } catch (const exact::Overflow& e) {
    return refuse(std::string("the single check or the rounding: an overflow of the exact width (") + e.what() + ")");
  } catch (const exact::Inexact& e) {
    return refuse(std::string("the single check or the rounding: an inexact division (") + e.what() + ")");
  }
  // Exact: the final row (integer fs) times the integer columns, in unsigned __int128 with overflow-checked products and
  // sums (saturating: an overflow covers any target), against the integer target (ps x 1000), before any chunk rounding.
  using u128 = unsigned __int128;
  const auto estimate = [&](const std::vector<std::uint64_t>& row) {
    u128 sum = 0;
    for (std::size_t i = 0; i < n; ++i) {
      u128 v;
      if (__builtin_mul_overflow(u128(out.fit[i].envelope_fs), u128(row[i]), &v) || __builtin_add_overflow(sum, v, &sum))
        return ~u128(0);
    }
    return sum;
  };
  const auto covers = [&](const std::vector<std::uint64_t>& row, const SweepPoint& p) {
    const __int128 t = exact_target(p);
    return t <= 0 || estimate(row) >= u128(t) * 1000;
  };
  const auto covers_all = [&] {
    for (std::size_t j = 0; j < m; ++j)
      if (!covers(run_rows[j], points[j])) return false;
    for (std::size_t j : singles)
      if (!covers(single_row(points[j]), points[j])) return false;
    return true;
  };
  // A positive term under one femtosecond is dropped only where every target stays covered.
  for (std::size_t i : fitted) {
    TermFit& f = out.fit[i];
    if (negligible[i]) {
      const std::uint64_t kept = f.envelope_fs;
      f.envelope_fs = 0;
      if (!covers_all()) f.envelope_fs = kept;
    }
  }
  // The rounding factor, from the final row (a dropped term's is 0: the row carries 0 fs).
  for (std::size_t i : fitted)
    if (out.fit[i].fitted_ps > 0)
      out.fit[i].rounding = double(out.fit[i].envelope_fs) / (out.fit[i].fitted_ps * 1000 * (1 + spec.headroom));
  for (std::size_t j = 0; j < m; ++j)
    if (!covers(run_rows[j], points[j]))
      return refuse(point_name(points[j]) + ": the final row estimates " + fmt("%.0f", double(estimate(run_rows[j]))) +
                    " fs under the target " + fmt("%.0f", double(exact_target(points[j]))) + " ps (exact)");
  for (std::size_t j : singles)
    if (!covers(single_row(points[j]), points[j]))
      return refuse(point_name(points[j]) + ": the final row's single figure " + fmt("%.0f", double(estimate(single_row(points[j])))) +
                    " fs is under the target " + fmt("%.0f", double(exact_target(points[j]))) + " ps (exact)");
  {
    long double charged = 0, targets = 0;
    for (std::size_t j = 0; j < m; ++j) {
      charged += (long double)estimate(run_rows[j]) / 1000;
      targets += (long double)std::max<__int128>(exact_target(points[j]), 0);
    }
    out.slack = targets > 0 ? double(charged / targets) : 0.0;
    out.lines.push_back("calibrate " + spec.run_id + ": slack " + fmt("%.4f", out.slack) +
                        " (the final row's unrounded fs sum over the summed targets)" + (out.slack > 1.5 ? ": loose" : ""));
  }
  // The swept range of each term's column over the fitted points, at one dispatch (PassCut::single's columns): a
  // per-dispatch column as charged a dispatch, a volume column a chunk. The row claims nothing outside it.
  for (std::size_t i = 0; i < n; ++i) {
    SweptRange s;
    s.name = spec.terms[i];
    s.per_dispatch = per_dispatch(s.name);
    s.min = UINT64_MAX;
    for (const SweepPoint& p : points) {
      std::size_t at = 0;
      while (at < p.columns.size() && p.columns[at].first != s.name) ++at;
      for (const std::vector<std::uint64_t>& c : p.chunk_columns)
        if (at < c.size()) s.min = std::min(s.min, c[at]), s.max = std::max(s.max, c[at]);
    }
    if (s.min == UINT64_MAX) s.min = 0;
    out.lines.push_back("calibrate " + spec.run_id + ": swept range " + s.name + ": " + std::to_string(s.min) + " to " +
                        std::to_string(s.max) + (s.per_dispatch ? " a dispatch" : " a chunk"));
    out.swept.push_back(std::move(s));
  }
  // Tight points: the fitted row (before the headroom) within kTightWithin of the target.
  for (std::size_t j = 0; j < m; ++j) {
    long double e = 0;
    for (std::size_t i = 0; i < n; ++i) e += (long double)out.fit[i].fitted_ps * (long double)X[j][i];
    if (e <= (long double)target[j] * (1 + kTightWithin)) {
      out.tight.push_back(point_name(points[j]));
      out.charges.push_back({original[j], std::uint64_t(target[j]), e, estimate(run_rows[j]),
                             std::llround(spec.headroom * 1e6) / 1e6L});
      out.lines.push_back("calibrate " + spec.run_id + ": tight " + point_name(points[j]) + ": target " +
                          fmt("%.0f", target[j] / 1000.0) + " ns, fitted row " + fmt("%.0f", double(e) / 1000.0) + " ns");
    }
  }
  for (std::size_t i : fitted) {
    TermFit& f = out.fit[i];
    f.calibrated = f.envelope_fs > 0;
    if (!f.calibrated) {
      f.note = "zero-priced at the envelope: the sweep does not show it";
      provisional.push_back("term '" + f.name + "' " + f.note);
    }
  }
  {
    std::string missing;
    for (const auto& [pass, form] : out.single_forms)
      if (form == SingleForm::None) missing += (missing.empty() ? "" : ", ") + std::to_string(pass);
    if (!missing.empty())
      for (TermFit& f : out.fit)
        if (per_dispatch(f.name) && f.calibrated) {
          f.calibrated = false;
          f.note = "a per-dispatch term with neither form of the single check (a K=1 one-dispatch run, or a K=1 whole-chunk "
                   "bound) in sweep pass " + missing;
          provisional.push_back("term '" + f.name + "' " + f.note);
        }
  }

  // ---- The result ----------------------------------------------------------------------------------------------
  for (const TermFit& f : out.fit) {
    if (f.calibrated) out.varied.push_back(f.name);
    if (f.name == "fixed") out.envelope.fixed = Cost::Fs::fs(f.envelope_fs);
    else if (f.name == "unit") out.envelope.unit = Cost::Fs::fs(f.envelope_fs);
    else if (f.envelope_fs) out.envelope.counts.push_back({f.name, Cost::Fs::fs(f.envelope_fs)});
  }
  for (const std::string& why : provisional) out.refusal += (out.refusal.empty() ? "" : "; ") + why;
  out.provenance = provisional.empty() ? Cost::Provenance::Calibrated : Cost::Provenance::Provisional;
  out.envelope.provenance = out.provenance;
  for (std::size_t j = 0; j < m; ++j) {
    const SweepPoint& p = points[j];
    const auto e = estimate(run_rows[j]);
    std::string cols;
    for (const auto& [name, v] : p.columns) cols += " " + name + "=" + std::to_string(v);
    out.lines.push_back("calibrate " + spec.run_id + ": point " + point_name(p) + (p.growing ? " growing" : "") + ":" + cols +
                        " median " + fmt("%.0f", double(*p.median_ps) / 1000.0) + " ns, empty " +
                        fmt("%.0f", double(*p.empty_median_ps) / 1000.0) + " ns, target " + fmt("%.0f", target[j] / 1000.0) +
                        " ns, envelope " + fmt("%.0f", double(e) / 1e6) + " ns");
  }
  for (const TermFit& f : out.fit)
    out.lines.push_back("calibrate " + spec.run_id + ": term " + f.name + ": " +
                        (f.fitted ? fmt("%.6g ps", f.fitted_ps) + " fitted, " + std::to_string(f.envelope_fs) + " fs with " +
                                        fmt("%.0f%%", spec.headroom * 100) + " headroom"
                                  : std::string("unfitted")) +
                        ", over " + std::to_string(f.run_min) + " to " + std::to_string(f.run_max) + " a run, " +
                        fmt("%.6g", f.chunk_min) + " to " + fmt("%.6g", f.chunk_max) + " a chunk" +
                        (f.rounding ? fmt(", rounding x%.4f", *f.rounding) : std::string()) +
                        (f.note.empty() ? "" : " (" + f.note + ")"));
  // The rounding finding: a term the whole-femtosecond ceiling raises by more than kRoundingFindingAbove past its fit
  // times the headroom, by name. Printed, not refused: the coordinator sees it before the row is offered.
  for (const TermFit& f : out.fit)
    if (f.rounding && *f.rounding > 1 + kRoundingFindingAbove)
      out.lines.push_back("calibrate " + spec.run_id + ": finding: term " + f.name + " rounded up by " +
                          fmt("%.2f%%", (*f.rounding - 1) * 100) + " to a whole femtosecond (" +
                          std::to_string(f.envelope_fs) + " fs over " + fmt("%.6g", f.fitted_ps * 1000 * (1 + spec.headroom)) +
                          " fs, its fit with the headroom), above " + fmt("%.0f%%", kRoundingFindingAbove * 100) +
                          "; printed, not refused");
  std::string passes;
  for (std::uint32_t p : out.passes) passes += (passes.empty() ? "" : " and ") + std::to_string(p);
  std::string varied;
  for (const std::string& v : out.varied) varied += (varied.empty() ? "" : ", ") + v;
  out.lines.push_back("calibrate " + spec.run_id + ": " +
                      (out.provenance == Cost::Provenance::Calibrated ? "Calibrated" : "Provisional (" + out.refusal + ")") +
                      ": the Cost's comment: fitted on the stamp-free form from run " + spec.run_id + ", passes " + passes +
                      " over the sweep, " + std::to_string(m) + " points (one row each, at its larger pass); terms " + varied + " over the ranges above; B " +
                      std::to_string(out.bracket_ns) + " ns; " + fmt("%.0f%%", spec.headroom * 100) + " headroom");
  std::string ranges;
  for (const SweptRange& s : out.swept)
    ranges += (ranges.empty() ? "" : ", ") + s.name + " " + std::to_string(s.min) + " to " + std::to_string(s.max) +
              (s.per_dispatch ? " a dispatch" : " a chunk");
  out.lines.push_back("calibrate " + spec.run_id + ": " +
                      (out.provenance == Cost::Provenance::Calibrated ? "Calibrated" : "Provisional") +
                      " inside the swept ranges (" + ranges + ") and claiming nothing outside them");
  return out;
}

PlanRecovery plan_recovery(std::span<const SweepPoint> plan, const CalibrationSpec& spec, const SyntheticSitting& sitting,
                           double factor) {
  PlanRecovery out;
  std::vector<SweepPoint> points(plan.begin(), plan.end());
  std::mt19937 rng(sitting.seed);
  std::uniform_real_distribution<double> noise(-sitting.point_noise, sitting.point_noise);
  for (SweepPoint& p : points) {
    long double ps = 0;
    for (const std::string& t : spec.terms) {
      const auto truth = sitting.truth_ps.find(t);
      const std::uint64_t* col = column(p, t);
      if (truth != sitting.truth_ps.end() && col) ps += (long double)truth->second * (long double)*col;
    }
    const double scale = (p.pass < sitting.pass_scale.size() ? sitting.pass_scale[p.pass] : 1.0) *
                         (sitting.point_noise > 0 ? 1.0 + noise(rng) : 1.0);
    const std::int64_t ns = std::llround(double(ps) * scale / 1000.0 + double(sitting.bracket_ns) * double(p.brackets));
    p.samples_ns.assign(kTimingRepeats, std::uint64_t(std::max<std::int64_t>(ns, 0)));
    p.median_ps = median_of_ns(p.samples_ns);
    p.empty_samples_ns.assign(kTimingRepeats,
                              std::uint64_t(std::max<std::int64_t>(std::int64_t(sitting.bracket_ns) + sitting.empty_offset_ns, 0)));
    p.empty_median_ps = median_of_ns(p.empty_samples_ns);
  }
  out.fit = calibrate_cost(points, spec);
  out.ok = !out.fit.refused;
  if (out.fit.refused) out.lines.push_back("plan recovery: the fit refused: " + out.fit.refusal);
  for (const TermFit& f : out.fit.fit) {
    TermRecovery r;
    r.name = f.name;
    const auto truth = sitting.truth_ps.find(f.name);
    r.truth_ps = truth == sitting.truth_ps.end() ? 0.0 : truth->second;
    r.final_fs = f.envelope_fs;
    const double truth_fs = r.truth_ps * 1000;
    r.ratio = truth_fs > 0 ? double(r.final_fs) / truth_fs : 0.0;
    r.ok = truth_fs > 0 ? double(r.final_fs) >= truth_fs && double(r.final_fs) <= factor * truth_fs : r.final_fs == 0;
    out.ok = out.ok && r.ok;
    out.lines.push_back("plan recovery: term " + r.name + ": truth " + fmt("%.6g", r.truth_ps) + " ps, final " +
                        std::to_string(r.final_fs) + " fs, ratio " + fmt("%.6f", r.ratio) +
                        (r.ok ? "" : truth_fs > 0 && double(r.final_fs) < truth_fs ? ": UNDER its truth, not Calibrated by this plan"
                                                                                         : ": outside the factor " + fmt("%.3g", factor)));
    out.terms.push_back(std::move(r));
  }
  return out;
}

}  // namespace palladion::graph::check
