// tier0n-fxp-abut (spikes/tier0n/fxp): the lead's two-class fixture (common/src/abut_classes.cpp) run through
// production's builder and through the fixed-point rule (FXP) at the grid bits given, plus a far-edge fan:
// triangles sharing edges that run from the frame's centre to points 1e5, 1e9 and 1e30 px away.
// usage: tier0n-fxp-abut [F...]   (default: 0 8; 0 is production)
//
// The lead's original comment follows.
// tier0n-abut-classes: does a straight edge shared by a resident path (class a: local float32 coordinates,
// transformed and flattened by the renderer) and a CPU-generated polyline (class b: entering after
// flattening) partition its samples? A jittered triangle mesh over most of the frame, every triangle its own
// translucent draw (alpha 0.5), the two classes alternating, so a sample covered by neither triangle reads
// below 0.5 and one covered by both above it. Production's builder and CPU mirror at 1080p (hybrid64; the GPU
// candidate G1 computes the same function bit for bit). Printed per variant: interior pixels whose overlay
// alpha is not exactly 0.5, out of the interior pixels checked.
#include <cmath>
#include <cstdlib>
#include <string>
#include <cstdio>
#include <deque>
#include <random>
#include <vector>

#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"
#include "tier0n/fxp.h"

using namespace palladion;
using namespace palladion::render::tier0;
using curve::Affine;
using curve::Path;
using curve::Point;

namespace {

constexpr int NX = 96, NY = 54;  // quads; two triangles each
constexpr float kStep = 10.f;    // local units

struct Mesh {
  std::vector<Point> v;  // (NX+1) x (NY+1) vertices, local float32
  Point at(int i, int j) const { return v[size_t(j) * (NX + 1) + i]; }
};

Mesh mesh() {
  std::mt19937 rng(20261210);
  std::uniform_real_distribution<float> jit(-3.f, 3.f);
  Mesh m;
  for (int j = 0; j <= NY; ++j)
    for (int i = 0; i <= NX; ++i) {
      bool edge = i == 0 || j == 0 || i == NX || j == NY;
      m.v.push_back({i * kStep + (edge ? 0.f : jit(rng)) + 0.37f, j * kStep + (edge ? 0.f : jit(rng)) + 0.21f});
    }
  return m;
}

int g_bits = 0;  // 0: production's builder; else the fixed-point rule's grid bits

void build_strips(const DisplayList& dl, ThreadPool& pool, StripBuffer& sb) {
  if (g_bits) {
    tier0n::fxp::FxpBuilder b(pool);
    b.build(dl, Config{}, sb, g_bits, std::getenv("TIER0N_FXP_FLOAT") != nullptr);
  } else {
    StripBuilder b(pool);
    b.build(dl, Config{}, sb);
  }
}

enum class B { SameTransform, CpuBinary64, OtherComposition, StraightCubic };

struct Count {
  long checked = 0, below = 0, above = 0;
  double worst = 0;
};

Count run(const Mesh& m, const Affine& T, const Affine& T3, B mode) {
  std::deque<Path> paths;
  DisplayList dl;
  dl.width = 1920;
  dl.height = 1080;
  auto dev64 = [&](Point p) {  // a generator's own transform: binary64, rounded once to float32
    return Point{float(double(T.a) * p.x + double(T.c) * p.y + double(T.e)),
                 float(double(T.b) * p.x + double(T.d) * p.y + double(T.f))};
  };
  for (int j = 0; j < NY; ++j)
    for (int i = 0; i < NX; ++i)
      for (int t = 0; t < 2; ++t) {
        Point a = m.at(i, j), b = m.at(i + 1, j), c = m.at(i + 1, j + 1), d = m.at(i, j + 1);
        Point tri[3] = {a, b, c};
        if (t) tri[1] = c, tri[2] = d;
        const bool cls_b = ((i + j + t) & 1) != 0;
        Path& p = paths.emplace_back();
        Affine tr = T;
        if (!cls_b || mode == B::SameTransform) {
          p.move_to(tri[0]).line_to(tri[1]).line_to(tri[2]).close();
        } else if (mode == B::CpuBinary64) {
          p.move_to(dev64(tri[0])).line_to(dev64(tri[1])).line_to(dev64(tri[2])).close();
          tr = Affine{};
        } else if (mode == B::OtherComposition) {
          p.move_to(tri[0]).line_to(tri[1]).line_to(tri[2]).close();
          tr = T3;
        } else {  // each edge of a class-a... here class b keeps lines; class a below takes straight cubics
          p.move_to(tri[0]).line_to(tri[1]).line_to(tri[2]).close();
        }
        if (mode == B::StraightCubic && !cls_b) {  // class a writes its edges as straight cubics, uneven controls
          p = Path{};
          p.move_to(tri[0]);
          for (int e = 0; e < 3; ++e) {
            Point s = tri[e], f = tri[(e + 1) % 3];
            Point c1{s.x + 0.2f * (f.x - s.x), s.y + 0.2f * (f.y - s.y)}, c2{s.x + 0.9f * (f.x - s.x), s.y + 0.9f * (f.y - s.y)};
            p.cubic_to(c1, c2, f);
          }
          p.close();
        }
        dl.draws.push_back(Draw{&p, tr, {0.5f, 0.5f, 0.5f, 0.5f}, FillRule::NonZero, uint32_t(dl.draws.size() + 1)});
      }
  ThreadPool pool(0);
  StripBuffer sb;
  build_strips(dl, pool, sb);
  Overlay o;
  resolve(sb, pool, o);
  // Interior: pixels whose centre maps (through the inverse of T) at least 4 units inside the mesh's outline.
  const double det = double(T.a) * T.d - double(T.b) * T.c;
  Count r;
  for (int y = 0; y < dl.height; ++y)
    for (int x = 0; x < dl.width; ++x) {
      const double px = x + 0.5 - T.e, py = y + 0.5 - T.f;
      const double lx = (T.d * px - T.c * py) / det, ly = (-T.b * px + T.a * py) / det;
      if (lx < 4.4 || ly < 4.2 || lx > NX * kStep - 3.6 || ly > NY * kStep - 3.8) continue;
      const float al = o.rgba[4 * (size_t(y) * dl.width + x) + 3];
      ++r.checked;
      if (al < 0.5f) ++r.below;
      if (al > 0.5f) ++r.above;
      r.worst = std::max(r.worst, std::fabs(double(al) - 0.5) * 255.0);
    }
  return r;
}

void print(const char* name, const Count& r) {
  std::printf("%-66s checked %7ld  below 0.5: %5ld  above 0.5: %5ld  worst %.2f codes\n", name, r.checked, r.below,
              r.above, r.worst);
}

}  // namespace

