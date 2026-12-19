// The calibration fit's linear program, solved exactly (palladion/graph/check/exact_lp.h).
#include "palladion/graph/check/exact_lp.h"

#include <algorithm>
#include <bit>

namespace palladion::graph::check {

namespace {

using Matrix = std::vector<std::vector<std::int64_t>>;

std::string row_name(std::size_t j) { return "row " + std::to_string(j); }

/// Runs `body`, naming an overflow or an inexact division (the admitted range rules both out) as its refusal.
template <class F>
std::string guarded(const char* what, F&& body) {
  try {
    return body();
  } catch (const exact::Overflow& e) {
    return std::string(what) + ": an overflow of the exact width (" + e.what() + ")";
  } catch (const exact::Inexact& e) {
    return std::string(what) + ": an inexact division (" + e.what() + ")";
  }
}

}  // namespace

std::string exact_lp_admits(const Matrix& X, const std::vector<std::int64_t>& t) {
  const std::size_t m = X.size(), n = m ? X[0].size() : 0;
  if (t.size() != m) return std::to_string(t.size()) + " targets for " + std::to_string(m) + " rows";
  if (m > kLpMaxRows) return std::to_string(m) + " rows, above the admitted " + std::to_string(kLpMaxRows);
  if (n > kLpMaxTerms) return std::to_string(n) + " columns, above the admitted " + std::to_string(kLpMaxTerms);
  for (std::size_t j = 0; j < m; ++j) {
    if (X[j].size() != n) return row_name(j) + " has " + std::to_string(X[j].size()) + " columns, not " + std::to_string(n);
    for (std::int64_t v : X[j]) {
      if (v < 0) return row_name(j) + ": a negative entry";
      if (v > kLpMaxValue) return row_name(j) + ": an entry of " + std::to_string(v) + ", above the admitted 2^53";
    }
    if (t[j] < 0) return row_name(j) + ": a negative target (a caller clamps a corrected timing at 0)";
    if (t[j] > kLpMaxValue) return row_name(j) + ": a target of " + std::to_string(t[j]) + ", above the admitted 2^53";
  }
  return "";
}

std::string exact_envelope(const Matrix& X, const std::vector<std::int64_t>& t, std::size_t objective_rows, ExactRow& out,
                           std::size_t pivot_budget, std::uint64_t bracket_ns) {
  if (std::string why = exact_lp_admits(X, t); !why.empty()) return why;
  const std::size_t m = X.size(), n = m ? X[0].size() : 0;
  objective_rows = std::min(objective_rows, m);
  // Above the largest admissible target every weight is one. Cap B before converting ns to ps.
  const std::uint64_t floor_ps = std::clamp<std::uint64_t>(bracket_ns, 1000, kLpMaxValue / 1000 + 1) * 1000;
  const auto bits = [&](std::size_t j) { return std::bit_width(std::max(floor_ps, std::uint64_t(t[j]))); };
  int widest = 0;
  for (std::size_t j = 0; j < objective_rows; ++j) widest = std::max(widest, bits(j));
  std::vector<unsigned __int128> sums(n);
  for (std::size_t j = 0; j < objective_rows; ++j) {
    const int shift = widest - bits(j);
    if (shift >= 32) return row_name(j) + ": weight 2^" + std::to_string(shift) + " exceeds 32 bits";
    for (std::size_t i = 0; i < n; ++i) {
      sums[i] += static_cast<unsigned __int128>(X[j][i]) << shift;
      if (sums[i] >> 96) return "weighted objective coefficient " + std::to_string(i) + " exceeds 96 bits";
    }
  }
  out = ExactRow{};
  out.num.assign(n, LpInt(0));
  // Only a positive target constrains; such a row with no positive entry has no row c >= 0 covering it.
  std::vector<std::size_t> rows;
  for (std::size_t j = 0; j < m; ++j) {
    if (t[j] == 0) continue;
    if (std::all_of(X[j].begin(), X[j].end(), [](std::int64_t v) { return v == 0; }))
      return "no row found: " + row_name(j) + " has a positive target on no column";
    rows.push_back(j);
  }
  if (rows.empty()) return "";  // every target covered at zero
  return guarded("the exact simplex", [&]() -> std::string {
    // The dual's tableau: rows 0..n-1 the terms' constraints X^T y + s = g, row n the objective row (reduced costs, -t
    // at the origin); columns 0..r-1 the dual's y (one per constraining row), r..r+n-1 the slacks, w the right-hand side.
    const std::size_t r = rows.size(), w = r + n;
    std::vector<LpInt> g(n, LpInt(0));
    for (std::size_t i = 0; i < n; ++i) g[i] = LpInt::from_u128(sums[i]);
    std::vector<std::vector<LpInt>> T(n + 1, std::vector<LpInt>(w + 1, LpInt(0)));
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t k = 0; k < r; ++k) T[i][k] = LpInt(X[rows[k]][i]);
      T[i][r + i] = LpInt(1);
      T[i][w] = g[i];
    }
    for (std::size_t k = 0; k < r; ++k) T[n][k] = LpInt(-t[rows[k]]);
    std::vector<std::size_t> basis(n);
    for (std::size_t i = 0; i < n; ++i) basis[i] = r + i;
    LpInt d(1);  // the current basis's determinant: every entry is the true tableau's times d, d > 0
    for (;; ++out.pivots) {
      std::size_t enter = w;
      for (std::size_t k = 0; k < w && enter == w; ++k)
        if (T[n][k].sign() < 0) enter = k;
      if (enter == w) break;
      // The resource budget (exact_lp.h), checked only where another pivot is due: an optimum it reaches is kept.
      if (out.pivots == pivot_budget)
        return "the pivot budget of " + std::to_string(pivot_budget) + " was spent before the optimum";
      // The least ratio rhs / entry over the positive entries, compared exactly; ties to the least basic index.
      std::size_t leave = n;
      for (std::size_t i = 0; i < n; ++i) {
        if (T[i][enter].sign() <= 0) continue;
        if (leave == n) {
          leave = i;
          continue;
        }
        const auto c = T[i][w] * T[leave][enter] <=> T[leave][w] * T[i][enter];
        if (c < 0 || (c == 0 && basis[i] < basis[leave])) leave = i;
      }
      if (leave == n) return "no row found: no pivot at simplex iteration " + std::to_string(out.pivots);
      const LpInt p = T[leave][enter];  // > 0: the next determinant
      for (std::size_t i = 0; i <= n; ++i) {
        if (i == leave) continue;  // the pivot row is unchanged: its true row is itself over p
        const LpInt f = T[i][enter];
        for (std::size_t k = 0; k <= w; ++k) T[i][k] = LpInt::exact_div(p * T[i][k] - f * T[leave][k], d, "a pivot's division");
      }
      d = p;
      basis[leave] = enter;
    }
    // The primal row: term i is slack i's reduced cost over d.
    for (std::size_t i = 0; i < n; ++i) out.num[i] = T[n][r + i];
    out.den = d;
    out.objective = T[n][w];
    // The certificate, exactly: the row covers every constraining row, the dual point (y_k d: its basic rows'
    // right-hand sides) is feasible, and the objectives agree.
    if (d.sign() <= 0) return std::string("a solver defect: a determinant not positive");
    std::vector<LpInt> yd(r, LpInt(0));
    for (std::size_t i = 0; i < n; ++i) {
      if (out.num[i].sign() < 0) return "a solver defect: term " + std::to_string(i) + " negative";
      if (basis[i] < r) {
        if (T[i][w].sign() < 0) return std::string("a solver defect: a dual value negative");
        yd[basis[i]] = T[i][w];
      }
    }
    LpInt primal(0), dual(0);
    for (std::size_t k = 0; k < r; ++k) {
      LpInt e(0);
      for (std::size_t i = 0; i < n; ++i) e += LpInt(X[rows[k]][i]) * out.num[i];
      if (e < LpInt(t[rows[k]]) * d) return "a solver defect: the row misses " + row_name(rows[k]);
      dual += LpInt(t[rows[k]]) * yd[k];
    }
    for (std::size_t i = 0; i < n; ++i) {
      LpInt load(0);
      for (std::size_t k = 0; k < r; ++k) load += LpInt(X[rows[k]][i]) * yd[k];
      if (load > g[i] * d) return "a solver defect: the dual point breaks term " + std::to_string(i) + "'s constraint";
      primal += g[i] * out.num[i];
    }
    if (primal != out.objective || dual != out.objective) return std::string("a solver defect: the objectives disagree");
    return "";
  });
}

