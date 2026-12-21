// Ported from S1's spikes/s1/reference/engine.hpp at spike/s1 5197ba0 (its exact mode; the
// 256-sample mode, gradients, filters and clips are not ported, see exact.h).
#include "palladion/reference/exact.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <thread>

namespace palladion::reference {
namespace {

// ---------------------------------------------------------------- threading
int resolve_threads(int requested) {
  if (requested > 0) return requested;
  unsigned hw = std::thread::hardware_concurrency();
  return int(std::clamp(hw, 1u, 8u));
}
template <class F>
void parallel_for(int n, int threads, F&& fn) {  // fn(index); each index touches its own output
  if (n <= 0) return;
  std::atomic<int> next{0};
  int T = std::min(threads, n);
  auto work = [&]() {
    for (;;) {
      int i = next.fetch_add(1);
      if (i >= n) break;
      fn(i);
    }
  };
  std::vector<std::thread> pool;
  for (int t = 1; t < T; ++t) pool.emplace_back(work);
  work();
  for (auto& t : pool) t.join();
}

// ---------------------------------------------------------------- math
struct M {  // x' = a x + c y + e, y' = b x + d y + f, in double
  double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
  M operator*(const M& o) const {
    return {a * o.a + c * o.b, b * o.a + d * o.b, a * o.c + c * o.d, b * o.c + d * o.d, a * o.e + c * o.f + e,
            b * o.e + d * o.f + f};
  }
  void apply(double x, double y, double& X, double& Y) const {
    X = a * x + c * y + e;
    Y = b * x + d * y + f;
  }
};
M toM(const pdl::Affine& A) { return {A.a, A.b, A.c, A.d, A.e, A.f}; }

struct C4 {
  float r = 0, g = 0, b = 0, a = 0;
};
C4 premul(float r, float g, float b, float a, float opacity) {
  C4 p{r * a, g * a, b * a, a};
  return {p.r * opacity, p.g * opacity, p.b * opacity, p.a * opacity};
}
C4 premul8(const uint8_t c[4], float opacity) {
  return premul(c[0] / 255.f, c[1] / 255.f, c[2] / 255.f, c[3] / 255.f, opacity);
}
inline void over(float* d, const C4& s) {  // premultiplied source-over in sRGB-encoded values
  float ia = 1.f - s.a;
  d[0] = s.r + ia * d[0];
  d[1] = s.g + ia * d[1];
  d[2] = s.b + ia * d[2];
  d[3] = s.a + ia * d[3];
}
inline bool is_zero(const C4& c) { return c.r == 0 && c.g == 0 && c.b == 0 && c.a == 0; }

PixelRect operator&(const PixelRect& p, const PixelRect& o) {
  return {std::max(p.x0, o.x0), std::max(p.y0, o.y0), std::min(p.x1, o.x1), std::min(p.y1, o.y1)};
}
PixelRect operator|(const PixelRect& p, const PixelRect& o) {
  if (p.empty()) return o;
  if (o.empty()) return p;
  return {std::min(p.x0, o.x0), std::min(p.y0, o.y0), std::max(p.x1, o.x1), std::max(p.y1, o.y1)};
}

// ---------------------------------------------------------------- flattening
using P2 = std::array<double, 2>;

// Append a curve (P[0] is the current point, already in pts) with uniform parameter steps whose
// chord error is <= tol. The curve is evaluated in a canonical orientation (lexicographically
// smaller endpoint first), so a curve shared by two abutting paths in opposite directions
// yields bit-identical vertices in both.
void add_curve(std::vector<P2>& pts, const P2* P, int deg, double tol) {
  bool rev = P[deg][0] < P[0][0] || (P[deg][0] == P[0][0] && P[deg][1] < P[0][1]);
  P2 Q[4];
  for (int i = 0; i <= deg; ++i) Q[i] = rev ? P[deg - i] : P[i];
  int n;
  if (deg == 2) {
    double dd = std::hypot(Q[0][0] - 2 * Q[1][0] + Q[2][0], Q[0][1] - 2 * Q[1][1] + Q[2][1]);
    n = int(std::ceil(std::sqrt(dd / (4 * tol))));  // chord error <= |B''| h^2 / 8 = |d2| / (4 n^2)
  } else {
    double d1 = std::hypot(Q[0][0] - 2 * Q[1][0] + Q[2][0], Q[0][1] - 2 * Q[1][1] + Q[2][1]);
    double d2 = std::hypot(Q[1][0] - 2 * Q[2][0] + Q[3][0], Q[1][1] - 2 * Q[2][1] + Q[3][1]);
    n = int(std::ceil(std::sqrt(3 * std::max(d1, d2) / (4 * tol))));  // |B''| <= 6 max |d|
  }
  n = std::max(n, 1);
  std::vector<P2> t(size_t(n) + 1);
  t[0] = Q[0];
  t[n] = Q[deg];
  for (int k = 1; k < n; ++k) {
    double u = double(k) / n, v = 1 - u;
    for (int c = 0; c < 2; ++c) {
      if (deg == 2)
        t[k][c] = v * v * Q[0][c] + 2 * v * u * Q[1][c] + u * u * Q[2][c];
      else
        t[k][c] = v * v * v * Q[0][c] + 3 * v * v * u * Q[1][c] + 3 * v * u * u * Q[2][c] + u * u * u * Q[3][c];
    }
  }
  if (rev) std::reverse(t.begin(), t.end());
  pts.insert(pts.end(), t.begin() + 1, t.end());
}

void add_edge(DevicePath& D, const P2& p, const P2& q) {
  if (p[1] == q[1]) return;  // horizontal: no crossings
  if (p[1] < q[1])
    D.edges.push_back({p[0], p[1], q[0], q[1], +1});
  else
    D.edges.push_back({q[0], q[1], p[0], p[1], -1});
}

inline bool fill_in(int w, uint32_t rule) { return rule == 0 ? w != 0 : (w % 2) != 0; }

// ---- exact band geometry ------------------------------------------------------------------
// A pixel row is cut into sub-bands at every edge endpoint and every edge-edge crossing, so
// inside a sub-band the edges are non-crossing straight segments in a fixed left-to-right
// order and every region between two consecutive edges is a trapezoid of constant winding.
// Areas of trapezoids within pixel columns are closed-form (Gcol).
double xat(const Edge& e, double y) {
  if (y == e.ya) return e.xa;
  if (y == e.yb || e.xa == e.xb) return y == e.yb ? e.xb : e.xa;
  return e.xa + (y - e.ya) * (e.xb - e.xa) / (e.yb - e.ya);
}
// \int over the band of clamp(x(y) - i, 0, 1) dy for x linear from u0 + i (top) to u1 + i (bottom).
double Phi(double u) { return u <= 0 ? 0 : u < 1 ? 0.5 * u * u : u - 0.5; }
double Gcol(double u0, double u1, double h) {
  double du = u1 - u0;
  if (std::fabs(du) < 1e-7) return h * std::clamp(0.5 * (u0 + u1), 0.0, 1.0);
  return h * (Phi(u1) - Phi(u0)) / du;
}
struct BandEdge {
  double x0, x1;
  int dir;
  int item;
};
struct EdgeRef {
  const Edge* e;
  int item;
};

// fn(s0, s1, edges) for every crossing-free sub-band of pixel row j, edges sorted left to right.
template <class F>
void row_subbands(int j, const std::vector<EdgeRef>& E, F&& fn) {
  std::vector<double> ys{double(j), double(j + 1)};
  for (const EdgeRef& r : E) {
    if (r.e->ya > j && r.e->ya < j + 1) ys.push_back(r.e->ya);
    if (r.e->yb > j && r.e->yb < j + 1) ys.push_back(r.e->yb);
  }
  std::sort(ys.begin(), ys.end());
  ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
  std::vector<int> act, ord;
  std::vector<double> x0, x1, sp;
  std::vector<BandEdge> be;
  for (size_t b = 0; b + 1 < ys.size(); ++b) {
    double y0 = ys[b], y1 = ys[b + 1];
    act.clear();
    for (int k = 0; k < int(E.size()); ++k)
      if (E[k].e->ya <= y0 && E[k].e->yb >= y1) act.push_back(k);
    if (act.empty()) continue;
    size_t n = act.size();
    x0.resize(n);
    x1.resize(n);
    for (size_t k = 0; k < n; ++k) {
      x0[k] = xat(*E[act[k]].e, y0);
      x1[k] = xat(*E[act[k]].e, y1);
    }
    ord.resize(n);
    for (size_t k = 0; k < n; ++k) ord[k] = int(k);
    std::sort(ord.begin(), ord.end(), [&](int a, int c) { return x0[a] < x0[c] || (x0[a] == x0[c] && x1[a] < x1[c]); });
    sp.assign({y0, y1});
    bool crossing = false;
    for (size_t k = 1; k < n && !crossing; ++k) crossing = x1[ord[k]] < x1[ord[k - 1]];
    if (crossing)
      for (size_t a = 0; a < n; ++a)
        for (size_t c = a + 1; c < n; ++c) {
          double d0 = x0[a] - x0[c], d1 = x1[a] - x1[c];
          if ((d0 < 0 && d1 > 0) || (d0 > 0 && d1 < 0)) {
            double y = y0 + (y1 - y0) * d0 / (d0 - d1);
            if (y > y0 && y < y1) sp.push_back(y);
          }
        }
    std::sort(sp.begin(), sp.end());
    sp.erase(std::unique(sp.begin(), sp.end()), sp.end());
    for (size_t s = 0; s + 1 < sp.size(); ++s) {
      double s0 = sp[s], s1 = sp[s + 1];
      be.clear();
      for (size_t k = 0; k < n; ++k) {
        const EdgeRef& r = E[act[k]];
        be.push_back({s == 0 ? x0[k] : xat(*r.e, s0), s + 2 == sp.size() ? x1[k] : xat(*r.e, s1), r.e->dir, r.item});
      }
      std::sort(be.begin(), be.end(), [](const BandEdge& a, const BandEdge& c) { return a.x0 + a.x1 < c.x0 + c.x1; });
      fn(s0, s1, be);
    }
  }
}

// Row accumulator of trapezoid areas per pixel column over [x0, x1):
// area(i) = cell[i] + sum_{i' <= i} diff[i'].
struct RowArea {
  int x0 = 0, x1 = 0;
  std::vector<double> cell, diff;
  void reset(int a, int b) {
    x0 = a;
    x1 = b;
    cell.assign(size_t(b - a), 0.0);
    diff.assign(size_t(b - a) + 1, 0.0);
  }
  // add sign * \int clamp(x(y) - i, 0, 1) dy for every column i (full h left of the edge)
  void add(double sign, double u0, double u1, double h) {
    double lo = std::min(u0, u1), hi = std::max(u0, u1);
    int a = int(std::floor(lo)), b = int(std::floor(hi));
    if (a > x0) {
      diff[0] += sign * h;
      diff[size_t(std::min(a, x1) - x0)] -= sign * h;
    }
    for (int i = std::max(a, x0); i <= std::min(b, x1 - 1); ++i) cell[size_t(i - x0)] += sign * Gcol(u0 - i, u1 - i, h);
  }
  void finish(double* out) const {
    double acc = 0;
    for (int i = x0; i < x1; ++i) {
      acc += diff[size_t(i - x0)];
      out[i - x0] = cell[size_t(i - x0)] + acc;
    }
  }
};

void row_edges(const DevicePath& D, int j, int item, std::vector<EdgeRef>& E) {
  for (uint32_t q = D.row_start[size_t(j - D.row0)]; q < D.row_start[size_t(j - D.row0) + 1]; ++q)
    E.push_back({&D.edges[D.row_edges[q]], item});
}

// ---------------------------------------------------------------- scene and frame
struct Item {
  int draw = -1;   // node index
  int layer = -1;  // index into Scene::layers
};
struct Layer {
  int node = -1;
  std::vector<Item> items;
};

struct Frame {
  const pdl::DisplayList& dl;
  uint32_t f;
  double s;
  int W, H, threads;
  double tol;
  std::vector<Layer> layers;      // layers[0] is the root
  std::vector<DevicePath> dp;     // per DRAW node
  std::vector<C4> paint;          // per DRAW node: premultiplied colour, opacity applied
  std::vector<uint8_t> live;      // per DRAW node: contributes
  std::vector<PixelRect> content_bb, out_bb;

