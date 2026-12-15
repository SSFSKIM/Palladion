// A pass's Cost calibrated on the stamp-free form (palladion/graph/check/calibrate.h).
#include "palladion/graph/check/calibrate.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <tuple>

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

/// Gaussian elimination's rank of the columns `cols` of `X` (already scaled to at most 1).
std::size_t rank_of(const std::vector<std::vector<double>>& X, const std::vector<std::size_t>& cols) {
  if (cols.empty() || X.empty()) return 0;
  std::vector<std::vector<double>> a(X.size(), std::vector<double>(cols.size()));
  for (std::size_t r = 0; r < X.size(); ++r)
    for (std::size_t c = 0; c < cols.size(); ++c) a[r][c] = X[r][cols[c]];
  std::size_t rank = 0;
  for (std::size_t c = 0; c < cols.size() && rank < a.size(); ++c) {
    std::size_t best = rank;
    for (std::size_t r = rank; r < a.size(); ++r)
      if (std::fabs(a[r][c]) > std::fabs(a[best][c])) best = r;
    if (std::fabs(a[best][c]) < 1e-9) continue;
    std::swap(a[best], a[rank]);
    for (std::size_t r = 0; r < a.size(); ++r)
      if (r != rank) {
        const double f = a[r][c] / a[rank][c];
        for (std::size_t k = c; k < cols.size(); ++k) a[r][k] -= f * a[rank][k];
      }
    ++rank;
  }
  return rank;
}

}  // namespace

