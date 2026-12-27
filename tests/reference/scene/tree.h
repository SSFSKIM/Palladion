// What a ray meets: every triangle of a scene at one instant, in world coordinates and binary64.
#pragma once
#include <cstdint>
#include <limits>
#include <vector>

#include "vec.h"

namespace palladion::reference::scene {

struct Ray {
  Vec from, along;  // `along` need not be unit: distances count in its length
};

struct Triangle {
  Vec a, b, c;
  std::uint32_t node = 0, index = 0;  // whose, by the package's node, and which of its triangles
};

/// Where a ray meets a triangle: its distance, and the weights of the corners b and c. Or a face that a stage's cutter left.
struct Meeting {
  double at = std::numeric_limits<double>::infinity();
  const Triangle* triangle = nullptr;
  std::uint32_t body = 0;  // of a stage
  double b = 0, c = 0;
  std::uint8_t none = 0;  // which weights are nothing, where the ray meets an edge: bit 0 for a's, 1 for b's, 2 for c's
  int cutter = -1;  // of a stage, and then no triangle; where in the world the face is met, and its normal towards the cutter
  Vec on, normal;
};

class Tree {
 public:
  Tree() = default;
  explicit Tree(std::vector<Triangle> triangles);
  const std::vector<Triangle>& triangles() const { return triangles_; }
  Vec low() const { return low_; }
  Vec high() const { return high_; }

  /// Calls `met(Meeting, double& reach)` for every triangle the ray meets in (0, reach), in no order; `met` may bring
  /// `reach` nearer. An edge belongs to both its triangles, so nothing passes between them.
  template <class F>
  void walk(const Ray& ray, double reach, F&& met) const;

 private:
  using Four = double __attribute__((vector_size(32)));
  struct Node {
    Four low[3], high[3];
    std::int32_t child[4];  // an inner node, or ~the first of `count` triangles
    std::uint8_t count[4];  // 0 for an inner node
  };
  std::int32_t build(std::uint32_t first, std::uint32_t last, std::vector<struct Box>& boxes, std::vector<std::uint32_t>& order);
  std::vector<Triangle> triangles_;
  std::vector<Node> nodes_;
  double size_ = 0;  // the largest coordinate
  Vec low_, high_;
};

template <class F>
void Tree::walk(const Ray& ray, double reach, F&& met) const {
  if (nodes_.empty()) return;
  const Vec &o = ray.from, &d = ray.along;
  // The triangle test is Woop, Benthin and Wald's (2013): the ray along z after a shear, edges tested in the plane.
  const Vec m{std::fabs(d.x), std::fabs(d.y), std::fabs(d.z)};
  const int kz = m.x > m.y ? (m.x > m.z ? 0 : 2) : (m.y > m.z ? 1 : 2);
  int kx = (kz + 1) % 3, ky = (kx + 1) % 3;
  if (d[kz] < 0) std::swap(kx, ky);
  const double sx = d[kx] / d[kz], sy = d[ky] / d[kz], sz = 1 / d[kz];

  double inverse[3];
  for (int k = 0; k < 3; ++k) inverse[k] = 1 / (std::fabs(d[k]) < 1e-300 ? std::copysign(1e-300, d[k]) : d[k]);
  std::int32_t stack[256];
  double near_of[256];
  int depth = 0;
  stack[0] = 0, near_of[0] = 0, depth = 1;
  while (depth) {
    --depth;
    if (near_of[depth] > reach) continue;
    const Node& node = nodes_[std::size_t(stack[depth])];
    Four near{0, 0, 0, 0}, far{reach, reach, reach, reach};
    for (int k = 0; k < 3; ++k) {
      const Four a = (node.low[k] - o[k]) * inverse[k], b = (node.high[k] - o[k]) * inverse[k];
      const Four lo = a < b ? a : b, hi = (a < b ? b : a) * (1 + 0x1p-50);
      near = lo > near ? lo : near, far = hi < far ? hi : far;
    }
    int found[4], n = 0;
    for (int i = 0; i < 4; ++i)
      if (near[i] <= far[i]) {
        int j = n++;
        for (; j && near[found[j - 1]] < near[i]; --j) found[j] = found[j - 1];
        found[j] = i;
      }
    // Leaves at once, nearest first; inner nodes onto the stack, the nearest on top.
    for (int j = n - 1; j >= 0; --j) {
      const int i = found[j];
      for (int k = 0; k < node.count[i]; ++k) {
        const Triangle& t = triangles_[std::size_t(~node.child[i]) + std::size_t(k)];
        const Vec a = t.a - o, b = t.b - o, c = t.c - o;
        const double ax = a[kx] - sx * a[kz], ay = a[ky] - sy * a[kz], bx = b[kx] - sx * b[kz], by = b[ky] - sy * b[kz],
                     cx = c[kx] - sx * c[kz], cy = c[ky] - sy * c[kz];
        // A sign that rounding may have made counts as none: a ray through a corner else may miss all that meet there. The two
        // triangles of an edge find the same, p and q the other way round.
        const auto edge = [](double p, double q) { return std::fabs(p - q) > 0x1p-51 * std::fabs(p + q) ? p - q : 0; };
        const double u = edge(cx * by, cy * bx), v = edge(ax * cy, ay * cx), w = edge(bx * ay, by * ax);
        if ((u < 0 || v < 0 || w < 0) && (u > 0 || v > 0 || w > 0)) continue;
        const double det = u + v + w;
        if (det == 0) continue;
        const double at = (u * a[kz] + v * b[kz] + w * c[kz]) * sz / det;
        if (at > 0 && at < reach) met(Meeting{at, &t, 0, v / det, w / det, std::uint8_t((u == 0) | (v == 0) << 1 | (w == 0) << 2)}, reach);
      }
    }
    for (int j = 0; j < n; ++j)
      if (!node.count[found[j]] && node.child[found[j]] >= 0) stack[depth] = node.child[found[j]], near_of[depth++] = near[found[j]];
  }
}

}  // namespace palladion::reference::scene