std::size_t exact_rank(const Matrix& X, const std::vector<std::size_t>& cols, std::string& why) {
  why.clear();
  if (cols.size() > kLpMaxTerms) {
    why = std::to_string(cols.size()) + " columns, above the admitted " + std::to_string(kLpMaxTerms);
    return 0;
  }
  if (X.size() > kLpMaxRows) {
    why = std::to_string(X.size()) + " rows, above the admitted " + std::to_string(kLpMaxRows);
    return 0;
  }
  for (std::size_t r = 0; r < X.size(); ++r)
    for (std::size_t c : cols)
      if (c >= X[r].size()) {
        why = row_name(r) + " has " + std::to_string(X[r].size()) + " columns, column " + std::to_string(c) + " is selected";
        return 0;
      }
  if (cols.empty() || X.empty()) return 0;
  std::size_t rank = 0;
  why = guarded("the exact rank", [&]() -> std::string {
    // Fraction-free elimination: after s pivots every entry is an (s + 1)-order minor, at most (sqrt(8) 2^53)^8 =
    // 2^436, so the products stay under 2^873 (LpInt).
    std::vector<std::vector<LpInt>> a(X.size(), std::vector<LpInt>(cols.size(), LpInt(0)));
    for (std::size_t r = 0; r < X.size(); ++r)
      for (std::size_t c = 0; c < cols.size(); ++c) {
        const std::int64_t v = X[r][cols[c]];
        if (v < 0 || v > kLpMaxValue) return row_name(r) + ": an entry outside the admitted 0 to 2^53";
        a[r][c] = LpInt(v);
      }
    LpInt prev(1);
    for (std::size_t c = 0; c < cols.size() && rank < a.size(); ++c) {
      std::size_t piv = rank;
      while (piv < a.size() && a[piv][c].is_zero()) ++piv;
      if (piv == a.size()) continue;
      std::swap(a[piv], a[rank]);
      for (std::size_t r = rank + 1; r < a.size(); ++r) {
        for (std::size_t k = c + 1; k < cols.size(); ++k)
          a[r][k] = LpInt::exact_div(a[rank][c] * a[r][k] - a[r][c] * a[rank][k], prev, "an elimination's division");
        a[r][c] = LpInt(0);
      }
      prev = a[rank][c];
      ++rank;
    }
    return "";
  });
  return rank;
}

}  // namespace palladion::graph::check