EnvelopeSolution envelope_lp(const std::vector<std::vector<double>>& X0, const std::vector<double>& t0) {
  EnvelopeSolution out;
  const std::size_t m = X0.size(), n = m ? X0[0].size() : 0;
  out.terms.assign(n, 0.0);
  const auto fail = [&](EnvelopeSolution::Status status, std::string why) {
    out.status = status;
    out.why = std::move(why);
    out.terms.clear();
    return out;
  };
  // Columns scaled each to its largest entry; u_i = c_i scale_i / tmax.
  std::vector<double> scale(n, 0.0);
  for (std::size_t j = 0; j < m; ++j)
    for (std::size_t i = 0; i < n; ++i) scale[i] = std::max(scale[i], X0[j][i]);
  // Only a positive target constrains (X >= 0 and c >= 0 cover the rest); a positive one no column reaches is the
  // program's only infeasibility.
  std::vector<std::size_t> rows;
  double tmax = 0;
  for (std::size_t j = 0; j < m; ++j) {
    if (!(t0[j] > 0)) continue;
    bool any = false;
    for (std::size_t i = 0; i < n; ++i) any = any || (scale[i] > 0 && X0[j][i] > 0);
    if (!any) return fail(EnvelopeSolution::Status::Infeasible, "row " + std::to_string(j) + ": a positive target on no column");
    rows.push_back(j);
    tmax = std::max(tmax, t0[j]);
  }
  if (rows.empty()) return out;  // every target already covered at zero
  // Each constraining row divided by its own target (tau_j = t_j / tmax), so every right-hand side is 1 and a reduced
  // cost reads as the row's relative violation, whatever the rows' magnitudes: A u >= 1, A_ji = (X_ji / scale_i) / tau_j.
  // The dual, max sum y subject to A^T y <= f and y >= 0, f the scaled column sums (the primal's objective, so the
  // origin is feasible), as a dense tableau: n rows over the dual variables then the n slacks, Bland's rule throughout.
  const std::size_t r = rows.size(), w = r + n;
  std::vector<std::vector<double>> T(n, std::vector<double>(w + 1, 0.0));
  std::vector<double> z(w + 1, 0.0);
  for (std::size_t i = 0; i < n; ++i) {
    double f = 0;
    for (std::size_t j = 0; j < m; ++j) f += scale[i] > 0 ? X0[j][i] / scale[i] : 0.0;
    for (std::size_t k = 0; k < r; ++k) {
      const std::size_t j = rows[k];
      T[i][k] = scale[i] > 0 ? (X0[j][i] / scale[i]) * (tmax / t0[j]) : 0.0;
    }
    T[i][r + i] = 1;
    T[i][w] = f;
  }
  for (std::size_t k = 0; k < r; ++k) z[k] = -1;
  std::vector<std::size_t> basis(n);
  for (std::size_t i = 0; i < n; ++i) basis[i] = r + i;
  constexpr double kEnter = 1e-9;   // a relative violation below this is met
  constexpr double kPivot = 1e-11;  // a pivot is judged against its column's largest entry, not absolutely
  constexpr std::size_t kIterations = 100000;
  bool optimal = false;
  for (std::size_t iter = 0; iter < kIterations; ++iter) {
    std::size_t enter = w;
    for (std::size_t k = 0; k < w; ++k)
      if (z[k] < -kEnter) {
        enter = k;
        break;
      }
    if (enter == w) {
      optimal = true;
      break;
    }
    double colmax = 0;
    for (std::size_t i = 0; i < n; ++i) colmax = std::max(colmax, T[i][enter]);
    std::size_t leave = n;
    double best = 0;
    for (std::size_t i = 0; i < n; ++i)
      if (colmax > 0 && T[i][enter] > kPivot * colmax) {
        const double q = T[i][w] / T[i][enter];
        if (leave == n || q < best * (1 - 1e-12) || (q <= best * (1 + 1e-12) && basis[i] < basis[leave])) best = q, leave = i;
      }
    // The dual is bounded (the primal is feasible: every positive target has a column), so no leaving row is numerical.
    if (leave == n)
      return fail(EnvelopeSolution::Status::Numerical,
                  "no pivot at iteration " + std::to_string(iter) + " although the program is feasible (its largest entry in "
                  "the entering column " + fmt("%g", colmax) + ")");
    const double p = T[leave][enter];
    for (double& v : T[leave]) v /= p;
    for (std::size_t i = 0; i < n; ++i)
      if (i != leave && T[i][enter] != 0) {
        const double f = T[i][enter];
        for (std::size_t k = 0; k <= w; ++k) T[i][k] -= f * T[leave][k];
      }
    if (z[enter] != 0) {
      const double f = z[enter];
      for (std::size_t k = 0; k <= w; ++k) z[k] -= f * T[leave][k];
    }
    basis[leave] = enter;
  }
  if (!optimal)
    return fail(EnvelopeSolution::Status::Numerical, "no optimum within " + std::to_string(kIterations) + " iterations");
  // The primal: the slacks' reduced costs, unscaled.
  for (std::size_t i = 0; i < n; ++i) out.terms[i] = scale[i] > 0 ? std::max(0.0, z[r + i]) * tmax / scale[i] : 0.0;
  // Read back against the unscaled rows: an optimum that misses a target beyond the tolerance is numerical.
  for (std::size_t j : rows) {
    long double e = 0;
    for (std::size_t i = 0; i < n; ++i) e += (long double)X0[j][i] * (long double)out.terms[i];
    if (e < (long double)t0[j] * (1 - 1e-7L))
      return fail(EnvelopeSolution::Status::Numerical, "row " + std::to_string(j) + ": the optimum read back covers " +
                                                          fmt("%.9g", double(e)) + " of " + fmt("%.9g", t0[j]));
  }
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
    if (!run->recorded)
      return refuse(at + ": a chunk whose recorded dispatch count is unknown (instantiate with InstanceContext::"
                         "count_dispatches and hand run_times the counts)");
    if (e > 0 && run->chunk_dispatches != p.chunk_dispatches)
      return refuse(at + ": its chunks' recorded dispatch counts differ from execution 0's");
    if (e == 0) {
      p.columns = run->columns;
      p.per_dispatch_columns = run->per_dispatch;
      p.chunk_dispatches = run->chunk_dispatches;
      p.declared_dispatches = run->declared_dispatches;
      p.chunk_columns = run->chunk_columns;
      p.brackets = run->brackets;
      p.estimate_ps = run->estimate_ps;
      p.calibrated = run->calibrated;
    }
    if (e < kTimingWarmups) continue;
    if (!run->measured_ns) return refuse(at + ": its run's bracket was not answered");
    if (!empty->measured_ns) return refuse(at + ": its unit's empty bracket was not answered");
    p.samples_ns.push_back(*run->measured_ns);
    p.empty_samples_ns.push_back(*empty->measured_ns);
  }
  p.median_ps = median_of_ns(p.samples_ns);
  p.empty_median_ps = median_of_ns(p.empty_samples_ns);
  return p;
}