// Far edges: a fan of 48 translucent triangles around the frame's centre, whose shared edges run from the
// centre to points `far` px away (one fan per distance); every interior pixel of the frame must read 0.5.
Count far_fan(double far, Overlay* keep = nullptr, bool colours = false) {
  std::deque<Path> paths;
  DisplayList dl;
  dl.width = 1920;
  dl.height = 1080;
  const double cx = 960.37, cy = 540.21;
  const int n = 48;
  std::vector<Point> rim;
  for (int i = 0; i < n; ++i) {
    const double a = 2 * M_PI * (i + 0.31) / n;
    rim.push_back({float(cx + far * std::cos(a)), float(cy + far * std::sin(a))});
  }
  const Point c{float(cx), float(cy)};
  for (int i = 0; i < n; ++i) {
    Path& p = paths.emplace_back();
    p.move_to(c).line_to(rim[size_t(i)]).line_to(rim[size_t((i + 1) % n)]).close();
    const float g = colours ? float(i) / float(n) : 0.5f;
    dl.draws.push_back(Draw{&p, Affine{}, {0.5f * g, 0.5f, 0.5f * (1 - g), 0.5f}, FillRule::NonZero, uint32_t(i + 1)});
  }
  ThreadPool pool(0);
  StripBuffer sb;
  build_strips(dl, pool, sb);
  Overlay o;
  resolve(sb, pool, o);
  if (keep) *keep = o;
  Count r;
  for (int y = 0; y < dl.height; ++y)
    for (int x = 0; x < dl.width; ++x) {
      if (std::hypot(x + 0.5 - cx, y + 0.5 - cy) < 3.0) continue;  // the centre, where all 48 edges meet
      const float al = o.rgba[4 * (size_t(y) * dl.width + x) + 3];
      ++r.checked;
      if (al < 0.5f) ++r.below;
      if (al > 0.5f) ++r.above;
      r.worst = std::max(r.worst, std::fabs(double(al) - 0.5) * 255.0);
    }
  return r;
}

int main(int argc, char** argv) {
  std::vector<int> bits;
  for (int i = 1; i < argc; ++i) bits.push_back(std::atoi(argv[i]));
  if (bits.empty()) bits = {0, 8};
  for (int b : bits) {
  g_bits = b;
  std::printf("== %s\n", b ? ("fixed-point rule, grid 2^-" + std::to_string(b) + " px").c_str() : "production (binary64 rule)");
  const Mesh m = mesh();
  const double ang = 7.0 * M_PI / 180.0;
  const float k = 1.73f, c = float(std::cos(ang)) * k, s = float(std::sin(ang)) * k;
  const Affine T{c, s, -s, c, 211.37f, 63.71f};
  // The same mathematical map rounded once from binary64 (cos(a) k) instead of twice (cos(a), then times k).
  const float c3 = float(std::cos(ang) * double(k)), s3 = float(std::sin(ang) * double(k));
  const Affine T3{c3, s3, -s3, c3, 211.37f, 63.71f};
  std::printf("T3 equals T bit for bit: %s\n", T3 == T ? "yes" : "no");
  print("1. class b as local Line paths through the renderer's transform", run(m, T, T3, B::SameTransform));
  print("2. class b transformed by its generator in binary64 (identity draw)", run(m, T, T3, B::CpuBinary64));
  print("3. class b under the same map rounded once from binary64", run(m, T, T3, B::OtherComposition));
  print("4. class a edges as straight cubics with uneven controls", run(m, T, T3, B::StraightCubic));
  for (double far : {1e5, 1e9, 1e30}) {
    char name[96];
    std::snprintf(name, sizeof name, "far fan: 48 triangles sharing edges %g px long", far);
    print(name, far_fan(far));
  }
  }
  // Where the far edges land: the same fans with a colour per triangle, production against the fixed-point rule.
  for (double far : {1e5, 1e9, 1e30}) {
    Overlay a, b;
    g_bits = 0;
    far_fan(far, &a, true);
    g_bits = 8;
    far_fan(far, &b, true);
    long n = 0;
    int worst = 0;
    for (size_t i = 0; i < a.rgba.size(); ++i) {
      int d = std::abs(int(std::floor(a.rgba[i] * 255.f + 0.5f)) - int(std::floor(b.rgba[i] * 255.f + 0.5f)));
      n += d > 0;
      worst = std::max(worst, d);
    }
    std::printf("far fan %g px, a colour per triangle: production vs grid 2^-8: %ld channel values differ, worst %d codes\n",
                far, n, worst);
  }
  return 0;
}
