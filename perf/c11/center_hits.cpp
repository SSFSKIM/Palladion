// Independent CPU visibility sample, not the renderer's fill rules or an image oracle.
// Input: native doubles, three (x, y, depth) vertices per triangle. x/depth and
// y/depth span [-1,1]. Output: native uint32 triangle IDs, 1-based, 0 for sky.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

struct Point {
  double x, y, z;
};
using Triangle = std::array<Point, 3>;
static_assert(sizeof(Triangle) == 9 * sizeof(double));

double edge(Point a, Point b, Point p) {
  return (b.x-a.x)*(p.y-a.y) - (b.y-a.y)*(p.x-a.x);
}

int main(int argc, char** argv) {
  if (argc != 4) return 1;
  const int w = std::atoi(argv[1]), h = std::atoi(argv[2]);
  const double near = std::atof(argv[3]);
  if (w < 1 || h < 1 || w > 4096 || h > 4096 || !(near > 0)) return 1;
  std::vector<double> depth(w*h);
  std::vector<std::uint32_t> hits(w*h);
  Triangle tri;
  std::uint32_t id = 0;
  while (auto bytes = std::fread(&tri, 1, sizeof(tri), stdin)) {
    if (bytes != sizeof(tri)) return 1;
    ++id;
    // Clip to positive depth before computing screen bounds.
    Point poly[4];
    int n = 0;
    Point p = tri.back();
    for (Point q : tri) {
      if ((p.z >= near) != (q.z >= near)) {
        double t = (near-p.z)/(q.z-p.z);
        poly[n++] = {p.x+t*(q.x-p.x), p.y+t*(q.y-p.y), near};
      }
      if (q.z >= near) poly[n++] = q;
      p = q;
    }
    for (int i = 0; i < n; ++i) {
      auto& a = poly[i];
      a = {(1+a.x/a.z)*w/2, (1-a.y/a.z)*h/2, 1/a.z};
    }
    for (int i = 2; i < n; ++i) {
      Point a = poly[0], b = poly[i-1], c = poly[i];
      double area = edge(a, b, c);
      if (area == 0) continue;
      if (area < 0) {
        std::swap(b, c);
        area = -area;
      }
      int left = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}))));
      int right = std::min(w, int(std::ceil(std::max({a.x, b.x, c.x}))));
      int top = std::max(0, int(std::floor(std::min({a.y, b.y, c.y}))));
      int bottom = std::min(h, int(std::ceil(std::max({a.y, b.y, c.y}))));
      for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
          Point s{x+.5, y+.5, 0};
          const double u = edge(b, c, s), v = edge(c, a, s), t = edge(a, b, s);
          if (u < 0 || v < 0 || t < 0) continue;
          const double inv = (u*a.z + v*b.z + t*c.z)/area;
          const int k = y*w+x;
          if (inv > depth[k]) {
            depth[k] = inv;
            hits[k] = id;
          }
        }
      }
    }
  }
  if (std::ferror(stdin)) return 1;
  return std::fwrite(hits.data(), sizeof(hits[0]), hits.size(), stdout) == hits.size() ? 0 : 1;
}