CostCalibration calibrate_cost(std::span<const SweepPoint> points, const CalibrationSpec& spec) {
  CostCalibration out;
  out.run_id = spec.run_id;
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

  std::vector<std::string> provisional;  // why it is not Calibrated, each named
  const std::size_t min_passes = std::max<std::size_t>(2, spec.min_passes);  // the floor holds whatever the spec asks
  if (out.passes.size() < min_passes)
    provisional.push_back(std::to_string(out.passes.size()) + " pass over the sweep, fewer than " + std::to_string(min_passes) +
                          ": a single-pass input is never Calibrated");

  // ---- B: min((i), (ii)), floored at 0 -------------------------------------------------------------------------
  std::vector<std::uint64_t> pooled;
  for (const SweepPoint& p : points) pooled.insert(pooled.end(), p.empty_samples_ns.begin(), p.empty_samples_ns.end());
  const double empty_ns = double(median_of_ns(pooled)) / 1000.0;
  out.empty_median_ns = std::uint64_t(std::llround(empty_ns));
  std::map<std::tuple<std::string, std::uint32_t, RunGranularity>, std::vector<std::pair<double, double>>> growing;
  std::set<RunGranularity> used;
  for (const SweepPoint& p : points) {
    used.insert(p.granularity);
    if (p.growing) growing[{p.shape, p.pass, p.granularity}].push_back({double(p.chunks), double(*p.median_ps) / 1000.0});
  }
  std::set<RunGranularity> read;
  double b = empty_ns;
  out.bracket_source = "(i) the sitting's empty-bracket median";
  for (const auto& [key, xy] : growing) {
    BracketReading r{std::get<0>(key), std::get<1>(key), std::get<2>(key), 0, 0};
    std::set<double> ks;
    for (const auto& [k, y] : xy) ks.insert(k);
    r.ks = ks.size();
    if (r.ks < 2) {
      out.intercepts.push_back(r);
      continue;
    }
    double mx = 0, my = 0;
    for (const auto& [k, y] : xy) mx += k, my += y;
    mx /= double(xy.size()), my /= double(xy.size());
    double sxx = 0, sxy = 0;
    for (const auto& [k, y] : xy) sxx += (k - mx) * (k - mx), sxy += (k - mx) * (y - my);
    r.intercept_ns = my - (sxy / sxx) * mx;
    out.intercepts.push_back(r);
    read.insert(r.granularity);
    if (r.intercept_ns < b) {
      b = r.intercept_ns;
      out.bracket_source = "(ii) the intercept of " + r.shape + " (sweep pass " + std::to_string(r.pass) + ")";
    }
    const double lo = std::min(r.intercept_ns, empty_ns), hi = std::max(r.intercept_ns, empty_ns);
    if (lo <= 0 || hi > 2 * lo)
      provisional.push_back("B disagrees: the empty bracket's median (i) " + fmt("%.0f", empty_ns) + " ns against the intercept (ii) " +
                            fmt("%.0f", r.intercept_ns) + " ns of " + r.shape + " (sweep pass " + std::to_string(r.pass) +
                            "), more than a factor of 2 apart");
  }
  for (RunGranularity g : used)
    if (!read.count(g))
      provisional.push_back("no growing shape read at " + granularity_name(g) +
                            " granularity (K equal chunks of fixed content at two K or more): B is unconfirmed");
  if (b < 0) b = 0, out.bracket_source += ", floored at 0";
  out.bracket_ns = std::uint64_t(std::floor(b + 1e-6));  // down to a whole ns (B errs small), past rounding noise
  out.lines.push_back("calibrate " + spec.run_id + ": B = " + std::to_string(out.bracket_ns) + " ns, " + out.bracket_source +
                      "; (i) the empty bracket's median " + fmt("%.0f", empty_ns) + " ns over " + std::to_string(pooled.size()) +
                      " samples");
  for (const BracketReading& r : out.intercepts)
    out.lines.push_back("calibrate " + spec.run_id + ": (ii) " + r.shape + " (" + granularity_name(r.granularity) + ", sweep pass " +
                        std::to_string(r.pass) + ", " + std::to_string(r.ks) + " K): " +
                        (r.ks < 2 ? std::string("one K, no intercept read") : fmt("%.0f ns", r.intercept_ns)));

  // ---- The columns: fitted only where each varies independently of the others -----------------------------------
  const std::size_t n = spec.terms.size(), m = points.size();
  std::vector<std::vector<double>> X(m, std::vector<double>(n)), Xs(m, std::vector<double>(n));
  std::vector<double> target(m);
  for (std::size_t j = 0; j < m; ++j) {
    for (std::size_t i = 0; i < n; ++i) X[j][i] = double(*column(points[j], spec.terms[i]));
    target[j] = double(*points[j].median_ps) - double(out.bracket_ns) * 1000.0 * double(points[j].brackets);
  }
  out.fit.resize(n);
  std::vector<std::size_t> fitted;
  for (std::size_t i = 0; i < n; ++i) {
    TermFit& f = out.fit[i];
    f.name = spec.terms[i];
    double hi = 0, lo = X[0][i];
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
    for (std::size_t j = 0; j < m; ++j) Xs[j][i] = hi > 0 ? X[j][i] / hi : 0;
    if (hi == lo) {
      f.note = "its column is constant over the sweep, indistinguishable from the bracket constant";
      continue;
    }
    std::vector<std::size_t> with = fitted;
    with.push_back(i);
    if (rank_of(Xs, with) < with.size()) {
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

  // ---- The envelope -------------------------------------------------------------------------------------------
  // Per point, the row's single-figure columns: its first chunk's at one dispatch, per spec term (PassCut::single's).
  const auto single_row = [&](const SweepPoint& p) {
    std::vector<double> row(n, 0.0);
    for (std::size_t i = 0; i < n; ++i)
      for (std::size_t k = 0; k < p.columns.size(); ++k)
        if (p.columns[k].first == spec.terms[i]) row[i] = double(p.chunk_columns[0][k]);
    return row;
  };
  // The whole-chunk bound: a K = 1 run recording several dispatches brackets them whole, and a bracket bounds each
  // dispatch inside it, so the row's single figure must cover the run's target there: one more constraint per point.
  std::vector<std::size_t> whole;
  std::vector<std::vector<double>> Xw;
  for (std::size_t j = 0; j < m; ++j)
    if (points[j].chunks == 1 && points[j].chunk_dispatches.size() == 1 && points[j].chunk_dispatches[0] > 1)
      whole.push_back(j), Xw.push_back(single_row(points[j]));
  std::vector<std::vector<double>> Xf(m + whole.size(), std::vector<double>(fitted.size()));
  std::vector<double> tf = target;
  for (std::size_t j = 0; j < m; ++j)
    for (std::size_t k = 0; k < fitted.size(); ++k) Xf[j][k] = X[j][fitted[k]];
  for (std::size_t w = 0; w < whole.size(); ++w) {
    for (std::size_t k = 0; k < fitted.size(); ++k) Xf[m + w][k] = Xw[w][fitted[k]];
    tf.push_back(target[whole[w]]);
  }
  const EnvelopeSolution c = envelope_lp(Xf, tf);
  if (c.status == EnvelopeSolution::Status::Numerical)
    return refuse("the envelope's linear program failed numerically (" + c.why + "), not for want of a feasible envelope");
  if (c.status == EnvelopeSolution::Status::Infeasible) {
    for (std::size_t j = 0; j < Xf.size(); ++j) {
      bool any = false;
      for (double x : Xf[j]) any |= x > 0;
      if (tf[j] > 0 && !any)
        return refuse(point_name(points[j < m ? j : whole[j - m]]) + (j < m ? "" : " (its whole-chunk bound)") +
                      ": a target no fitted column can cover");
    }
    return refuse("the envelope's linear program is infeasible (" + c.why + ")");
  }
  for (std::size_t k = 0; k < fitted.size(); ++k) {
    TermFit& f = out.fit[fitted[k]];
    f.fitted_ps = c.terms[k];
    const double v = f.fitted_ps * (1.0 + spec.headroom);
    f.envelope_ps = v > 0 ? std::uint64_t(std::ceil(v * (1.0 - 1e-12))) : 0;
    if (v > 0 && f.envelope_ps == 0) f.envelope_ps = 1;
  }
  const auto covers = [&](std::size_t j) {
    long double e = 0;
    for (std::size_t i = 0; i < n; ++i) e += (long double)out.fit[i].envelope_ps * (long double)X[j][i];
    return e >= (long double)target[j];
  };
  const auto single_of = [&](const std::vector<double>& row) {
    long double e = 0;
    for (std::size_t i = 0; i < n; ++i) e += (long double)out.fit[i].envelope_ps * (long double)row[i];
    return e;
  };
  const auto covers_all = [&] {
    for (std::size_t j = 0; j < m; ++j)
      if (!covers(j)) return false;
    for (std::size_t w = 0; w < whole.size(); ++w)
      if (single_of(Xw[w]) < (long double)target[whole[w]]) return false;
    return true;
  };
  // A positive term under a thousandth of a picosecond is dropped only where every target stays covered.
  for (std::size_t i : fitted) {
    TermFit& f = out.fit[i];
    if (f.fitted_ps > 0 && f.fitted_ps * (1.0 + spec.headroom) < 1e-3) {
      const std::uint64_t kept = f.envelope_ps;
      f.envelope_ps = 0;
      if (!covers_all()) f.envelope_ps = kept;
    }
  }
  for (std::size_t j = 0; j < m; ++j)
    if (!covers(j)) {
      long double e = 0;
      for (std::size_t i = 0; i < n; ++i) e += (long double)out.fit[i].envelope_ps * (long double)X[j][i];
      return refuse(point_name(points[j]) + ": the row estimates " + fmt("%.0f", double(e)) + " ps under the target " +
                    fmt("%.0f", target[j]) + " ps");
    }
  for (std::size_t w = 0; w < whole.size(); ++w)
    if (single_of(Xw[w]) < (long double)target[whole[w]])
      return refuse(point_name(points[whole[w]]) + ": the row's single figure " + fmt("%.0f", double(single_of(Xw[w]))) +
                    " ps is under the target " + fmt("%.0f", target[whole[w]]) + " ps of its whole-chunk bound");
  for (std::size_t i : fitted) {
    TermFit& f = out.fit[i];
    f.calibrated = f.envelope_ps > 0;
    if (!f.calibrated) {
      f.note = "zero-priced at the envelope: the sweep does not show it";
      provisional.push_back("term '" + f.name + "' " + f.note);
    }
  }
  // The single check, in either form: at every K = 1 run, the row's single figure covers the run's target. Recording
  // one dispatch, the run's bracket is that dispatch; recording several, the bracket bounds each of them (the
  // whole-chunk bound, also a constraint of the envelope above). Each pass over the sweep needs one such run, or the
  // per-dispatch terms stay Provisional; which form proved each pass is recorded (single_forms).
  {
    const auto per_dispatch = [&](const std::string& t) {
      for (const SweepPoint& p : points)
        if (std::find(p.per_dispatch_columns.begin(), p.per_dispatch_columns.end(), t) != p.per_dispatch_columns.end()) return true;
      return t == "fixed";
    };
    std::map<std::uint32_t, std::string> proved_at;
    for (std::uint32_t pass : out.passes) out.single_forms[pass] = SingleForm::None;
    for (std::size_t j = 0; j < m; ++j) {
      const SweepPoint& p = points[j];
      if (p.chunks != 1 || p.chunk_dispatches.size() != 1) continue;
      const bool one = p.chunk_dispatches[0] == 1;
      SingleForm& form = out.single_forms[p.pass];
      if (one && form != SingleForm::OneDispatchRun) form = SingleForm::OneDispatchRun, proved_at[p.pass] = point_name(p);
      if (!one && form == SingleForm::None) form = SingleForm::WholeChunkBound, proved_at[p.pass] = point_name(p);
      const long double single = single_of(single_row(p));
      if (single < (long double)target[j])
        provisional.push_back("the single check fails at " + point_name(p) + " (" +
                              (one ? "a one-dispatch run" : "the whole-chunk bound over " + std::to_string(p.chunk_dispatches[0]) +
                                                                " dispatches") +
                              "): the row's single figure " + fmt("%.0f", double(single)) + " ps is under its target " +
                              fmt("%.0f", target[j]) + " ps");
    }
    std::string missing;
    for (const auto& [pass, form] : out.single_forms) {
      if (form == SingleForm::None) missing += (missing.empty() ? "" : ", ") + std::to_string(pass);
      out.lines.push_back("calibrate " + spec.run_id + ": single " +
                          (form == SingleForm::None
                               ? "not proved in sweep pass " + std::to_string(pass) + ": no K=1 run"
                               : "proved in sweep pass " + std::to_string(pass) + " by " +
                                     (form == SingleForm::OneDispatchRun ? "a one-dispatch run" : "the whole-chunk bound") +
                                     " at " + proved_at[pass]));
    }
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
    if (f.name == "fixed") out.envelope.fixed_ps = f.envelope_ps;
    else if (f.name == "unit") out.envelope.unit_ps = f.envelope_ps;
    else if (f.envelope_ps) out.envelope.counts.push_back({f.name, f.envelope_ps});
  }
  for (const std::string& why : provisional) out.refusal += (out.refusal.empty() ? "" : "; ") + why;
  out.provenance = provisional.empty() ? Cost::Provenance::Calibrated : Cost::Provenance::Provisional;
  out.envelope.provenance = out.provenance;
  for (std::size_t j = 0; j < m; ++j) {
    const SweepPoint& p = points[j];
    long double e = 0;
    for (std::size_t i = 0; i < n; ++i) e += (long double)out.fit[i].envelope_ps * (long double)X[j][i];
    std::string cols;
    for (const auto& [name, v] : p.columns) cols += " " + name + "=" + std::to_string(v);
    out.lines.push_back("calibrate " + spec.run_id + ": point " + point_name(p) + (p.growing ? " growing" : "") + ":" + cols +
                        " median " + fmt("%.0f", double(*p.median_ps) / 1000.0) + " ns, empty " +
                        fmt("%.0f", double(*p.empty_median_ps) / 1000.0) + " ns, target " + fmt("%.0f", target[j] / 1000.0) +
                        " ns, envelope " + fmt("%.0f", double(e) / 1000.0) + " ns");
  }
  for (const TermFit& f : out.fit)
    out.lines.push_back("calibrate " + spec.run_id + ": term " + f.name + ": " +
                        (f.fitted ? fmt("%.6g ps", f.fitted_ps) + " fitted, " + std::to_string(f.envelope_ps) + " ps with " +
                                        fmt("%.0f%%", spec.headroom * 100) + " headroom"
                                  : std::string("unfitted")) +
                        ", over " + std::to_string(f.run_min) + " to " + std::to_string(f.run_max) + " a run, " +
                        fmt("%.6g", f.chunk_min) + " to " + fmt("%.6g", f.chunk_max) + " a chunk" +
                        (f.note.empty() ? "" : " (" + f.note + ")"));
  std::string passes;
  for (std::uint32_t p : out.passes) passes += (passes.empty() ? "" : " and ") + std::to_string(p);
  std::string varied;
  for (const std::string& v : out.varied) varied += (varied.empty() ? "" : ", ") + v;
  out.lines.push_back("calibrate " + spec.run_id + ": " +
                      (out.provenance == Cost::Provenance::Calibrated ? "Calibrated" : "Provisional (" + out.refusal + ")") +
                      ": the Cost's comment: fitted on the stamp-free form from run " + spec.run_id + ", passes " + passes +
                      " over the sweep, " + std::to_string(m) + " points; terms " + varied + " over the ranges above; B " +
                      std::to_string(out.bracket_ns) + " ns; " + fmt("%.0f%%", spec.headroom * 100) + " headroom");
  return out;
}

}  // namespace palladion::graph::check