  Frame(const pdl::DisplayList& d, uint32_t frame, double scale, const ExactOptions& opt)
      : dl(d), f(frame), s(scale), W(frame_width(d, scale)), H(frame_height(d, scale)),
        threads(resolve_threads(opt.threads)), tol(opt.flatten_tolerance_px) {
    if (frame >= dl.frame_count) throw std::runtime_error("frame " + std::to_string(frame) + " out of range");
    if (!(scale > 0)) throw std::runtime_error("scale must be positive");
    check_supported(dl);
    size_t N = dl.nodes.size();
    layers.push_back({});
    std::vector<int> st{0};
    std::vector<float> layer_op{1.f};
    dp.resize(N);
    paint.resize(N);
    live.assign(N, 0);
    std::vector<bool> dead{false};
    for (size_t n = 0; n < N; ++n) {
      const auto& nd = dl.nodes[n];
      if (nd.type == pdl::Draw) {
        layers[size_t(st.back())].items.push_back({int(n), -1});
        float op = nd.opacity * dl.group(f, nd.group).opacity;
        const auto& p = dl.paints[nd.paint];
        paint[n] = p.kind == pdl::FloatSolid ? premul(p.geom[0], p.geom[1], p.geom[2], p.geom[3], op)
                                            : premul8(p.rgba, op);
        live[n] = !dead.back() && !is_zero(paint[n]);
      } else if (nd.type == pdl::PushLayer) {
        int L = int(layers.size());
        layers.push_back({int(n), {}});
        layers[size_t(st.back())].items.push_back({-1, L});
        st.push_back(L);
        dead.push_back(dead.back() || nd.layer_opacity * dl.group(f, nd.group).opacity == 0.f);
      } else {
        st.pop_back();
        dead.pop_back();
      }
    }
    parallel_for(int(N), threads, [&](int n) {
      if (!live[size_t(n)]) return;
      const auto& nd = dl.nodes[size_t(n)];
      dp[size_t(n)] = flatten(dl, nd.path, f, s, nd.group, nd.local, H, tol);
    });
    content_bb.resize(layers.size());
    out_bb.resize(layers.size());
    bbox(0);
  }
  PixelRect frame_rect() const { return {0, 0, W, H}; }
  float layer_opacity(const pdl::Node& nd) const { return nd.layer_opacity * dl.group(f, nd.group).opacity; }
  void bbox(int L) {
    PixelRect c;
    for (const Item& it : layers[size_t(L)].items) {
      if (it.draw >= 0) {
        if (live[size_t(it.draw)]) c = c | (dp[size_t(it.draw)].pixels() & frame_rect());
      } else {
        bbox(it.layer);
        c = c | out_bb[size_t(it.layer)];
      }
    }
    content_bb[size_t(L)] = c;
    if (L == 0) {
      out_bb[0] = frame_rect();
      return;
    }
    out_bb[size_t(L)] = layer_opacity(dl.nodes[size_t(layers[size_t(L)].node)]) == 0.f ? PixelRect{} : (c & frame_rect());
  }
};

struct Img {  // premultiplied RGBA over rect r
  PixelRect r;
  std::vector<float> px;
  float* at(int i, int j) { return &px[(size_t(j - r.y0) * size_t(r.w()) + size_t(i - r.x0)) * 4]; }
  const float* at(int i, int j) const { return &px[(size_t(j - r.y0) * size_t(r.w()) + size_t(i - r.x0)) * 4]; }
};

// Render the items of layer L over pixel rect C, with child layers already resolved
// (child[idx] for item idx; nullptr when it does not reach C). In each crossing-free sub-band of
// a pixel row, the cell between two consecutive edges has a constant set of covering draws; its
// colour is composited exactly per pixel column (child layers, being pixel images, cover their
// whole pixel) and weighted by the cell's exact area in that column.
void render_content(const Frame& F, const Layer& L, const PixelRect& C, const std::vector<const Img*>& child,
                    const C4& init, Img& out) {
  int w = C.w();
  out.r = C;
  out.px.assign(size_t(w) * size_t(C.h()) * 4, 0.f);
  parallel_for(C.h(), F.threads, [&](int jj) {
    int j = C.y0 + jj;
    std::vector<EdgeRef> E;
    std::vector<int> layers_here;  // child-layer items present in this row
    for (size_t idx = 0; idx < L.items.size(); ++idx) {
      const Item& it = L.items[idx];
      if (it.draw >= 0) {
        const DevicePath& D = F.dp[size_t(it.draw)];
        if (!F.live[size_t(it.draw)] || D.empty || j < D.row0 || j >= D.row1) continue;
        row_edges(D, j, int(idx), E);
      } else if (child[idx] && j >= child[idx]->r.y0 && j < child[idx]->r.y1) {
        layers_here.push_back(int(idx));
      }
    }
    auto composite = [&](const std::vector<int>& cover, int i, float* px) {  // cover: draw items, ascending
      px[0] = init.r;
      px[1] = init.g;
      px[2] = init.b;
      px[3] = init.a;
      size_t a = 0, b = 0;
      while (a < cover.size() || b < layers_here.size()) {
        if (b >= layers_here.size() || (a < cover.size() && cover[a] < layers_here[b])) {
          over(px, F.paint[size_t(L.items[size_t(cover[a++])].draw)]);
        } else {
          const Img* ci = child[size_t(layers_here[b++])];
          if (i >= ci->r.x0 && i < ci->r.x1) {
            const float* v = ci->at(i, j);
            over(px, C4{v[0], v[1], v[2], v[3]});
          }
        }
      }
    };
    // base: the colour of the parts of each pixel no draw covers
    std::vector<float> base(size_t(w) * 4);
    std::vector<double> acc(size_t(w) * 4);
    const std::vector<int> none;
    for (int i = C.x0; i < C.x1; ++i) {
      composite(none, i, &base[size_t(i - C.x0) * 4]);
      for (int q = 0; q < 4; ++q) acc[size_t(i - C.x0) * 4 + size_t(q)] = base[size_t(i - C.x0) * 4 + size_t(q)];
    }
    std::vector<int> wind(L.items.size(), 0), cover;
    row_subbands(j, E, [&](double s0, double s1, const std::vector<BandEdge>& be) {
      double h = s1 - s0;
      cover.clear();
      for (const BandEdge& e : be) wind[size_t(e.item)] = 0;
      for (size_t k = 0; k + 1 < be.size(); ++k) {
        int q = be[k].item;
        uint32_t rule = F.dl.nodes[size_t(L.items[size_t(q)].draw)].fill_rule;
        bool was = fill_in(wind[size_t(q)], rule);
        wind[size_t(q)] += be[k].dir;
        bool is = fill_in(wind[size_t(q)], rule);
        if (was != is) {
          auto pos = std::lower_bound(cover.begin(), cover.end(), q);
          if (is)
            cover.insert(pos, q);
          else
            cover.erase(pos);
        }
        if (cover.empty()) continue;
        const BandEdge &Le = be[k], &Re = be[k + 1];
        int ia = std::max(C.x0, int(std::floor(std::min(Le.x0, Le.x1))));
        int ib = std::min(C.x1 - 1, int(std::floor(std::max(Re.x0, Re.x1))));
        for (int i = ia; i <= ib; ++i) {
          double area = Gcol(Re.x0 - i, Re.x1 - i, h) - Gcol(Le.x0 - i, Le.x1 - i, h);
          if (area <= 0) continue;
          float px[4];
          composite(cover, i, px);
          for (int c = 0; c < 4; ++c)
            acc[size_t(i - C.x0) * 4 + size_t(c)] += (double(px[c]) - base[size_t(i - C.x0) * 4 + size_t(c)]) * area;
        }
      }
    });
    for (int i = 0; i < w; ++i)
      for (int q = 0; q < 4; ++q) out.at(C.x0 + i, j)[q] = float(acc[size_t(i) * 4 + size_t(q)]);
  });
}

// Resolve layer L (content, then opacity) over the needed rect R. nullptr when it is empty.
std::unique_ptr<Img> resolve(const Frame& F, int L, const PixelRect& R) {
  const Layer& lay = F.layers[size_t(L)];
  PixelRect Rout = R & F.out_bb[size_t(L)];
  if (Rout.empty()) return nullptr;
  PixelRect C = L == 0 ? Rout : (Rout & F.content_bb[size_t(L)]);
  std::vector<std::unique_ptr<Img>> own(lay.items.size());
  std::vector<const Img*> child(lay.items.size(), nullptr);
  for (size_t i = 0; i < lay.items.size(); ++i)
    if (lay.items[i].layer >= 0 && !C.empty()) {
      own[i] = resolve(F, lay.items[i].layer, C);
      child[i] = own[i].get();
    }
  C4 init = L == 0 ? premul8(F.dl.background, 1.f) : C4{};
  auto img = std::make_unique<Img>();
  if (C.empty()) {
    img->r = Rout;
    img->px.assign(size_t(Rout.w()) * size_t(Rout.h()) * 4, 0.f);
    return img;
  }
  render_content(F, lay, C, child, init, *img);
  if (L == 0) return img;
  auto res = std::make_unique<Img>();  // over Rout, transparent outside C
  res->r = Rout;
  res->px.assign(size_t(Rout.w()) * size_t(Rout.h()) * 4, 0.f);
  for (int j = C.y0; j < C.y1; ++j)
    for (int i = C.x0; i < C.x1; ++i) std::copy_n(img->at(i, j), 4, res->at(i, j));
  float op = F.layer_opacity(F.dl.nodes[size_t(lay.node)]);
  if (op != 1.f)
    for (float& v : res->px) v *= op;
  return res;
}

}  // namespace

// ---------------------------------------------------------------- public
int frame_width(const pdl::DisplayList& dl, double scale) { return int(std::ceil(double(dl.width) * scale - 1e-6)); }
int frame_height(const pdl::DisplayList& dl, double scale) { return int(std::ceil(double(dl.height) * scale - 1e-6)); }

void check_supported(const pdl::DisplayList& dl) {
  for (size_t n = 0; n < dl.nodes.size(); ++n) {
    const auto& nd = dl.nodes[n];
    if (nd.type == pdl::Draw && dl.paints[nd.paint].kind != pdl::Solid && dl.paints[nd.paint].kind != pdl::FloatSolid)
      throw std::runtime_error("node " + std::to_string(n) + ": gradient paints are not supported by the reference yet");
    if (nd.type == pdl::PushLayer && nd.filter != pdl::None)
      throw std::runtime_error("node " + std::to_string(n) + ": layer filters are not supported by the reference yet");
    if (nd.type == pdl::PushLayer && nd.clip_path != pdl::kNoClip)
      throw std::runtime_error("node " + std::to_string(n) + ": layer clips are not supported by the reference yet");
  }
}

PixelRect DevicePath::pixels() const {
  if (empty) return {};
  return {int(std::floor(bx0)), int(std::floor(by0)), int(std::floor(bx1)) + 1, int(std::floor(by1)) + 1};
}

DevicePath flatten(const pdl::DisplayList& dl, uint32_t path_index, uint32_t frame, double scale, uint32_t group,
                   const pdl::Affine& local, int H, double tol) {
  M m = M{scale, 0, 0, scale, 0, 0} * toM(dl.group(frame, group).m) * toM(local);
  DevicePath D;
  const pdl::Path& p = dl.paths.at(path_index);
  size_t pt = p.point_start;
  auto P = [&](size_t i) {
    P2 r;
    m.apply(dl.points[2 * i], dl.points[2 * i + 1], r[0], r[1]);
    return r;
  };
  std::vector<P2> cur;
  auto flush = [&]() {
    if (cur.size() > 1) {
      for (size_t i = 0; i + 1 < cur.size(); ++i) add_edge(D, cur[i], cur[i + 1]);
      add_edge(D, cur.back(), cur.front());  // implicit or explicit close
    }
    for (auto& q : cur) {
      if (D.empty) {
        D.bx0 = D.bx1 = q[0];
        D.by0 = D.by1 = q[1];
        D.empty = false;
      }
      D.bx0 = std::min(D.bx0, q[0]);
      D.bx1 = std::max(D.bx1, q[0]);
      D.by0 = std::min(D.by0, q[1]);
      D.by1 = std::max(D.by1, q[1]);
    }
  };
  for (uint32_t v = 0; v < p.verb_count; ++v) {
    uint8_t verb = dl.verbs[p.verb_start + v];
    switch (verb) {
      case pdl::MoveTo:
        flush();
        cur.assign(1, P(pt++));
        break;
      case pdl::LineTo:
        if (cur.empty()) cur.push_back(P(pt - 1));
        cur.push_back(P(pt++));
        break;
      case pdl::QuadTo:
      case pdl::CubicTo: {
        int deg = verb == pdl::QuadTo ? 2 : 3;
        P2 c[4];
        c[0] = cur.empty() ? P(pt - 1) : cur.back();
        if (cur.empty()) cur.push_back(c[0]);
        for (int k = 1; k <= deg; ++k) c[k] = P(pt++);
        add_curve(cur, c, deg, tol);
        break;
      }
      case pdl::Close: {
        P2 start = cur.empty() ? P2{0, 0} : cur.front();
        bool had = !cur.empty();
        flush();
        cur.clear();
        if (had) cur.push_back(start);  // a following LineTo continues from the subpath start
        break;
      }
      default:
        throw std::runtime_error("bad verb");
    }
  }
  flush();
  // Row index: edge e crosses rows y in [ya, yb) -> pixel rows floor(ya) .. ceil(yb) - 1.
  if (!D.empty) {
    D.row0 = std::clamp(int(std::floor(D.by0)), 0, H);
    D.row1 = std::clamp(int(std::ceil(D.by1)) + 1, D.row0, H);
    int R = D.row1 - D.row0;
    D.row_start.assign(size_t(R) + 1, 0);
    auto range = [&](const Edge& e, int& a, int& b) {
      a = std::max(D.row0, int(std::floor(e.ya)));
      b = std::min(D.row1, int(std::ceil(e.yb)));
    };
    for (auto& e : D.edges) {
      int a, b;
      range(e, a, b);
      for (int j = a; j < b; ++j) D.row_start[size_t(j - D.row0) + 1]++;
    }
    for (int r = 0; r < R; ++r) D.row_start[size_t(r) + 1] += D.row_start[size_t(r)];
    D.row_edges.resize(D.row_start[size_t(R)]);
    std::vector<uint32_t> fill(D.row_start.begin(), D.row_start.end() - 1);
    for (uint32_t ei = 0; ei < D.edges.size(); ++ei) {
      int a, b;
      range(D.edges[ei], a, b);
      for (int j = a; j < b; ++j) D.row_edges[fill[size_t(j - D.row0)]++] = ei;
    }
  }
  return D;
}

std::vector<double> exact_fill_area(const DevicePath& D, uint32_t rule, const PixelRect& R, int threads) {
  std::vector<double> out(size_t(R.w()) * size_t(R.h()), 0.0);
  if (D.empty || R.empty()) return out;
  int ja = std::max(R.y0, D.row0), jb = std::min(R.y1, D.row1);
  parallel_for(std::max(0, jb - ja), resolve_threads(threads), [&](int jj) {
    int j = ja + jj;
    std::vector<EdgeRef> E;
    row_edges(D, j, 0, E);
    RowArea A;
    A.reset(R.x0, R.x1);
    row_subbands(j, E, [&](double s0, double s1, const std::vector<BandEdge>& be) {
      int w = 0;
      for (size_t k = 0; k + 1 < be.size(); ++k) {
        w += be[k].dir;
        if (fill_in(w, rule)) {
          A.add(+1, be[k + 1].x0, be[k + 1].x1, s1 - s0);
          A.add(-1, be[k].x0, be[k].x1, s1 - s0);
        }
      }
    });
    A.finish(&out[size_t(j - R.y0) * size_t(R.w())]);
  });
  return out;
}

std::vector<double> winding_integral(const DevicePath& D, const PixelRect& R) {
  // sum over edges of dir * \int clamp(i + 1 - x_edge(y), 0, 1) dy, evaluated piecewise after
  // splitting each edge at integer x and y.
  int w = R.w(), h = R.h();
  std::vector<double> cell(size_t(w) * size_t(h), 0.0), carry(size_t(w + 1) * size_t(h), 0.0);
  std::vector<P2> pts;
  for (const Edge& e : D.edges) {
    if (e.yb <= R.y0 || e.ya >= R.y1) continue;
    double sl = (e.xb - e.xa) / (e.yb - e.ya);
    auto xy = [&](double y) { return y == e.ya ? e.xa : y == e.yb ? e.xb : e.xa + (y - e.ya) * sl; };
    int ja = std::max(R.y0, int(std::floor(e.ya))), jb = std::min(R.y1, int(std::ceil(e.yb)));
    for (int j = ja; j < jb; ++j) {
      double y0 = std::max(e.ya, double(j)), y1 = std::min(e.yb, double(j + 1));
      if (y1 <= y0) continue;
      double x0 = xy(y0), x1 = xy(y1);
      pts.clear();
      pts.push_back({x0, y0});
      if (x0 != x1) {
        double lo = std::min(x0, x1), hi = std::max(x0, x1);
        int m0 = int(std::floor(lo)) + 1, m1 = int(std::ceil(hi)) - 1;
        if (x0 < x1)
          for (int m = m0; m <= m1; ++m) pts.push_back({double(m), y0 + (m - x0) * (y1 - y0) / (x1 - x0)});
        else
          for (int m = m1; m >= m0; --m) pts.push_back({double(m), y0 + (m - x0) * (y1 - y0) / (x1 - x0)});
      }
      pts.push_back({x1, y1});
      size_t row = size_t(j - R.y0);
      for (size_t q = 0; q + 1 < pts.size(); ++q) {
        double dy = (pts[q + 1][1] - pts[q][1]) * e.dir;
        if (dy == 0) continue;
        double xm = 0.5 * (pts[q][0] + pts[q + 1][0]);
        int cx = int(std::floor(xm));
        if (cx < R.x0) {
          carry[row * size_t(w + 1)] += dy;
        } else if (cx < R.x1) {
          cell[row * size_t(w) + size_t(cx - R.x0)] += dy * ((cx + 1) - xm);
          carry[row * size_t(w + 1) + size_t(cx - R.x0 + 1)] += dy;
        }
      }
    }
  }
  std::vector<double> out(size_t(w) * size_t(h), 0.0);
  for (int r = 0; r < h; ++r) {
    double acc = 0;
    for (int i = 0; i < w; ++i) {
      acc += carry[size_t(r) * size_t(w + 1) + size_t(i)];
      out[size_t(r) * size_t(w) + size_t(i)] = cell[size_t(r) * size_t(w) + size_t(i)] + acc;
    }
  }
  return out;
}

RgbaImage render_exact(const pdl::DisplayList& dl, uint32_t frame, double scale, const ExactOptions& opt,
                       std::optional<PixelRect> crop) {
  Frame F(dl, frame, scale, opt);
  PixelRect R = crop.value_or(F.frame_rect());
  if (R.empty() || (R & F.frame_rect()).w() != R.w() || (R & F.frame_rect()).h() != R.h())
    throw std::runtime_error("crop is empty or outside the frame");
  auto img = resolve(F, 0, R);
  RgbaImage out;
  out.width = R.w();
  out.height = R.h();
  out.px = std::move(img->px);
  return out;
}

CoverageResult exact_coverage(const pdl::DisplayList& dl, uint32_t frame, double scale, const ExactOptions& opt) {
  if (frame >= dl.frame_count) throw std::runtime_error("frame " + std::to_string(frame) + " out of range");
  int W = frame_width(dl, scale), H = frame_height(dl, scale), threads = resolve_threads(opt.threads);
  PixelRect FR{0, 0, W, H};
  std::vector<uint32_t> draws;
  for (size_t n = 0; n < dl.nodes.size(); ++n)
    if (dl.nodes[n].type == pdl::Draw) draws.push_back(uint32_t(n));
  struct Res {
    PixelRect r;
    std::vector<double> c;
    double area_in_frame = 0;
  };
  std::vector<Res> res(draws.size());
  parallel_for(int(draws.size()), threads, [&](int q) {
    const auto& nd = dl.nodes[draws[size_t(q)]];
    DevicePath D = flatten(dl, nd.path, frame, scale, nd.group, nd.local, H, opt.flatten_tolerance_px);
    Res& r = res[size_t(q)];
    if (D.empty) return;
    PixelRect all = D.pixels();
    r.r = all & FR;
    if (!r.r.empty()) {
      r.c = exact_fill_area(D, nd.fill_rule, r.r);
      for (double v : r.c) r.area_in_frame += v;
    }
  });
  CoverageResult out;
  out.width = W;
  out.height = H;
  std::vector<double> covd(size_t(W) * size_t(H), 0.0);
  out.owner.assign(size_t(W) * size_t(H), CoverageResult::kNone);
  for (size_t q = 0; q < draws.size(); ++q) {
    const Res& r = res[q];
    out.draws.push_back({draws[q], r.area_in_frame});
    for (int j = r.r.y0; j < r.r.y1; ++j)
      for (int i = r.r.x0; i < r.r.x1; ++i) {
        double v = r.c[size_t(j - r.r.y0) * size_t(r.r.w()) + size_t(i - r.r.x0)];
        if (std::fabs(v) <= 1e-12) continue;
        size_t p = size_t(j) * size_t(W) + size_t(i);
        covd[p] += v;
        uint32_t& o = out.owner[p];
        if (o == CoverageResult::kNone) {
          o = draws[q];
        } else if (o != CoverageResult::kSeveral) {
          o = CoverageResult::kSeveral;
          out.pixels_touched_by_several++;
        }
      }
  }
  out.coverage.resize(covd.size());
  for (size_t p = 0; p < covd.size(); ++p) out.coverage[p] = float(covd[p]);
  return out;
}

}  // namespace palladion::reference
