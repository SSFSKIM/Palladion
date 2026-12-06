// selftest [--faxis <F-axis.pdl> ...]
// Checks that convince us the reference is right. Each check prints PASS/FAIL with its numbers.
#include <cstdarg>
#include <random>

#include "engine.hpp"
using namespace ref;

static int g_fail = 0;
static void check(bool ok, const char* fmt, ...) {
  va_list ap; va_start(ap, fmt);
  printf("%s  ", ok ? "PASS" : "FAIL");
  vprintf(fmt, ap); printf("\n");
  va_end(ap);
  if (!ok) g_fail++;
}

// ---- in-memory display list builder
struct B {
  pdl::DisplayList d;
  B(float w, float h, uint8_t bg = 0) {
    d.width = w; d.height = h; d.frame_count = 1; d.fps = 60; d.n_groups = 1;
    d.background[0] = d.background[1] = d.background[2] = bg; d.background[3] = 255;
    d.groups.push_back({pdl::Affine{}, 1.f});
  }
  uint32_t path(const std::vector<uint8_t>& v, const std::vector<std::array<float, 2>>& p) {
    pdl::Path P{uint32_t(d.verbs.size()), uint32_t(v.size()), uint32_t(d.points.size() / 2), uint32_t(p.size()), {0, 0, 0, 0}};
    d.verbs.insert(d.verbs.end(), v.begin(), v.end());
    for (auto& q : p) { d.points.push_back(q[0]); d.points.push_back(q[1]); }
    d.paths.push_back(P);
    return uint32_t(d.paths.size() - 1);
  }
  uint32_t poly(const std::vector<std::array<float, 2>>& p) {
    std::vector<uint8_t> v{pdl::MoveTo};
    for (size_t i = 1; i < p.size(); ++i) v.push_back(pdl::LineTo);
    v.push_back(pdl::Close);
    return path(v, p);
  }
  uint32_t rect(float x0, float y0, float x1, float y1) { return poly({{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}); }
  uint32_t solid(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    pdl::Paint p{}; p.kind = pdl::Solid; p.rgba[0] = r; p.rgba[1] = g; p.rgba[2] = b; p.rgba[3] = a;
    d.paints.push_back(p);
    return uint32_t(d.paints.size() - 1);
  }
  int draw(uint32_t path, uint32_t paint, float opacity = 1, uint32_t rule = 0, pdl::Affine local = {}) {
    pdl::Node n{}; n.type = pdl::Draw; n.path = path; n.paint = paint; n.fill_rule = rule; n.local = local; n.opacity = opacity;
    d.nodes.push_back(n);
    return int(d.nodes.size() - 1);
  }
  int push(float opacity, uint32_t filter = 0, float sigma = 0, uint32_t clip = pdl::kNoClip) {
    pdl::Node n{}; n.type = pdl::PushLayer; n.layer_opacity = opacity; n.filter = filter; n.sigma = sigma; n.clip_path = clip;
    d.nodes.push_back(n);
    return int(d.nodes.size() - 1);
  }
  void pop() { pdl::Node n{}; n.type = pdl::PopLayer; d.nodes.push_back(n); }
};

struct Out { int W, H; std::vector<float> px, b4; };
static Out render(const pdl::DisplayList& dl, double s = 1, Mode mode = Mode::Sampled, int layer_node = -1) {
  Scene sc(dl);
  Frame F(dl, sc, 0, s, mode);
  Renderer R{F, layer_node >= 0, {}};
  int L = layer_node >= 0 ? sc.layer_of_node[layer_node] : 0;
  auto img = R.resolve(L, F.frame_rect());
  Out o{F.W, F.H, to_rect(img.get(), F.frame_rect()), {}};
  if (layer_node >= 0) o.b4 = to_rect(img.get(), F.frame_rect(), 4, true);
  return o;
}
static float px(const Out& o, int i, int j, int c) { return o.px[(size_t(j) * o.W + i) * 4 + c]; }

// Exact cubic area contribution 1/2 \int (x y' - y x') dt by 5-point Gauss-Legendre (integrand degree 5).
static double cubic_area(const double P[4][2]) {
  static const double gx[5] = {-0.9061798459386640, -0.5384693101056831, 0, 0.5384693101056831, 0.9061798459386640};
  static const double gw[5] = {0.2369268850561891, 0.4786286704993665, 0.5688888888888889, 0.4786286704993665, 0.2369268850561891};
  double a = 0;
  for (int q = 0; q < 5; ++q) {
    double t = 0.5 * (gx[q] + 1), u = 1 - t, xy[2], d[2];
    for (int c = 0; c < 2; ++c) {
      xy[c] = u * u * u * P[0][c] + 3 * u * u * t * P[1][c] + 3 * u * t * t * P[2][c] + t * t * t * P[3][c];
      d[c] = 3 * u * u * (P[1][c] - P[0][c]) + 6 * u * t * (P[2][c] - P[1][c]) + 3 * t * t * (P[3][c] - P[2][c]);
    }
    a += 0.5 * gw[q] * 0.5 * (xy[0] * d[1] - xy[1] * d[0]);
  }
  return a;
}

int main(int argc, char** argv) {
  printf("reference: 256 samples/pixel (S1_SX_R256/S1_SY_R256), flatten tolerance %g px, %d threads\n", kTolPx, nthreads());

  // 1. Half-plane at known sub-pixel offsets: vertical and horizontal edges err < 1/256.
  {
    double worst_v = 0, worst_h = 0, worst_other = 0;
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> U(0, 1);
    for (int n = 0; n < 400; ++n) {
      double t = n < 256 ? n / 256.0 + 1e-7 : U(rng);
      B b(24, 24);
      uint32_t w = b.solid(255, 255, 255);
      b.draw(b.rect(float(10 + t), 0, 24, 24), w);
      b.draw(b.rect(0, float(20 + t), 8, 24), w);
      Out o = render(b.d);
      worst_v = std::max(worst_v, std::fabs(double(px(o, 10, 5, 0)) - (11.0 - double(float(10 + t)))));
      worst_h = std::max(worst_h, std::fabs(double(px(o, 3, 20, 0)) - (21.0 - double(float(20 + t)))));
      for (int i = 0; i < 24; ++i) if (i != 10) worst_other = std::max(worst_other, double(std::fabs(px(o, i, 5, 0) - (i > 10 ? 1 : 0))));
    }
    check(worst_v < 1.0 / 256 && worst_h < 1.0 / 256 && worst_other == 0,
          "half-plane: max |coverage error| vertical edge %.6f, horizontal edge %.6f (bound 1/256 = %.6f); off-edge pixels exact", worst_v, worst_h, 1.0 / 256);
    // informational: slanted edges vs the exact winding integral
    double worst_s = 0, sum_s2 = 0; size_t ns = 0;
    for (int n = 0; n < 60; ++n) {
      double ang = 0.05 + n * 0.025, c = std::cos(ang), s = std::sin(ang);
      B b(40, 40);
      b.draw(b.poly({{20, 20}, {float(20 + 100 * c), float(20 + 100 * s)}, {float(20 + 100 * c - 100 * s), float(20 + 100 * s + 100 * c)}}), b.solid(255, 255, 255));
      Out o = render(b.d);
      Scene sc(b.d); Frame F(b.d, sc, 0, 1, Mode::Exact);
      std::vector<double> wi; IRect R{0, 0, 40, 40};
      winding_integral(F.dp[0], R, wi);
      for (int j = 0; j < 40; ++j) for (int i = 0; i < 40; ++i) {
        if (std::abs(i - 20) <= 3 && std::abs(j - 20) <= 3) continue;  // apex region (two edges per pixel)
        double e = std::fabs(px(o, i, j, 0) - std::fabs(wi[j * 40 + i]));
        worst_s = std::max(worst_s, e); sum_s2 += e * e; ns += std::fabs(wi[j * 40 + i]) > 0 && std::fabs(wi[j * 40 + i]) < 1;
      }
    }
    printf("INFO  slanted single edges (60 angles 2.9..87 deg, apex excluded): max |256-sample coverage - exact area| = %.5f (= %.2f/256), rms over %zu edge pixels %.2f/256\n",
           worst_s, worst_s * 256, ns, std::sqrt(sum_s2 / std::max<size_t>(ns, 1)) * 256);
  }

  // 2. Disc area: cubic circle of radius 100 px at a fractional centre.
  {
    double r = 100, cx = 150.37, cy = 149.81, k = 0.5522847498 * r;
    B b(300, 300);
    std::vector<std::array<float, 2>> p{{float(cx + r), float(cy)},
      {float(cx + r), float(cy + k)}, {float(cx + k), float(cy + r)}, {float(cx), float(cy + r)},
      {float(cx - k), float(cy + r)}, {float(cx - r), float(cy + k)}, {float(cx - r), float(cy)},
      {float(cx - r), float(cy - k)}, {float(cx - k), float(cy - r)}, {float(cx), float(cy - r)},
      {float(cx + k), float(cy - r)}, {float(cx + r), float(cy - k)}, {float(cx + r), float(cy)}};
    uint32_t pa = b.path({pdl::MoveTo, pdl::CubicTo, pdl::CubicTo, pdl::CubicTo, pdl::CubicTo, pdl::Close}, p);
    b.draw(pa, b.solid(255, 255, 255));
    Out o = render(b.d);
    double sum = 0; for (int j = 0; j < o.H; ++j) for (int i = 0; i < o.W; ++i) sum += px(o, i, j, 0);
    double bez = 0;
    for (int s = 0; s < 4; ++s) { double P[4][2]; for (int q = 0; q < 4; ++q) { P[q][0] = p[s * 3 + q][0]; P[q][1] = p[s * 3 + q][1]; } bez += cubic_area(P); }
    Scene sc(b.d); Frame F(b.d, sc, 0, 1, Mode::Exact);
    std::vector<double> wi; winding_integral(F.dp[0], F.frame_rect(), wi);
    double flat = 0; for (double v : wi) flat += v;
    flat = std::fabs(flat);
    double pir2 = M_PI * r * r;
    check(std::fabs(sum - bez) / bez < 2e-5,
          "disc r=100: 256-sample area %.4f, exact Bezier area %.4f (rel %.2e), exact flattened-polygon area %.4f (rel %.2e), pi r^2 %.4f (rel %.2e; the cubic arc approximation itself is +%.2e)",
          sum, bez, (sum - bez) / bez, flat, (flat - bez) / bez, pir2, (sum - pir2) / pir2, (bez - pir2) / pir2);
    // polygonal disc, exact area known in closed form
    int N = 2000;
    std::vector<std::array<float, 2>> q;
    for (int i = 0; i < N; ++i) q.push_back({float(cx + r * std::cos(2 * M_PI * i / N)), float(cy + r * std::sin(2 * M_PI * i / N))});
    B b2(300, 300); b2.draw(b2.poly(q), b2.solid(255, 255, 255));
    Out o2 = render(b2.d);
    double s2 = 0; for (int j = 0; j < o2.H; ++j) for (int i = 0; i < o2.W; ++i) s2 += px(o2, i, j, 0);
    double shoe = 0; for (int i = 0; i < N; ++i) { auto& a = q[i]; auto& c = q[(i + 1) % N]; shoe += 0.5 * (double(a[0]) * c[1] - double(c[0]) * a[1]); }
    check(std::fabs(s2 - shoe) / shoe < 2e-5, "2000-gon r=100: 256-sample area %.4f vs shoelace %.4f (rel %.2e)", s2, shoe, (s2 - shoe) / shoe);
  }

  // 3. Abutting shapes partition samples exactly: rotated rectangles sharing an edge, and two
  //    shapes sharing a cubic boundary given in opposite directions.
  {
    double ang = 0.3137, c = std::cos(ang), s = std::sin(ang);
    auto R = [&](double u, double v) { return std::array<float, 2>{float(40.21 + u * c - v * s), float(20.67 + u * s + v * c)}; };
    for (int variant = 0; variant < 2; ++variant) {
      B b(160, 160);
      uint32_t w = b.solid(255, 255, 255);
      uint32_t pA, pB, pU;
      if (variant == 0) {
        pA = b.poly({R(0, 0), R(55.3, 0), R(55.3, 90), R(0, 90)});
        pB = b.poly({R(55.3, 0), R(100, 0), R(100, 90), R(55.3, 90)});
        pU = b.poly({R(0, 0), R(100, 0), R(100, 90), R(0, 90)});
      } else {
        auto c0 = R(50, 0), c1 = R(80, 30), c2 = R(20, 60), c3 = R(50, 90);
        pA = b.path({pdl::MoveTo, pdl::LineTo, pdl::CubicTo, pdl::LineTo, pdl::Close}, {R(0, 0), c0, c1, c2, c3, R(0, 90)});
        pB = b.path({pdl::MoveTo, pdl::LineTo, pdl::LineTo, pdl::LineTo, pdl::CubicTo, pdl::Close}, {c0, R(100, 0), R(100, 90), c3, c2, c1, c0});
        pU = b.poly({R(0, 0), R(100, 0), R(100, 90), R(0, 90)});
      }
      B bA = b, bB = b, bAB = b, bU = b;
      bA.draw(pA, w); bB.draw(pB, w); bAB.draw(pA, w); bAB.draw(pB, w); bU.draw(pU, w);
      Out oA = render(bA.d), oB = render(bB.d), oAB = render(bAB.d), oU = render(bU.d);
      Scene sc(bU.d); Frame F(bU.d, sc, 0, 1, Mode::Exact);
      std::vector<double> wi; winding_integral(F.dp[0], F.frame_rect(), wi);
      double maxsum = 0, maxint = 0; int interior = 0, seam = 0;
      for (int j = 0; j < oA.H; ++j) for (int i = 0; i < oA.W; ++i) {
        double a = px(oA, i, j, 0), bb = px(oB, i, j, 0);
        maxsum = std::max(maxsum, std::fabs(a + bb - px(oU, i, j, 0)));
        maxsum = std::max(maxsum, std::fabs(double(px(oAB, i, j, 0)) - px(oU, i, j, 0)));
        if (std::fabs(wi[j * oA.W + i]) > 1 - 1e-9) { interior++; maxint = std::max(maxint, 1.0 - px(oAB, i, j, 0)); if (a > 0 && bb > 0) seam++; }
      }
      check(maxsum == 0 && maxint == 0,
            "abutting %s: cov(A)+cov(B) == cov(A u B) and A-then-B == union on every pixel (max diff %.3g); %d interior pixels (%d on the seam) read exactly 1.0 (max shortfall %.3g)",
            variant == 0 ? "rotated rectangles" : "shapes with a shared reversed cubic", maxsum, interior, seam, maxint);
    }
  }

  // 3b. The exact band-area method (exact_coverage, exact_render, exact clips) against two
  //     independent computations: the signed winding integral (valid for winding in {0,1}) and
  //     the 256-sample point-in-polygon totals, incl. self-intersecting and opposite-orientation paths.
  {
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> U(0, 1);
    double worst_wi = 0;
    for (int n = 0; n < 40; ++n) {  // random star-shaped polygons (winding 0/1), either orientation
      B b(80, 80);
      std::vector<std::array<float, 2>> q;
      int m = 3 + n % 9; bool cw = n % 2;
      for (int k = 0; k < m; ++k) { double t = 2 * M_PI * (cw ? m - k : k) / m + U(rng) * 0.5, r = 5 + U(rng) * 30; q.push_back({float(40.3 + r * std::cos(t)), float(39.8 + r * std::sin(t))}); }
      b.draw(b.poly(q), b.solid(255, 255, 255));
      Scene sc(b.d); Frame F(b.d, sc, 0, 1, Mode::Exact);
      std::vector<double> wi, ea; winding_integral(F.dp[0], F.frame_rect(), wi); exact_fill_area(F.dp[0], 0, F.frame_rect(), ea);
      double tot = 0; for (double v : wi) tot += v;
      for (size_t i = 0; i < wi.size(); ++i) worst_wi = std::max(worst_wi, std::fabs(ea[i] - (tot < 0 ? -wi[i] : wi[i])));
    }
    // pentagram nonzero/even-odd, a '!'-like path with opposite-orientation disjoint contours, overlapping same-orientation contours
    B b(120, 120);
    std::vector<std::array<float, 2>> star;
    for (int k = 0; k < 5; ++k) { double t = -M_PI / 2 + 4 * M_PI * k / 5; star.push_back({float(60.2 + 50 * std::cos(t)), float(60.7 + 50 * std::sin(t))}); }
    uint32_t ps = b.poly(star);
    uint32_t pbang = b.path({pdl::MoveTo, pdl::LineTo, pdl::LineTo, pdl::LineTo, pdl::Close, pdl::MoveTo, pdl::LineTo, pdl::LineTo, pdl::LineTo, pdl::Close},
                            {{10.3f, 10.1f}, {20.6f, 10.1f}, {20.6f, 70.4f}, {10.3f, 70.4f}, {10.3f, 80.2f}, {10.3f, 90.9f}, {20.6f, 90.9f}, {20.6f, 80.2f}});
    uint32_t pov = b.path({pdl::MoveTo, pdl::LineTo, pdl::LineTo, pdl::LineTo, pdl::Close, pdl::MoveTo, pdl::LineTo, pdl::LineTo, pdl::LineTo, pdl::Close},
                          {{30.1f, 30.2f}, {90.4f, 30.2f}, {90.4f, 90.3f}, {30.1f, 90.3f}, {50.5f, 50.6f}, {110.7f, 50.6f}, {110.7f, 110.9f}, {50.5f, 110.9f}});
    struct T { uint32_t path, rule; double want; const char* name; };
    // pentagram: nonzero fills the whole star; even-odd leaves the inner pentagon empty
    double R = 50, rin = R * std::cos(2 * M_PI / 5) / std::cos(M_PI / 5);
    double pent = 2.5 * rin * rin * std::sin(2 * M_PI / 5), star_nz = 5 * R * rin * std::sin(M_PI / 5);
    std::vector<T> tests{{ps, 0, star_nz, "pentagram nonzero"}, {ps, 1, star_nz - pent, "pentagram even-odd"},
                         {pbang, 0, 10.3 * 60.3 + 10.3 * 10.7, "opposite-orientation contours"},
                         {pov, 0, 60.3 * 60.1 + 60.2 * 60.3 - 39.9 * 39.7, "overlapping contours nonzero"}, {pov, 1, 60.3 * 60.1 + 60.2 * 60.3 - 2 * 39.9 * 39.7, "overlapping contours even-odd"}};
    double worst_a = 0, worst_s = 0;
    std::string detail;
    for (auto& t : tests) {
      B bt = b; bt.draw(t.path, bt.solid(255, 255, 255), 1, t.rule);
      Scene sc(bt.d); Frame F(bt.d, sc, 0, 1, Mode::Exact);
      std::vector<double> ea; exact_fill_area(F.dp[0], t.rule, F.frame_rect(), ea);
      double tot = 0; for (double v : ea) tot += v;
      Out o = render(bt.d);
      double ts = 0; for (int j = 0; j < o.H; ++j) for (int i = 0; i < o.W; ++i) ts += px(o, i, j, 0);
      double rel = std::fabs(tot - t.want) / t.want, rels = std::fabs(ts - tot) / tot;
      worst_a = std::max(worst_a, rel); worst_s = std::max(worst_s, rels);
      char buf[200]; snprintf(buf, sizeof buf, " %s %.3f/%.3f;", t.name, tot, t.want); detail += buf;
    }
    check(worst_wi < 1e-9 && worst_a < 2e-6 && worst_s < 1e-4,
          "exact band areas: vs signed winding integral on 40 random polygons max |diff| %.1e per pixel; vs closed-form areas max rel %.1e (%s); vs 256-sample totals max rel %.1e",
          worst_wi, worst_a, detail.c_str(), worst_s);
  }

  // 4. 50%-opacity white over black reads 128 +- 1 (sRGB-encoded blending, no linearisation);
  //    same through a draw opacity, a layer opacity and a group opacity.
  {
    B b(30, 10);
    b.draw(b.rect(0, 0, 10, 10), b.solid(255, 255, 255), 0.5f);
    b.draw(b.rect(10, 0, 20, 10), b.solid(255, 255, 255, 128));
    b.push(0.5f); b.draw(b.rect(20, 0, 30, 10), b.solid(255, 255, 255)); b.pop();
    Out o = render(b.d);
    int v0 = q8(px(o, 5, 5, 0)), v1 = q8(px(o, 15, 5, 0)), v2 = q8(px(o, 25, 5, 0));
    check(std::abs(v0 - 128) <= 1 && std::abs(v1 - 128) <= 1 && std::abs(v2 - 128) <= 1,
          "50%% white over black: draw opacity %d (%.6f), paint alpha 128 %d, layer opacity %d (linear-light blending would give 188)", v0, px(o, 5, 5, 0), v1, v2);
  }

  // 5. Gaussian blur of an impulse sums to 1 and matches the separable spec kernel.
  {
    for (double sigma : {0.8, 2.5, 7.3}) {
      B b(101, 101);
      b.push(1.f, pdl::Blur, float(sigma)); b.draw(b.rect(50, 50, 51, 51), b.solid(255, 255, 255)); b.pop();
      Out o = render(b.d);
      double sum = 0, maxk = 0;
      std::vector<double> k = gauss_kernel(sigma);
      int r = int(k.size() / 2);
      for (int j = 0; j < o.H; ++j) for (int i = 0; i < o.W; ++i) {
        double v = px(o, i, j, 0);  // red channel (white impulse on black)
        sum += v;
        double want = (std::abs(i - 50) <= r && std::abs(j - 50) <= r) ? k[i - 50 + r] * k[j - 50 + r] : 0;
        maxk = std::max(maxk, std::fabs(v - want));
      }
      check(std::fabs(sum - 1) < 1e-5 && maxk < 1e-7, "blur sigma %.1f px of an impulse: sum %.8f, max |pixel - k(x)k(y)| %.2e (radius %d)", sigma, sum, maxk, r);
    }
  }

  // 5b. Blur near the frame edge (transparent outside the image), drop shadow with integer offset
  //     composited under the content, and crops reproducing the full frame bit-exactly.
  {
    double sigma = 2.0;
    std::vector<double> k = gauss_kernel(sigma);
    int r = int(k.size() / 2);
    B b(60, 40);
    b.push(1.f, pdl::Blur, float(sigma)); b.draw(b.rect(1, 1, 2, 2), b.solid(255, 255, 255)); b.pop();
    int ls = b.push(1.f, pdl::DropShadow, float(sigma));
    b.d.nodes[ls].dx = 7; b.d.nodes[ls].dy = 3; b.d.nodes[ls].shadow_rgba[0] = 0; b.d.nodes[ls].shadow_rgba[1] = 255; b.d.nodes[ls].shadow_rgba[2] = 0; b.d.nodes[ls].shadow_rgba[3] = 128;
    b.draw(b.rect(30, 20, 31, 21), b.solid(255, 0, 0)); b.pop();
    Out o = render(b.d);
    double sum = 0, want = 0;
    for (int j = 0; j < 12; ++j) for (int i = 0; i < 12; ++i) sum += px(o, i, j, 0);
    for (int y = -r; y <= r; ++y) for (int x = -r; x <= r; ++x) if (1 + x >= 0 && 1 + y >= 0) want += k[x + r] * k[y + r];
    double sh_err = 0;
    for (int j = 10; j < 40; ++j) for (int i = 25; i < 60; ++i) {
      double a = (std::abs(i - 37) <= r && std::abs(j - 23) <= r) ? k[i - 37 + r] * k[j - 23 + r] : 0;
      double g = (i == 30 && j == 20) ? 0 : 128 / 255.0 * a;  // content pixel is opaque red
      sh_err = std::max(sh_err, std::fabs(px(o, i, j, 1) - g));
    }
    check(std::fabs(sum - want) < 1e-6 && sh_err < 1e-6 && q8(px(o, 30, 20, 0)) == 255,
          "blur at the frame corner sums to the in-frame kernel mass %.6f (got %.6f); drop shadow (dx,dy)=(7,3) matches the shifted kernel (max err %.2e)", want, sum, sh_err);
    Scene sc(b.d); Frame F(b.d, sc, 0, 1, Mode::Sampled);
    double cmax = 0;
    for (IRect cr : {IRect{0, 0, 5, 5}, IRect{33, 21, 41, 29}, IRect{20, 10, 60, 40}}) {
      Renderer R{F, false, {}};
      auto img = R.resolve(0, cr);
      std::vector<float> v = to_rect(img.get(), cr);
      for (int j = cr.y0; j < cr.y1; ++j) for (int i = cr.x0; i < cr.x1; ++i) for (int c = 0; c < 4; ++c)
        cmax = std::max(cmax, double(std::fabs(v[(size_t(j - cr.y0) * cr.w() + (i - cr.x0)) * 4 + c] - px(o, i, j, c))));
    }
    check(cmax == 0, "--crop regions reproduce the full-frame pixels exactly (max diff %.3g)", cmax);
  }

  // 5c. Gradients evaluated at pixel centres, premultiplied interpolation.
  {
    B b(100, 100);
    pdl::Paint lin{}; lin.kind = pdl::Linear; lin.geom[0] = 0; lin.geom[1] = 0; lin.geom[2] = 100; lin.geom[3] = 0;
    lin.stop_start = 0; lin.stop_count = 2;
    b.d.stops.push_back({0.f, {0, 0, 0, 255}}); b.d.stops.push_back({1.f, {255, 255, 255, 255}});
    b.d.paints.push_back(lin);
    pdl::Paint rad{}; rad.kind = pdl::Radial; rad.geom[0] = 50; rad.geom[1] = 50; rad.geom[2] = 40; rad.geom[3] = 50; rad.geom[4] = 50; rad.geom[5] = 0;
    rad.stop_start = 2; rad.stop_count = 2;
    b.d.stops.push_back({0.f, {255, 255, 255, 255}}); b.d.stops.push_back({1.f, {255, 255, 255, 0}});
    b.d.paints.push_back(rad);
    B b2 = b;
    b.draw(b.rect(0, 0, 100, 100), 0);
    b2.draw(b2.rect(0, 0, 100, 100), 1);
    Out o = render(b.d), o2 = render(b2.d);
    double el = 0, er = 0;
    for (int j = 0; j < 100; ++j) for (int i = 0; i < 100; ++i) {
      el = std::max(el, std::fabs(px(o, i, j, 0) - (i + 0.5) / 100));
      double t = std::min(1.0, std::hypot(i + 0.5 - 50, j + 0.5 - 50) / 40);
      er = std::max(er, std::fabs(px(o2, i, j, 0) - (1 - t)));  // premultiplied white fading to transparent
    }
    check(el < 1e-6 && er < 1e-6, "gradients: linear max err %.2e, concentric radial (premultiplied alpha ramp) max err %.2e", el, er);
  }

  // 6. --layer point samples: alpha at the 4 MSAA positions is the point test of the content.
  {
    B b(8, 8);
    int ln = b.push(0.75f, 0, 0, b.rect(0, 0, 8, 3.5f));
    b.draw(b.rect(2.4f, 1.2f, 6.6f, 6.4f), b.solid(255, 0, 0, 204));
    b.pop();
    Out o = render(b.d, 1, Mode::Sampled, ln);
    const double mx[4] = {0.375, 0.875, 0.125, 0.625}, my[4] = {0.125, 0.375, 0.625, 0.875};
    double worst = 0;
    for (int j = 0; j < 8; ++j) for (int i = 0; i < 8; ++i) for (int m = 0; m < 4; ++m) {
      double x = i + mx[m], y = j + my[m];
      bool in = x >= 2.4f && x < 6.6f && y >= 1.2f && y < 6.4f && y < 3.5f;
      worst = std::max(worst, std::fabs(o.b4[(j * 8 + i) * 4 + m] - (in ? 0.75 * 204 / 255.0 : 0)));
    }
    check(worst < 1e-6, "--layer b4: point-sampled layer alpha at the 4 MSAA positions (content x clip x opacity), max err %.2e", worst);
  }

  // 7. exact_render vs ref_render: random axis-aligned translucent rectangles (F-axis-like), and
  //    any F-axis files given with --faxis. Bound: n_edges(pixel) / 256 per channel.
  auto axis_compare = [&](const pdl::DisplayList& dl, double s, const char* label) {
    Out a = render(dl, s, Mode::Sampled), e = render(dl, s, Mode::Exact);
    Scene sc(dl); Frame F(dl, sc, 0, s, Mode::Exact);
    std::vector<int> ne(size_t(F.W) * F.H, 0);
    for (size_t n = 0; n < dl.nodes.size(); ++n) {
      if (dl.nodes[n].type != pdl::Draw) continue;
      for (const Edge& ed : F.dp[n].edges) {  // vertical edges; horizontal ones from their endpoints
        int i = int(std::floor(ed.xa));
        for (int j = std::max(0, int(std::floor(ed.ya))); j < std::min(F.H, int(std::ceil(ed.yb))); ++j)
          if (i >= 0 && i < F.W && ed.xa != i) ne[size_t(j) * F.W + i]++;
      }
      // horizontal edges: rect top/bottom at y crossing pixel rows over the rect's x span
      const DevPath& D = F.dp[n];
      for (double y : {D.by0, D.by1}) {
        int j = int(std::floor(y));
        if (j < 0 || j >= F.H || y == j) continue;
        for (int i = std::max(0, int(std::floor(D.bx0))); i < std::min(F.W, int(std::ceil(D.bx1))); ++i) ne[size_t(j) * F.W + i]++;
      }
    }
    // Rectangle corners strictly inside a pixel: there the error is a 2D count over a corner
    // region, which the N-rooks strata do not bound per edge; reported separately.
    std::vector<int> nc(size_t(F.W) * F.H, 0);
    for (size_t n = 0; n < dl.nodes.size(); ++n) {
      if (dl.nodes[n].type != pdl::Draw) continue;
      const DevPath& D = F.dp[n];
      for (double x : {D.bx0, D.bx1}) for (double y : {D.by0, D.by1}) {
        int i = int(std::floor(x)), j = int(std::floor(y));
        if (i >= 0 && i < F.W && j >= 0 && j < F.H && x != i && y != j) nc[size_t(j) * F.W + i]++;
      }
    }
    double worst_ratio = 0, worst = 0, worst_corner = 0; int over = 0; size_t pixels = 0, corners = 0, corner_over = 0;
    for (int j = 0; j < F.H; ++j) for (int i = 0; i < F.W; ++i) {
      size_t p = size_t(j) * F.W + i;
      double d = 0; for (int c = 0; c < 4; ++c) d = std::max(d, double(std::fabs(a.px[p * 4 + c] - e.px[p * 4 + c])));
      worst = std::max(worst, d);
      if (nc[p]) { corners++; worst_corner = std::max(worst_corner, d); if (d > ne[p] / 256.0 + 1e-6) corner_over++; continue; }
      if (ne[p]) { worst_ratio = std::max(worst_ratio, d * 256 / ne[p]); pixels++; }
      if (d > ne[p] / 256.0 + 1e-6) {
        over++;
        if (getenv("SELFTEST_VERBOSE")) printf("      pixel (%d,%d) n_edges %d diff %.5f (%.2f/256)\n", i, j, ne[p], d, d * 256);
      }
    }
    check(over == 0 && worst_corner < 4.0 / 256,
          "%s: exact vs 256-sample max |diff| %.5f (%.2f/256). Edge pixels without a corner: max diff/(n_edges/256) = %.3f over %zu pixels, %d exceed. "
          "Corner pixels: max diff %.2f/256 over %zu pixels, %zu above n_edges/256 (sanity bound 4/256)",
          label, worst, worst * 256, worst_ratio, pixels, over, worst_corner * 256, corners, corner_over);
  };
  {
    std::mt19937 rng(11);
    std::uniform_real_distribution<double> U(0, 1);
    B b(256, 192, 0);
    for (int n = 0; n < 60; ++n) {
      double x0 = U(rng) * 230, y0 = U(rng) * 170, w = 3 + U(rng) * 60, h = 3 + U(rng) * 60;
      b.draw(b.rect(float(x0), float(y0), float(std::min(256.0, x0 + w)), float(std::min(192.0, y0 + h))),
             b.solid(uint8_t(U(rng) * 255), uint8_t(U(rng) * 255), uint8_t(U(rng) * 255), uint8_t(100 + U(rng) * 155)));
    }
    axis_compare(b.d, 1, "synthetic 60 translucent rects, scale 1");
    axis_compare(b.d, 2, "synthetic 60 translucent rects, scale 2");
  }
  for (int a = 1; a + 1 < argc; ++a)
    if (std::string(argv[a]) == "--faxis") {
      pdl::DisplayList dl = pdl::load(argv[a + 1]);
      for (uint32_t f = 0; f < dl.frame_count; ++f) {
        for (double s : {1.0, 2.0}) {
          pdl::DisplayList one = dl;  // frame f as frame 0
          one.frame_count = 1;
          one.groups.assign(dl.groups.begin() + size_t(f) * dl.n_groups, dl.groups.begin() + size_t(f + 1) * dl.n_groups);
          std::string lab = std::string(argv[a + 1]) + " frame " + std::to_string(f) + " scale " + std::to_string(int(s));
          axis_compare(one, s, lab.c_str());
        }
      }
    }

  printf("%s (%d failed)\n", g_fail ? "SELFTEST FAILED" : "SELFTEST OK", g_fail);
  return g_fail ? 1 : 0;
}
