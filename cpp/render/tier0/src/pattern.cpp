#include "palladion/render/tier0/pattern.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace palladion::render::tier0 {
namespace {

constexpr int kN = kSamples, kCells = 8;  // 64 rows and columns; 8 x 8 cells of 8 x 8 strata

// S1's annealed pattern (spike/s1 at 5197ba0, common/samples_opt.json, from tools/opt_pattern.py:
// worst single-edge error 0.0441), coordinates times 128, sample k in row k. The 4x positions
// are samples 8, 24, 40 and 56.
constexpr int kS1X[kN] = {11, 109, 61, 125, 85, 41, 31, 67, 48, 79, 99, 21, 9,  117, 91, 33,
                          45, 63,  1,  101, 119, 73, 27, 87, 112, 55, 43, 23, 107, 71, 83, 13,
                          47, 123, 103, 5,  29, 89, 69, 53, 16, 105, 75, 35, 57, 127, 93, 3,
                          15, 77,  37, 115, 51, 95, 25, 111, 80, 59, 65, 7,  121, 19, 97, 39};
constexpr int kS1Bits[4] = {8, 24, 40, 56};

constexpr SamplePosition kStandard4x[4] = {{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}};

struct Rng {  // splitmix64
  uint64_t s;
  uint64_t next() {
    uint64_t z = (s += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
  }
  int below(int n) { return int(next() % uint64_t(n)); }
};

// Area of {a x + b y < c} inside the unit square, a and b not negative.
double area(double a, double b, double c) {
  if (c <= 0) return 0;
  if (c >= a + b) return 1;
  if (a == 0) return std::min(1.0, c / b);
  if (b == 0) return std::min(1.0, c / a);
  auto sq = [](double t) { return t > 0 ? t * t : 0.0; };
  return (sq(c) - sq(c - a) - sq(c - b) + sq(c - a - b)) / (2 * a * b);
}

// The worst single-edge error: the sample fraction is a step function of the edge's offset and
// the area a continuous one, so the supremum is reached at a step, approached from either side.
double edge_error(const double* xs, const double* ys, int T) {
  double worst = 0, s[kN];
  for (int family = 0; family < 2; ++family)
    for (int t = 0; t < T; ++t) {
      double a = family ? -double(t) : double(T - t), b = family ? double(T - t) : double(t);
      bool mirror = a < 0;
      double aa = mirror ? -a : a;
      for (int k = 0; k < kN; ++k) s[k] = aa * (mirror ? 1 - xs[k] : xs[k]) + b * ys[k];
      std::sort(s, s + kN);
      for (int i = 0; i < kN; ++i) {
        double A = area(aa, b, s[i]);
        worst = std::max(worst, std::max(std::fabs(double(i) / kN - A), std::fabs(double(i + 1) / kN - A)));
      }
    }
  return worst;
}

SamplePattern s1_pattern() {
  SamplePattern p;
  for (int k = 0; k < kN; ++k) {
    p.x[size_t(k)] = float(kS1X[k]) / 128.f;
    p.y[size_t(k)] = float(2 * k + 1) / 128.f;
  }
  for (int i = 0; i < 4; ++i) {  // the 4x positions sit on their strata's corners, not centres
    int k = kS1Bits[i];
    p.y[size_t(k)] = kStandard4x[i].y;
    p.bits.push_back(k);
    p.positions.push_back(kStandard4x[i]);
  }
  return p;
}

}  // namespace

std::span<const SamplePosition> standard_4x() { return kStandard4x; }

double single_edge_error(const SamplePattern& p, int T) {
  double xs[kN], ys[kN];
  for (int k = 0; k < kN; ++k) {
    xs[k] = p.x[size_t(k)];
    ys[k] = p.y[size_t(k)];
  }
  return edge_error(xs, ys, T);
}

SamplePattern make_pattern(std::span<const SamplePosition> positions) {
  if (std::equal(positions.begin(), positions.end(), std::begin(kStandard4x), std::end(kStandard4x)))
    return s1_pattern();

  // Strata of the given positions. P[cx][cy] is the column sub-stratum of the sample in cell
  // (cx, cy), Q[cy][cx] its row sub-stratum: each P[cx] and Q[cy] a permutation of 0..7 makes
  // the pattern N-rooks and multi-jittered at once.
  int P[kCells][kCells], Q[kCells][kCells];
  bool fixed[kCells][kCells] = {};
  int fixed_col[kN], fixed_row[kN];
  std::fill(fixed_col, fixed_col + kN, -1);
  std::fill(fixed_row, fixed_row + kN, -1);
  for (size_t i = 0; i < positions.size(); ++i) {
    auto [x, y] = positions[i];
    std::string at = "3D sample position " + std::to_string(i);
    if (!(x >= 0 && x < 1 && y >= 0 && y < 1)) throw std::invalid_argument(at + " is outside [0, 1)");
    int X = int(std::floor(x * kN)), Y = int(std::floor(y * kN));
    int cx = X / kCells, cy = Y / kCells;
    if (fixed_col[X] >= 0 || fixed_row[Y] >= 0 || fixed[cx][cy])
      throw std::invalid_argument(at + " shares a sample row, column or cell with another");
    fixed_col[X] = fixed_row[Y] = int(i);
    fixed[cx][cy] = true;
    P[cx][cy] = X % kCells;
    Q[cy][cx] = Y % kCells;
  }

  // A random start that keeps the given positions: the free sub-strata of each column (row) of
  // cells shuffled into its free cells.
  Rng rng{0x7a1e05eedull};
  for (int dim = 0; dim < 2; ++dim)
    for (int a = 0; a < kCells; ++a) {
      int (*M)[kCells] = dim ? Q : P;
      std::vector<int> free_values, free_slots;
      bool used[kCells] = {};
      for (int b = 0; b < kCells; ++b) {
        bool f = dim ? fixed[b][a] : fixed[a][b];
        if (f) used[M[a][b]] = true;
        else free_slots.push_back(b);
      }
      for (int v = 0; v < kCells; ++v)
        if (!used[v]) free_values.push_back(v);
      for (size_t k = free_values.size(); k > 1; --k) std::swap(free_values[k - 1], free_values[size_t(rng.below(int(k)))]);
      for (size_t k = 0; k < free_slots.size(); ++k) M[a][free_slots[k]] = free_values[k];
    }

  auto coords = [&](double* xs, double* ys) {  // in cell order; free samples at strata centres
    for (int cx = 0; cx < kCells; ++cx)
      for (int cy = 0; cy < kCells; ++cy) {
        int X = cx * kCells + P[cx][cy], Y = cy * kCells + Q[cy][cx], k = cx * kCells + cy;
        if (fixed[cx][cy]) {
          const SamplePosition& g = positions[size_t(fixed_col[X])];
          xs[k] = g.x;
          ys[k] = g.y;
        } else {
          xs[k] = (X + 0.5) / kN;
          ys[k] = (Y + 0.5) / kN;
        }
      }
  };

  // Threshold accepting over swaps inside one column or row of cells (S1's opt_pattern.py moves,
  // without its exponential acceptance): every step compares IEEE results only.
  constexpr int kIterations = 3000, kDirections = 48;
  constexpr double kThreshold = 0.004;
  double xs[kN], ys[kN];
  coords(xs, ys);
  double cur = edge_error(xs, ys, kDirections), best = cur;
  int bestP[kCells][kCells], bestQ[kCells][kCells];
  std::copy(&P[0][0], &P[0][0] + kN, &bestP[0][0]);
  std::copy(&Q[0][0], &Q[0][0] + kN, &bestQ[0][0]);
  for (int it = 0; it < kIterations; ++it) {
    bool rows = rng.next() & 1;
    int a = rng.below(kCells), u = rng.below(kCells), v = rng.below(kCells);
    if (u == v || (rows ? fixed[u][a] || fixed[v][a] : fixed[a][u] || fixed[a][v])) continue;
    int (*M)[kCells] = rows ? Q : P;
    std::swap(M[a][u], M[a][v]);
    coords(xs, ys);
    double e = edge_error(xs, ys, kDirections);
    if (e <= cur + kThreshold * (1 - double(it) / kIterations)) {
      cur = e;
      if (e < best) {
        best = e;
        std::copy(&P[0][0], &P[0][0] + kN, &bestP[0][0]);
        std::copy(&Q[0][0], &Q[0][0] + kN, &bestQ[0][0]);
      }
    } else {
      std::swap(M[a][u], M[a][v]);
    }
  }
  std::copy(&bestP[0][0], &bestP[0][0] + kN, &P[0][0]);
  std::copy(&bestQ[0][0], &bestQ[0][0] + kN, &Q[0][0]);

  SamplePattern out;
  out.positions.assign(positions.begin(), positions.end());
  out.bits.resize(positions.size());
  for (int cx = 0; cx < kCells; ++cx)
    for (int cy = 0; cy < kCells; ++cy) {
      int X = cx * kCells + P[cx][cy], Y = cy * kCells + Q[cy][cx];
      if (fixed[cx][cy]) {
        int i = fixed_col[X];
        out.x[size_t(Y)] = positions[size_t(i)].x;
        out.y[size_t(Y)] = positions[size_t(i)].y;
        out.bits[size_t(i)] = Y;
      } else {
        out.x[size_t(Y)] = float(X * 2 + 1) / 128.f;
        out.y[size_t(Y)] = float(Y * 2 + 1) / 128.f;
      }
    }
  return out;
}

const SamplePattern& standard_pattern() {
  static const SamplePattern p = make_pattern(standard_4x());
  return p;
}

}  // namespace palladion::render::tier0
