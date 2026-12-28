#include "palladion/eval/forms.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <thread>

namespace palladion::eval {
namespace {

using Point = Skin::Point;

Point operator+(const Point& a, const Point& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Point operator-(const Point& a, const Point& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Point operator*(const Point& a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
double dot(const Point& a, const Point& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Point cross(const Point& a, const Point& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

/// `work(first, end)` over 0..count, on several threads where there is much.
template <class Work>
void share(std::size_t count, std::size_t least, const Work& work) {
  const std::size_t threads = std::min<std::size_t>({count / least + 1, std::max(1u, std::thread::hardware_concurrency()), 16});
  std::vector<std::thread> pool;
  for (std::size_t k = 1; k < threads; ++k) pool.emplace_back([&, k] { work(count * k / threads, count * (k + 1) / threads); });
  work(0, count / threads);
  for (std::thread& t : pool) t.join();
}

// -- noise ---------------------------------------------------------------------------------------------------------------------

struct Cell {
  std::uint32_t x, y, z;
};

/// PCG's three-dimensional hash (Jarzynski and Olano, "Hash Functions for GPU Rendering", 2020), as the shaders have it.
Cell hashed(std::uint32_t seed, std::uint32_t number, std::int64_t x, std::int64_t y, std::int64_t z) {
  Cell v{std::uint32_t(x) ^ seed, std::uint32_t(y) ^ (number * 0x9e3779b9u), std::uint32_t(z) ^ (seed * 0x85ebca6bu + number)};
  v = {v.x * 1664525u + 1013904223u, v.y * 1664525u + 1013904223u, v.z * 1664525u + 1013904223u};
  v.x += v.y * v.z, v.y += v.z * v.x, v.z += v.x * v.y;
  v = {v.x ^ v.x >> 16, v.y ^ v.y >> 16, v.z ^ v.z >> 16};
  v.x += v.y * v.z, v.y += v.z * v.x, v.z += v.x * v.y;
  return v;
}
double unit(std::uint32_t v) { return double(v >> 8) * 0x1p-24; }

/// Perlin's, 1985, with the fade of 2002; about -1 to 1. Number for number what a shader's `noise` is made of (`rises`,
/// shaders/package/palladion/shader.slang), so that a relief and a colour laid by it fall on one another.
double soft(std::uint32_t seed, std::uint32_t octave, const Point& p) {
  constexpr std::array<std::uint32_t, 3> kApart{0x9e3779b1u, 0x85ebca77u, 0xc2b2ae3du};
  const std::uint32_t own = seed * 0x85ebca6bu + 0x6a09e667u + octave * 0x9e3779b9u;
  std::array<std::uint32_t, 3> low;
  Point t, w;
  for (std::size_t c = 0; c < 3; ++c) {
    const double f = std::floor(p[c]);
    low[c] = std::uint32_t(std::int64_t(f)) * kApart[c], t[c] = p[c] - f;
    w[c] = t[c] * t[c] * t[c] * (t[c] * (t[c] * 6 - 15) + 10);
  }
  double sum = 0;
  for (int k = 0; k < 8; ++k) {
    std::uint32_t h = own;
    double rise = 0, share = 1;
    for (std::size_t c = 0; c < 3; ++c) h ^= low[c] + (k >> c & 1 ? kApart[c] : 0);
    h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 15;
    for (std::size_t c = 0; c < 3; ++c) {
      const bool far = k >> c & 1;
      rise += (double(h >> 10 * c & 1023) * (2.0 / 1023) - 1) * (t[c] - (far ? 1 : 0));
      share *= far ? w[c] : 1 - w[c];
    }
    sum += rise * share;
  }
  return 1.7 * sum;
}

struct Strewn {
  double first;   // how far the nearest point is
  double border;  // and how far the border of its cell
  double number;
};

/// Worley, "A Cellular Texture Basis Function", 1996; the distance to the border by the plane between two points.
Strewn strewn(std::uint32_t seed, std::uint32_t number, const Point& p, bool border) {
  std::array<std::int64_t, 3> cell;
  Point t;
  for (std::size_t c = 0; c < 3; ++c) {
    const double f = std::floor(p[c]);
    cell[c] = std::int64_t(f), t[c] = p[c] - f;
  }
  double best = std::numeric_limits<double>::infinity();
  Point to{};
  std::uint32_t name = 0;
  std::array<int, 3> of{};
  const auto way = [&](int i, int j, int l, std::uint32_t* named) {
    const Cell h = hashed(seed, number, cell[0] + i, cell[1] + j, cell[2] + l);
    if (named) *named = h.x * 0x9e3779b9u ^ h.y;
    return Point{i + unit(h.x) - t[0], j + unit(h.y) - t[1], l + unit(h.z) - t[2]};
  };
  // The next cells round hold the nearest point, unless it is over 1 away: then one of the cells round those may.
  for (int far = 1; far <= 2 && best > 1; ++far)
    for (int l = -far; l <= far; ++l)
      for (int j = -far; j <= far; ++j)
        for (int i = -far; i <= far; ++i) {
          std::uint32_t named;
          const Point r = way(i, j, l, &named);
          if (const double d = dot(r, r); d < best) best = d, to = r, name = named, of = {i, j, l};
        }
  double edge = std::numeric_limits<double>::infinity();
  if (border)
    for (int l = -2; l <= 2; ++l)
      for (int j = -2; j <= 2; ++j)
        for (int i = -2; i <= 2; ++i) {
          if (!i && !j && !l) continue;
          const Point r = way(of[0] + i, of[1] + j, of[2] + l, nullptr), between = r - to;
          if (const double wide = dot(between, between); wide > 1e-12) edge = std::min(edge, dot((to + r) * 0.5, between) / std::sqrt(wide));
        }
  return {std::sqrt(best), edge, unit(name)};
}

double noise(const NoiseOf& of, Point p) {
  double sum = 0, all = 0, share = 1, held = 1;
  for (std::uint32_t k = 0; k < of.octaves; ++k) {
    double here = 0;
    switch (of.kind) {
      case NoiseKind::kSoft: here = soft(of.seed, k, p); break;
      case NoiseKind::kBillows: here = std::min(1.0, 1.6 * std::abs(soft(of.seed, k, p))); break;
      case NoiseKind::kRidges: {  // Musgrave's, in Ebert and others, "Texturing and Modeling": rough on the crests, smooth in the valleys
        const double r = 1 - std::min(1.0, 1.6 * std::abs(soft(of.seed, k, p)));
        here = r * r * held;
        held = std::clamp(2 * here, 0.0, 1.0);
        break;
      }
      case NoiseKind::kCells: here = std::min(1.0, strewn(of.seed, k, p, false).first); break;
      case NoiseKind::kCracks: here = strewn(of.seed, k, p, true).border; break;
      case NoiseKind::kPieces: here = strewn(of.seed, k, p, false).number; break;
    }
    sum += share * here, all += share, share *= of.share;
    p = p * 2.0;
    if (of.kind != NoiseKind::kSoft) p = p + Point{17.31, -9.72, 5.43};  // so that the cells of two octaves don't lie on one another
  }
  return of.kind == NoiseKind::kSoft ? sum : sum / all;
}

}  // namespace

void noise(const NoiseOf& of, std::span<const double> places, std::span<double> out) {
  share(out.size(), 4096, [&](std::size_t k, std::size_t end) {
    for (; k < end; ++k) out[k] = noise(of, {places[3 * k], places[3 * k + 1], places[3 * k + 2]});
  });
}

void tube(std::span<const double> way, std::span<const double> places, std::span<double> away, std::span<double> out) {
  const std::size_t n = way.size() / 4, pieces = n - 1;
  std::vector<Point> at(n), goes(n);  // and how the way goes there, for each piece as long as it
  std::vector<double> wide(n), grows(n), length(pieces);
  for (std::size_t k = 0; k < n; ++k) at[k] = {way[4 * k], way[4 * k + 1], way[4 * k + 2]}, wide[k] = way[4 * k + 3];
  for (std::size_t k = 0; k < pieces; ++k) length[k] = std::max(std::sqrt(dot(at[k + 1] - at[k], at[k + 1] - at[k])), 1e-300);
  for (std::size_t k = 0; k < n; ++k) {  // of the parabola through a point and the two beside it, by the length
    const std::size_t a = k ? k - 1 : 0, b = std::min(k, pieces - 1);
    const double before = length[b], after = length[a], all = before + after;
    const Point one = (at[a + 1] - at[a]) * (1 / length[a]), two = (at[b + 1] - at[b]) * (1 / length[b]);
    goes[k] = one * (before / all) + two * (after / all);
    grows[k] = (wide[a + 1] - wide[a]) / length[a] * before / all + (wide[b + 1] - wide[b]) / length[b] * after / all;
  }
  share(places.size() / 3, 2048, [&](std::size_t of, std::size_t end) {
    for (; of < end; ++of) {
      const Point p{places[3 * of], places[3 * of + 1], places[3 * of + 2]};
      double best = std::numeric_limits<double>::infinity(), where = 0;
      for (std::size_t k = 0; k < pieces; ++k) {
        const Point ahead = at[k + 1] - at[k], off = p - at[k];
        const double t = std::clamp(dot(off, ahead) / (length[k] * length[k]), 0.0, 1.0), d = std::sqrt(dot(off - ahead * t, off - ahead * t)) - wide[k] - t * (wide[k + 1] - wide[k]);
        if (d < best) best = d, where = double(k) + t;
      }
      // From the straight pieces to the smooth way that runs through their ends (Hermite's cubics), or each of their joints shows as a ring.
      Point middle{}, ahead{};
      double radius = 0, more = 0, far = 0;
      const auto stand = [&](double s) {
        const std::size_t k = std::min(std::size_t(s), pieces - 1);
        const double t = s - double(k), l = length[k], a = (1 + 2 * t) * (1 - t) * (1 - t), b = t * (1 - t) * (1 - t) * l, c = t * t * (3 - 2 * t), e = t * t * (t - 1) * l;
        const double da = 6 * t * (t - 1), db = (1 - t) * (1 - 3 * t) * l, de = t * (3 * t - 2) * l;
        middle = at[k] * a + goes[k] * b + at[k + 1] * c + goes[k + 1] * e, ahead = at[k] * da + goes[k] * db + at[k + 1] * -da + goes[k + 1] * de;
        radius = wide[k] * a + grows[k] * b + wide[k + 1] * c + grows[k + 1] * e, more = wide[k] * da + grows[k] * db - wide[k + 1] * da + grows[k + 1] * de;
        far = std::sqrt(dot(p - middle, p - middle));
      };
      stand(where);
      for (int turn = 0; turn < 4 && far > 1e-300; ++turn) {
        const double along = dot(p - middle, ahead) / far, long_ = dot(ahead, ahead);
        const double next = std::clamp(where + std::clamp((along + more) * far / std::max(long_, 1e-300), -0.5, 0.5), 0.0, double(pieces));
        if (std::abs(next - where) < 1e-7) break;
        stand(where = next);
      }
      away[of] = far - radius;
      if (out.empty()) continue;
      Point way_out = (p - middle) * (1 / std::max(far, 1e-300));
      if (where > 0 && where < double(pieces)) way_out = way_out - ahead * (more / std::max(dot(ahead, ahead), 1e-300));
      const double size = std::sqrt(std::max(dot(way_out, way_out), 1e-300));
      for (std::size_t c = 0; c < 3; ++c) out[3 * of + c] = way_out[c] / size;
    }
  });
}

// -- the skin of a body ----------------------------------------------------------------------------------------------------------

struct Skin::Tree {
  struct Corner {
    Point at, normal;
  };
  using Triangle = std::array<Corner, 3>;
  struct Node {
    Point lo, hi, mean, area;
    double wide;
    std::uint32_t first, count;
  };
  std::vector<Triangle> triangles;
  std::vector<Node> nodes;

  void make(std::uint32_t at, std::uint32_t first, std::uint32_t end) {
    Node n{};
    n.lo.fill(HUGE_VAL), n.hi.fill(-HUGE_VAL);
    Point low = n.lo, high = n.hi, held{};
    double weight = 0;
    const auto middle = [](const Triangle& t) { return (t[0].at + t[1].at + t[2].at) * (1.0 / 3); };
    for (std::uint32_t k = first; k < end; ++k) {
      const Triangle& t = triangles[k];
      const Point area = cross(t[1].at - t[0].at, t[2].at - t[0].at) * 0.5, m = middle(t);
      const double w = std::sqrt(dot(area, area));
      n.area = n.area + area, held = held + m * w, weight += w;
      for (std::size_t c = 0; c < 3; ++c) {
        low[c] = std::min(low[c], m[c]), high[c] = std::max(high[c], m[c]);
        for (const Corner& p : t) n.lo[c] = std::min(n.lo[c], p.at[c]), n.hi[c] = std::max(n.hi[c], p.at[c]);
      }
    }
    n.mean = weight > 0 ? held * (1 / weight) : (n.lo + n.hi) * 0.5;
    Point reach;
    for (std::size_t c = 0; c < 3; ++c) reach[c] = std::max(n.hi[c] - n.mean[c], n.mean[c] - n.lo[c]);
    n.wide = std::sqrt(dot(reach, reach));
    if (end - first <= 4) {
      n.first = first, n.count = end - first;
      nodes[at] = n;
      return;
    }
    const Point size = high - low;
    const std::size_t axis = std::size_t(std::max_element(size.begin(), size.end()) - size.begin());
    const std::uint32_t half = first + (end - first) / 2;
    std::nth_element(triangles.begin() + first, triangles.begin() + half, triangles.begin() + end,
                     [&](const Triangle& a, const Triangle& b) { return middle(a)[axis] < middle(b)[axis]; });
    n.first = std::uint32_t(nodes.size()), n.count = 0;
    nodes[at] = n;
    nodes.emplace_back(), nodes.emplace_back();
    make(n.first, first, half), make(n.first + 1, half, end);
  }

  struct Nearest {
    double far = std::numeric_limits<double>::infinity();  // squared
    const Triangle* triangle = nullptr;
    Point share{};  // of its corners
  };

  /// Ericson, "Real-Time Collision Detection", 5.1.5.
  static void nearest(const Point& p, const Triangle& t, Nearest& best) {
    const Point &a = t[0].at, &b = t[1].at, &c = t[2].at, ab = b - a, ac = c - a, ap = p - a, bp = p - b, cp = p - c;
    const double d1 = dot(ab, ap), d2 = dot(ac, ap), d3 = dot(ab, bp), d4 = dot(ac, bp), d5 = dot(ab, cp), d6 = dot(ac, cp);
    const double vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4;
    double u = 0, v = 0;
    if (d1 <= 0 && d2 <= 0) {
    } else if (d3 >= 0 && d4 <= d3) {
      u = 1;
    } else if (vc <= 0 && d1 >= 0 && d3 <= 0) {
      u = d1 / (d1 - d3);
    } else if (d6 >= 0 && d5 <= d6) {
      v = 1;
    } else if (vb <= 0 && d2 >= 0 && d6 <= 0) {
      v = d2 / (d2 - d6);
    } else if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
      v = (d4 - d3) / ((d4 - d3) + (d5 - d6)), u = 1 - v;
    } else if (const double sum = va + vb + vc; sum > 0) {
      u = vb / sum, v = vc / sum;
    }
    const Point off = p - (a + ab * u + ac * v);
    if (const double far = dot(off, off); far < best.far) best = {far, &t, {1 - u - v, u, v}};
  }

  static double off(const Node& n, const Point& p) {
    double d = 0;
    for (std::size_t c = 0; c < 3; ++c) {
      const double o = std::max({n.lo[c] - p[c], p[c] - n.hi[c], 0.0});
      d += o * o;
    }
    return d;
  }

  Nearest nearest_to(const Point& p) const {
    Nearest best;
    std::array<std::pair<std::uint32_t, double>, 128> stack;
    std::size_t n = 0;
    stack[n++] = {0, off(nodes[0], p)};
    while (n) {
      const auto [i, far] = stack[--n];
      if (far >= best.far) continue;
      const Node& at = nodes[i];
      if (at.count) {
        for (std::uint32_t k = at.first; k < at.first + at.count; ++k) nearest(p, triangles[k], best);
        continue;
      }
      const double a = off(nodes[at.first], p), b = off(nodes[at.first + 1], p);
      const bool other = b < a;
      stack[n++] = {at.first + !other, other ? a : b};
      stack[n++] = {at.first + other, other ? b : a};
    }
    return best;
  }

  /// How often the triangles wind around a place (Barill and others, "Fast Winding Numbers for Soups and Clouds", 2018).
  double winding(const Point& p) const {
    double w = 0;
    std::array<std::uint32_t, 128> stack;
    std::size_t n = 0;
    stack[n++] = 0;
    while (n) {
      const Node& at = nodes[stack[--n]];
      const Point to = at.mean - p;
      const double d2 = dot(to, to);
      if (d2 > 4 * at.wide * at.wide) {
        w += dot(at.area, to) / (d2 * std::sqrt(d2)) / (4 * std::numbers::pi);
      } else if (at.count) {
        for (std::uint32_t k = at.first; k < at.first + at.count; ++k) {
          const Point a = triangles[k][0].at - p, b = triangles[k][1].at - p, c = triangles[k][2].at - p;
          const double x = std::sqrt(dot(a, a)), y = std::sqrt(dot(b, b)), z = std::sqrt(dot(c, c));
          w += std::atan2(dot(a, cross(b, c)), x * y * z + dot(a, b) * z + dot(b, c) * x + dot(c, a) * y) / (2 * std::numbers::pi);
        }
      } else {
        stack[n++] = at.first, stack[n++] = at.first + 1;
      }
    }
    return w;
  }
};

Skin::Skin(std::span<const double> points, std::span<const double> normals, std::span<const std::uint32_t> triangles) {
  auto tree = std::make_unique<Tree>();
  const auto corner = [&](std::uint32_t k) {
    const std::size_t i = 3 * std::size_t(k);
    return Tree::Corner{{points[i], points[i + 1], points[i + 2]}, {normals[i], normals[i + 1], normals[i + 2]}};
  };
  for (std::size_t k = 0; k + 2 < triangles.size(); k += 3) tree->triangles.push_back({corner(triangles[k]), corner(triangles[k + 1]), corner(triangles[k + 2])});
  if (!tree->triangles.empty()) tree->nodes.emplace_back(), tree->make(0, 0, std::uint32_t(tree->triangles.size()));
  tree_ = std::move(tree);
}
Skin::~Skin() = default;

void Skin::at(std::span<const double> places, bool straight, std::span<double> away, std::span<double> out) const {
  share(away.size(), 512, [&](std::size_t k, std::size_t end) {
    for (; k < end; ++k) {
      if (tree_->nodes.empty()) {
        away[k] = std::numeric_limits<double>::infinity();
        out[3 * k] = out[3 * k + 1] = out[3 * k + 2] = 0;
        continue;
      }
      const Point p{places[3 * k], places[3 * k + 1], places[3 * k + 2]};
      const Tree::Nearest found = tree_->nearest_to(p);
      away[k] = (tree_->winding(p) > .5 ? -1 : 1) * std::sqrt(found.far);
      Point n{}, at{};
      for (std::size_t c = 0; c < 3; ++c) n = n + (*found.triangle)[c].normal * found.share[c], at = at + (*found.triangle)[c].at * found.share[c];
      if (straight && std::abs(away[k]) > 1e-9 * tree_->nodes[0].wide) n = (p - at) * (away[k] < 0 ? -1 : 1);
      const double long_ = std::sqrt(dot(n, n));
      for (std::size_t c = 0; c < 3; ++c) out[3 * k + c] = long_ > 1e-30 ? n[c] / long_ : 0;
    }
  });
}

}  // namespace palladion::eval
