// Stiff bodies by explicit small steps: the study's program (docs/doperpowers/plans/2026-12-26-p3-stiff-bodies.md).
// A body's skin is points, each the middle of a small ball that lies inside of the skin and touches it; another body is a
// distance to its skin. Where a ball reaches into that skin a spring pushes and one from where it took hold rubs.
#include <omp.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>
using namespace std;
using F = float;
struct V { F x = 0, y = 0, z = 0; F& operator[](int i) { return (&x)[i]; } F operator[](int i) const { return (&x)[i]; } };
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V operator-(V a) { return {-a.x, -a.y, -a.z}; }
V operator*(V a, F s) { return {a.x * s, a.y * s, a.z * s}; }
V operator*(F s, V a) { return a * s; }
V& operator+=(V& a, V b) { return a = a + b; }
F dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
F len(V a) { return sqrt(dot(a, a)); }
V unit(V a) { F l = len(a); return l > 1e-20f ? a * (1 / l) : V{0, 0, 1}; }
struct Q { F w = 1, x = 0, y = 0, z = 0; };
Q mul(Q a, Q b) { return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w}; }
Q norm(Q a) { F l = 1 / sqrt(a.w * a.w + a.x * a.x + a.y * a.y + a.z * a.z); return {a.w * l, a.x * l, a.y * l, a.z * l}; }
Q spin(V r) { F a = len(r), s = a > 1e-6f ? sin(a / 2) / a : .5f; return {cos(a / 2), r.x * s, r.y * s, r.z * s}; }
struct M { V r[3]; };  // rows
M mat(Q q) { F x = q.x, y = q.y, z = q.z, w = q.w; return {{{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)}, {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)}, {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}}}; }
V operator*(const M& m, V v) { return {dot(m.r[0], v), dot(m.r[1], v), dot(m.r[2], v)}; }
V back(const M& m, V v) { return m.r[0] * v.x + m.r[1] * v.y + m.r[2] * v.z; }

// ---- Shapes ------------------------------------------------------------------------------------------------------------
struct Mesh { vector<V> p; vector<array<int, 3>> f; };
struct Shape {
  Mesh mesh; int kind = 3; V size;     // 0 a ball, 1 a can, 2 a box, as the engine has them
  function<F(V)> exact;         // the distance to its skin
  V lo, hi;                     // of its skin
  F r = .001f, part = 1, reach = 0;       // its balls' radius; how far its skin is from its middle
  vector<array<int, 2>> rods;   // between two of them, along the edges
  size_t parts() const { return points.size() + rods.size(); }
  V part_at(int i, F t, V* way) const { if (i < int(points.size())) { *way = {}; return points[i]; } auto r = rods[i - points.size()]; *way = points[r[1]] - points[r[0]]; return points[r[0]] + *way * t; }
  vector<V> points;             // the balls' middles, middle of mass at 0 and along its main axes
  F volume = 0; V inertia;      // a unit of density
  // the grid
  int n[3]{}; F cell = 0; V org; vector<F> grid;
  F at(V p, V* g) const {
    if (grid.empty()) {
      const F e = reach * 1e-3f;
      if (g) *g = unit(V{exact({p.x + e, p.y, p.z}) - exact({p.x - e, p.y, p.z}), exact({p.x, p.y + e, p.z}) - exact({p.x, p.y - e, p.z}), exact({p.x, p.y, p.z + e}) - exact({p.x, p.y, p.z - e})});
      return exact(p);
    }
    F u[3]; int i[3];
    for (int k = 0; k < 3; k++) { F a = clamp((p[k] - org[k]) / cell, F(0), F(n[k] - 1.001f)); i[k] = int(a); u[k] = a - i[k]; }
    auto c = [&](int a, int b, int d) { return grid[size_t((i[2] + d) * n[1] + i[1] + b) * n[0] + i[0] + a]; };
    F s = 0; V gr;
    for (int d = 0; d < 2; d++) for (int b = 0; b < 2; b++) for (int a = 0; a < 2; a++) {
      F x = a ? u[0] : 1 - u[0], y = b ? u[1] : 1 - u[1], z = d ? u[2] : 1 - u[2], v = c(a, b, d);
      s += x * y * z * v; gr.x += (a ? 1 : -1) * y * z * v; gr.y += (b ? 1 : -1) * x * z * v; gr.z += (d ? 1 : -1) * x * y * v;
    }
    V in = p; for (int k = 0; k < 3; k++) in[k] = clamp(p[k], org[k], org[k] + cell * (n[k] - 1.001f));
    if (in.x != p.x || in.y != p.y || in.z != p.z) { V c = p - (in - unit(gr) * s); if (g) *g = unit(c); return len(c); }  // beyond the grid: from what is nearest to its edge
    if (g) *g = unit(gr);
    return s;
  }
};
F area2(V a, V b, V c) { return len(cross(b - a, c - a)); }

/// Its balls: at each corner, along each edge that isn't smooth and over its faces, moved inward until they only touch.
void balls(Shape& s, F space) {
  const Mesh& m = s.mesh;
  vector<V> fn; for (auto f : m.f) fn.push_back(unit(cross(m.p[f[1]] - m.p[f[0]], m.p[f[2]] - m.p[f[0]])));
  map<pair<int, int>, vector<int>> edges;
  for (int i = 0; i < int(m.f.size()); i++) for (int k = 0; k < 3; k++) { int a = m.f[i][k], b = m.f[i][(k + 1) % 3]; edges[{min(a, b), max(a, b)}].push_back(i); }
  vector<pair<V, V>> at;  // a place on the skin, its way out
  vector<V> way(m.p.size()); vector<int> sharp(m.p.size());
  for (int i = 0; i < int(m.f.size()); i++) for (int k = 0; k < 3; k++) { V a = unit(m.p[m.f[i][(k + 1) % 3]] - m.p[m.f[i][k]]), b = unit(m.p[m.f[i][(k + 2) % 3]] - m.p[m.f[i][k]]); way[m.f[i][k]] += fn[i] * acos(clamp(dot(a, b), F(-1), F(1))); }
  vector<array<int, 2>> crease; map<pair<int, int>, V> cway;
  for (auto& [e, f] : edges) if (f.size() == 2 && dot(fn[f[0]], fn[f[1]]) < .94f) { crease.push_back({e.first, e.second}); cway[e] = unit(fn[f[0]] + fn[f[1]]); sharp[e.first]++, sharp[e.second]++; }
  vector<V> kept;
  auto put = [&](V p, V n, F apart) {
    for (F t = 0; t < 4 * s.r; t += s.r * .05f) { V q = p - n * t; if (s.exact(q) <= -s.r * .999f) { p = q; break; } if (t + s.r * .05f >= 4 * s.r) return -1; }
    for (size_t k = 0; k < kept.size(); k++) if (len(kept[k] - p) < apart) return int(k);
    kept.push_back(p); return int(kept.size()) - 1;
  };
  // lines of edges, from corner to corner or round, cut into rods as long as the balls lie apart
  map<int, vector<int>> next; for (auto c : crease) next[c[0]].push_back(c[1]), next[c[1]].push_back(c[0]);
  auto corner = [&](int v) { if (next[v].size() != 2) return true; V a = unit(m.p[next[v][0]] - m.p[v]), b = unit(m.p[next[v][1]] - m.p[v]); return dot(a, b) > -.8f; };
  map<pair<int, int>, bool> gone;
  auto walk = [&](int from, int to) {
    vector<int> line{from}; int a = from, b = to;
    for (;;) { if (gone[{min(a, b), max(a, b)}]) break; gone[{min(a, b), max(a, b)}] = true; line.push_back(b); if (corner(b)) break; int c = next[b][0] == a ? next[b][1] : next[b][0]; a = b, b = c; }
    if (line.size() < 2) return;
    F all = 0; for (size_t i = 0; i + 1 < line.size(); i++) all += len(m.p[line[i + 1]] - m.p[line[i]]);
    const bool round = line.front() == line.back(); const int n = max(round ? 6 : 1, int(ceil(all / space))); int last = -1; F at = 0; size_t i = 0;
    for (int k = 0; k <= n; k++) { F want = all * k / n; while (i + 2 < line.size() && at + len(m.p[line[i + 1]] - m.p[line[i]]) < want - 1e-6f * all) at += len(m.p[line[i + 1]] - m.p[line[i]]), i++;
      V p = m.p[line[i]], q = m.p[line[i + 1]]; F t = clamp((want - at) / len(q - p), F(0), F(1)); int e0 = line[i], e1 = line[i + 1];
      V n0 = !round && (k == 0 || k == n) ? unit(way[k ? line.back() : line.front()]) : cway[{min(e0, e1), max(e0, e1)}];
      int me = put(p + (q - p) * t, n0, space * .02f); if (last >= 0 && me >= 0 && me != last) s.rods.push_back({last, me}); last = me; }
  };
  for (auto& [v, to] : next) if (corner(v)) { auto t = to; for (int u : t) walk(v, u); }
  for (auto& [v, to] : next) { auto t = to; for (int u : t) if (!gone[{min(v, u), max(v, u)}]) walk(v, u); }
  for (size_t i = 0; i < m.f.size(); i++) {
    V a = m.p[m.f[i][0]], b = m.p[m.f[i][1]], c = m.p[m.f[i][2]];
    int n = max(1, int(ceil(max({len(b - a), len(c - b), len(a - c)}) / (space * .5f))));
    for (int u = 0; u <= n; u++) for (int v = 0; v <= n - u; v++) put(a + (b - a) * (F(u) / n) + (c - a) * (F(v) / n), fn[i], space * .85f);
  }
  s.points = kept; s.part = min(F(1), 6.f / s.parts());
}
/// Weighs it, turns it to its main axes (the study's shapes lie along them already) and makes its grid.
void finish(Shape& s, F space, int cells) {
  s.lo = {1e9, 1e9, 1e9}, s.hi = {-1e9, -1e9, -1e9};
  double vol = 0, mid[3]{}, xx[3]{};
  for (auto f : s.mesh.f) {
    V a = s.mesh.p[f[0]], b = s.mesh.p[f[1]], c = s.mesh.p[f[2]]; double d = dot(a, cross(b, c)) / 6.; vol += d;
    for (int k = 0; k < 3; k++) mid[k] += d * (a[k] + b[k] + c[k]) / 4, xx[k] += d * (a[k] * a[k] + b[k] * b[k] + c[k] * c[k] + a[k] * b[k] + b[k] * c[k] + a[k] * c[k]) / 10;
  }
  V m{F(mid[0] / vol), F(mid[1] / vol), F(mid[2] / vol)};
  for (int k = 0; k < 3; k++) xx[k] = xx[k] - vol * m[k] * m[k];
  s.volume = vol; s.inertia = {F(xx[1] + xx[2]), F(xx[0] + xx[2]), F(xx[0] + xx[1])};
  auto e = s.exact; s.exact = [e, m](V p) { return e(p + m); };
  for (V& p : s.mesh.p) { p = p - m; for (int k = 0; k < 3; k++) s.lo[k] = min(s.lo[k], p[k]), s.hi[k] = max(s.hi[k], p[k]); s.reach = max(s.reach, len(p)); }
  balls(s, space);
  if (cells) {
    V d = s.hi - s.lo; s.cell = max({d.x, d.y, d.z}) / cells; F pad = 2 * s.cell; s.org = s.lo - V{pad, pad, pad};
    for (int k = 0; k < 3; k++) s.n[k] = int(ceil((d[k] + 2 * pad) / s.cell)) + 1;
    s.grid.resize(size_t(s.n[0]) * s.n[1] * s.n[2]);
    for (int k = 0; k < s.n[2]; k++) for (int j = 0; j < s.n[1]; j++) for (int i = 0; i < s.n[0]; i++) s.grid[size_t(k * s.n[1] + j) * s.n[0] + i] = s.exact(s.org + V{F(i), F(j), F(k)} * s.cell);
  }
}
Shape box(V h, F r, F space, int cells) {
  Shape s; s.r = r;
  for (int i = 0; i < 8; i++) s.mesh.p.push_back({i & 1 ? h.x : -h.x, i & 2 ? h.y : -h.y, i & 4 ? h.z : -h.z});
  s.mesh.f = {{0, 2, 1}, {1, 2, 3}, {4, 5, 6}, {5, 7, 6}, {0, 1, 4}, {1, 5, 4}, {2, 6, 3}, {3, 6, 7}, {0, 4, 2}, {2, 4, 6}, {1, 3, 5}, {3, 7, 5}};
  s.exact = [h](V p) { V d{fabs(p.x) - h.x, fabs(p.y) - h.y, fabs(p.z) - h.z}; V o{max(d.x, F(0)), max(d.y, F(0)), max(d.z, F(0))}; return len(o) + min(max({d.x, d.y, d.z}), F(0)); };
  finish(s, space, cells); s.kind = 2, s.size = h; return s;
}
/// A closed line in (r, z) turned round z, counterclockwise; a line that begins and ends at r = 0 is closed by the axis.
Shape turned(vector<array<F, 2>> line, F r, F space, int cells, int sides) {
  Shape s; s.r = r; const int n = line.size();
  for (int k = 0; k < n; k++) for (int j = 0; j < sides; j++) { F a = 2 * F(M_PI) * j / sides; s.mesh.p.push_back({line[k][0] * cos(a), line[k][0] * sin(a), line[k][1]}); }
  for (int k = 0; k < n; k++) { int l = (k + 1) % n; bool k0 = line[k][0] == 0, l0 = line[l][0] == 0; if (k0 && l0) continue;
    for (int j = 0; j < sides; j++) { int i = (j + 1) % sides, a = k * sides + j, b = k * sides + i, c = l * sides + j, d = l * sides + i;
      if (k0) s.mesh.f.push_back({k * sides, d, c}); else if (l0) s.mesh.f.push_back({a, b, l * sides}); else s.mesh.f.push_back({a, b, c}), s.mesh.f.push_back({b, d, c}); } }
  s.exact = [line, n](V p) {
    F x = sqrt(p.x * p.x + p.y * p.y), y = p.z, best = 1e30f; bool in = false;
    for (int k = 0; k < n; k++) { auto a = line[k], b = line[(k + 1) % n]; F ex = b[0] - a[0], ey = b[1] - a[1];
      if (!(a[0] == 0 && b[0] == 0)) { F t = clamp(((x - a[0]) * ex + (y - a[1]) * ey) / (ex * ex + ey * ey), F(0), F(1)), dx = x - a[0] - t * ex, dy = y - a[1] - t * ey; best = min(best, dx * dx + dy * dy); }
      if ((a[1] > y) != (b[1] > y) && x < (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]) + a[0]) in = !in; }
    return in ? -sqrt(best) : sqrt(best); };
  finish(s, space, cells); return s;
}
Shape ball(F R, F r, F space, int cells) {
  vector<array<F, 2>> l; const int n = 24; for (int k = 0; k <= n; k++) { F a = -F(M_PI) / 2 + F(M_PI) * k / n; l.push_back({k == 0 || k == n ? 0 : R * cos(a), R * sin(a)}); }
  Shape s = turned(l, r, space, 0, 48); s.exact = [R](V p) { return len(p) - R; };
  // one ball of its own size does for all others
  s.points = {V{}}; s.rods.clear(); s.r = R; s.part = 1; s.kind = 0, s.size = {R, 0, 0}; (void)cells; return s;
}
Shape disc(F R, F h, F r, F space, int cells, int sides = 48) { Shape s = turned({{0, -h}, {R, -h}, {R, h}, {0, h}}, r, space, cells, sides); s.kind = 1, s.size = {R, h, 0}; return s; }
Shape ring(F R, F in, F h, F r, F space, int cells) { return turned({{in, -h}, {R, -h}, {R, h}, {in, h}}, r, space, cells, 40); }

// ---- What there is -----------------------------------------------------------------------------------------------------
struct Body { int shape; V x, v, w; Q q; F m = 0, im = 0; V i, ii; M R; F mu = .5f, e = .2f, roll = 0; F S = 0, strayed = 0, go = 0; V color{.8f, .7f, .6f}; V f, t; function<void(F, Body&)> led; bool there = true; F from = 0; };
struct Touch { int a, b, p; V hold; F s = .5f, was = 9; bool on = false; F loss = .7f; };  // a's ball p in b's skin; hold: where it took hold, in b's space
struct World {
  vector<Shape> shapes; vector<Body> bodies; V g{0, 0, -9.81f};
  F dt = 1.f / 60 / 100, beta = 1, zeta = .7f; int period = 10; F grip = .7f, soon = .02f, lift = 1;
  vector<Touch> touches; double time = 0;
  int law = 0;
  int level = 0, good = 0, most = 6, highest = 0; size_t strays = 0, again = 0, small = 0; F T = 1.f / 600, allow = 1, stiff = 3000, give = .1f, hardest = 0; int base = 10;
  map<pair<int, int>, int> pairset; int tell = 99, told = 0;
  void go();
  size_t seen = 0, active = 0; F deepest = 0; double tests = 0;
  int add(int shape, V x, F density, V color = {.8f, .7f, .6f}, Q q = {}) {
    Body b; b.shape = shape, b.x = x, b.q = norm(q), b.color = color;
    if (density > 0) { b.m = density * shapes[shape].volume, b.im = 1 / b.m; b.i = shapes[shape].inertia * density; b.ii = {1 / b.i.x, 1 / b.i.y, 1 / b.i.z}; }
    b.R = mat(b.q); bodies.push_back(b); return bodies.size() - 1;
  }
  void find();
  void step();
};
void World::find() {
  struct B { V lo, hi; F go; int i; };
  vector<B> bs(bodies.size());
  for (size_t i = 0; i < bodies.size(); i++) { Body& b = bodies[i]; const Shape& s = shapes[b.shape]; b.R = mat(b.q);
    V c = (s.lo + s.hi) * .5f, h = (s.hi - s.lo) * .5f; c = b.x + b.R * c; F go = (len(b.v) + len(b.w) * s.reach + 10 * T) * T * 1.2f + s.reach * 1e-3f; go = max(go, b.strayed * 1.5f); b.go = go;
    for (int k = 0; k < 3; k++) { F e = fabs(b.R.r[k].x) * h.x + fabs(b.R.r[k].y) * h.y + fabs(b.R.r[k].z) * h.z + go; bs[i].lo[k] = c[k] - e, bs[i].hi[k] = c[k] + e; }
    bs[i].go = go, bs[i].i = i; }
  sort(bs.begin(), bs.end(), [](const B& a, const B& b) { return a.lo.x < b.lo.x; });
  vector<array<int, 2>> pairs;
  #pragma omp parallel if (bs.size() > 60)
  { vector<array<int, 2>> mine;
    #pragma omp for schedule(dynamic, 64) nowait
    for (size_t i = 0; i < bs.size(); i++) for (size_t j = i + 1; j < bs.size() && bs[j].lo.x <= bs[i].hi.x; j++) {
      const B &a = bs[i], &b = bs[j]; if (a.lo.y > b.hi.y || b.lo.y > a.hi.y || a.lo.z > b.hi.z || b.lo.z > a.hi.z) continue;
      if (!bodies[a.i].there || !bodies[b.i].there || (bodies[a.i].im == 0 && bodies[b.i].im == 0)) continue;
      mine.push_back({min(a.i, b.i), max(a.i, b.i)}); }
    #pragma omp critical
    pairs.insert(pairs.end(), mine.begin(), mine.end()); }
  sort(pairs.begin(), pairs.end());
  vector<F> go(bodies.size()); for (auto& b : bs) go[b.i] = b.go;
  unordered_map<uint64_t, Touch> old; for (auto& t : touches) if (t.on) old[(uint64_t(t.a) << 40) | (uint64_t(t.b) << 16) | t.p] = t;
  vector<vector<Touch>> found(pairs.size());
  #pragma omp parallel for schedule(dynamic, 16) if (pairs.size() > 60)
  for (size_t k = 0; k < pairs.size(); k++) for (int s = 0; s < 2; s++) {
    int ia = pairs[k][s], ib = pairs[k][1 - s]; const Body &a = bodies[ia], &b = bodies[ib]; const Shape &sa = shapes[a.shape], &sb = shapes[b.shape];
    if (sb.points.size() == 1 && sa.points.size() == 1 && s) continue;  // ball and ball: once
    const F m0 = go[ia] + go[ib] + sa.r;
    for (int p = 0; p < int(sa.parts()); p++) { V e; F mid = .5f; V q = back(b.R, a.x + a.R * sa.part_at(p, mid, &e) - b.x); const F half = len(e) / 2, m = m0 + half;
      if (q.x < sb.lo.x - m || q.y < sb.lo.y - m || q.z < sb.lo.z - m || q.x > sb.hi.x + m || q.y > sb.hi.y + m || q.z > sb.hi.z + m) continue;
      if (sb.at(q, nullptr) > m) continue;
      if (half > 0) { V eb = back(b.R, a.R * e), o = q; F best = 1e9; for (int k = 0; k <= 4; k++) { V z = o + eb * (k / 4.f - .5f); F f = sb.at(z, nullptr); if (f < best) best = f, mid = k / 4.f, q = z; } if (best > m0 + half / 4) continue; }
      Touch t{ia, ib, p, q, mid}; auto o = old.find((uint64_t(ia) << 40) | (uint64_t(ib) << 16) | p); if (o != old.end()) t = o->second; else if (tell < 99 && sb.at(q, nullptr) < .7f * sa.r) printf("t %.5f NEW DEEP %d.%d in %d far %.6f go %.6f %.6f v %.3f %.3f was pair %d\n", time, ia, p, ib, sb.at(q, nullptr), go[ia], go[ib], len(a.v), len(b.v), pairset.count({min(ia,ib),max(ia,ib)}) ? 1 : 0);
      found[k].push_back(t); }
  }
  pairset.clear(); for (auto& x : pairs) pairset[{x[0], x[1]}] = 1;
  touches.clear(); for (auto& f : found) touches.insert(touches.end(), f.begin(), f.end());
}
void World::step() {
  const int n = touches.size();
  static vector<array<V, 3>> push; push.assign(n, {});
  static vector<array<F, 2>> rate; rate.assign(n, {});  // what each adds to how fast its two bodies swing, squared
  static vector<char> on; on.assign(n, 0);
  F deep = 0;
  #pragma omp parallel for reduction(max : deep) schedule(static) if (n > 1500)
  for (int i = 0; i < n; i++) {
    Touch& t = touches[i]; Body &a = bodies[t.a], &b = bodies[t.b]; const Shape &sa = shapes[a.shape], &sb = shapes[b.shape];
    V e; V ra = a.R * sa.part_at(t.p, t.s, &e); V at = a.x + ra; V q = back(b.R, at - b.x), g; F far = sb.at(q, &g);
    if (dot(e, e) > 0) {  // where a rod comes nearest: what is nearest to it now, and what of it is nearest to that
      const V eb = back(b.R, a.R * e); const F s1 = clamp(t.s - far * dot(g, eb) / dot(eb, eb), F(0), F(1)), ds = s1 - t.s;
      if (fabs(ds) * len(eb) > 1e-3f * sa.r) { t.s = s1, q = q + eb * ds, at = at + a.R * e * ds, t.hold = t.hold + eb * ds; far = sb.at(q, &g); } }
    const F d = sa.r - far;
    if (tell < 99 && d > .3f * sa.r && t.was < 0) {
      #pragma omp critical
      if (++told < 25) printf("t %.5f jump: %d.%d (shape %d%s, s %.3f, rod %.4f) in %d (shape %d): %.3f to %.3f r, v %.3f w %.1f\n", time, t.a, t.p, a.shape, t.p < int(sa.points.size()) ? "" : " rod", t.s, len(e), t.b, b.shape, t.was, d / sa.r, len(a.v - b.v), len(a.w - b.w)); }
    if (tell < 99 && d > .3f * sa.r && t.was == 9) {
      #pragma omp critical
      if (++told < 25) printf("t %.5f late: %d.%d (shape %d%s, s %.3f, rod %.4f) in %d (shape %d): %.3f r, v %.3f w %.1f\n", time, t.a, t.p, a.shape, t.p < int(sa.points.size()) ? "" : " rod", t.s, len(e), t.b, b.shape, d / sa.r, len(a.v - b.v), len(a.w - b.w)); }
    t.was = d / sa.r;
    if (d < -.05f * sa.r) { t.on = false; continue; }
    const V nn = b.R * g, c = at - nn * (sa.r - d * .5f), ca = c - a.x, cb = c - b.x;
    auto w = [&](const Body& o, V r, V way) { V l = back(o.R, cross(r, way)); return o.im + dot(l, {l.x * o.ii.x, l.y * o.ii.y, l.z * o.ii.z}); };
    // the push grows with its own size, so that a load of any weight stands; what it hangs on is where things are and nothing else
    const F u = d / sa.r, soft = exp(min(max(u, F(0)) / give, F(20))), base = sa.part / (a.im + b.im) * stiff * stiff, K = base * soft;
    const F wa = w(a, ca, nn), wb = w(b, cb, nn);
    rate[i] = {K * wa * (1 + grip), K * wb * (1 + grip)}; on[i] = 2;
    if (d <= 0) { t.on = false; continue; }
    const V v = a.v + cross(a.w, ca) - b.v - cross(b.w, cb); const F vn = dot(v, nn);
    // what a knock leaves of its speed is a matter of the stuff; what lies still loses all it can
    if (!t.on) { const F e = clamp(max(a.e, b.e) * min(F(1), max(F(0), -vn - .05f) / .2f), F(.01f), F(.99f)), le = log(e); t.loss = min(zeta, -le / sqrt(F(M_PI * M_PI) + le * le)); }
    t.loss += (zeta - t.loss) * dt / .01f;
    const F S = max(a.S, rate[i][0]) + max(b.S, rate[i][1]), tau = 2 * t.loss / (sqrt(S) * (1 + 2 * t.loss * sqrt(S) * dt));  // only what is lost knows of the step's length
    on[i] = 1; deep = max(deep, u);
    F p = max(F(0), dt * (base * sa.r * give * (soft - 1) - K * tau * vn));
    // it rubs: a spring from where it took hold
    if (!t.on) t.hold = back(b.R, c - b.x), t.on = true;
    V off = c - b.x - b.R * t.hold; off = off - nn * dot(off, nn); const V vt = v - nn * vn;
    const F mu = sqrt(a.mu * b.mu); V s = (off * (K * grip) + vt * (K * grip * tau)) * -dt; const F sl = len(s);
    if (sl > mu * p) { const F keep = mu * p / sl; s = s * keep, t.hold = back(b.R, c - off * keep - b.x); }  // it slides, and the hold follows
    // it rolls and turns on the spot less and less
    V tw{}; const F ro = a.roll + b.roll; if (ro > 0) { V rel = a.w - b.w; F rl = len(rel); if (rl > 0) { V dir = rel * (1 / rl); auto wr = [&](const Body& o) { V l = back(o.R, dir); return dot(l, {l.x * o.ii.x, l.y * o.ii.y, l.z * o.ii.z}); }; tw = dir * -min(rl / (wr(a) + wr(b)) * min(F(.5), K * (wa + wb) / S), ro * p); } }
    push[i] = {nn * p + s, c, tw};
  }
  for (auto& b : bodies) b.f = b.t = {}, b.S = 0;
  active = 0;
  for (int i = 0; i < n; i++) if (on[i]) { Body &a = bodies[touches[i].a], &b = bodies[touches[i].b]; a.S += rate[i][0], b.S += rate[i][1]; if (on[i] == 2) continue; V p = push[i][0], c = push[i][1]; active++;
    a.f += p, b.f = b.f - p, a.t += cross(c - a.x, p) + push[i][2], b.t = b.t - cross(c - b.x, p) - push[i][2]; }
  for (auto& b : bodies) if (b.im) { if (b.S * dt * dt > allow && level >= tell) { int c = 0, o = -1; F dd = 0; for (int i = 0; i < n; i++) if (on[i] && (touches[i].a == &b - bodies.data() || touches[i].b == &b - bodies.data())) { c++; o = touches[i].a + touches[i].b - (&b - bodies.data()); } printf("t %.5f level %d body %d shape %d with %d (shape %d) touches %d S dt2 %.3g v %.3f w %.1f deep %.3f\n", time, level, int(&b - bodies.data()), b.shape, o, o >= 0 ? bodies[o].shape : -1, c, b.S * dt * dt, len(b.v), len(b.w), deep); if (++told > 30) exit(1); } hardest = b.S * dt * dt <= hardest ? hardest : b.S * dt * dt; }
  deepest = max(deepest, deep); seen = n; tests += n;
  time += dt;
  for (auto& b : bodies) {
    if (b.im == 0) { if (b.led) b.led(time, b), b.R = mat(b.q); continue; }
    if (!b.there) { if (time < b.from) continue; b.there = true; }
    b.v += b.f * b.im + g * dt;
    // turning: along its own axes, what a free top does and what pushes it
    V L = back(b.R, b.w); V T = back(b.R, b.t); V I = b.i;
    V Lm{I.x * L.x, I.y * L.y, I.z * L.z}; V h = cross(L, Lm);
    V m1 = L - V{h.x * b.ii.x, h.y * b.ii.y, h.z * b.ii.z} * (dt / 2); V h2 = cross(m1, {I.x * m1.x, I.y * m1.y, I.z * m1.z});
    L = L + V{(T.x - h2.x * dt) * b.ii.x, (T.y - h2.y * dt) * b.ii.y, (T.z - h2.z * dt) * b.ii.z};
    b.x += b.v * dt; b.q = norm(mul(b.q, spin(L * dt))); b.R = mat(b.q); b.w = b.R * L;
  }
}

/// One period: its steps are halved until nothing reaches further into another than it may.
void World::go() {
  for (auto& b : bodies) b.strayed = 0;
  const auto b0 = bodies; const auto t0 = touches; const double at = time; const F was = deepest;
  vector<F> far(bodies.size(), 0);
  auto anew = [&] { bodies = b0, touches = t0, time = at, again++; for (size_t i = 0; i < bodies.size(); i++) bodies[i].strayed = far[i]; };
  find(); auto t1 = touches; auto b1 = bodies;
  for (;;) {
    dt = T / (base << level), deepest = hardest = 0; for (int i = 0; i < base << level && (hardest <= allow || level == most); i++) step(), small++;  // what goes wrong is left off at once
    if (!(hardest <= allow) && level < most) { bodies = b1, touches = t1, time = at, again++, level++, good = 0; highest = max(highest, level); continue; }
    // who went further than those near were looked for: they are looked for anew
    bool wide = false; for (size_t i = 0; i < bodies.size(); i++) { const Body &a = bodies[i], &o = b0[i]; if (!a.im) continue; const Q d = mul(a.q, {o.q.w, -o.q.x, -o.q.y, -o.q.z}); const F f = len(a.x - o.x) + 2 * len(V{d.x, d.y, d.z}) * shapes[a.shape].reach; if (f > a.go) wide = true, far[i] = f; }
    if (wide) { anew(); strays++; find(); t1 = touches, b1 = bodies; continue; }
    if (level && hardest * 4 < allow * .7f && ++good >= 12) level--, good = 0;
    deepest = max(deepest, was); return;
  }
}
// ---- Looking -----------------------------------------------------------------------------------------------------------
struct Look { V eye{1.2f, -2.2f, 1.0f}, at{0, 0, .3f}; F wide = 40; int W = 640, H = 360; F ground = 3; };
void draw(const World& w, const Look& l, const string& file) {
  const int S = 2, W = l.W * S, H = l.H * S, D = 1024;
  auto raster = [&](int W, int H, vector<F>& z, vector<int>* id, auto place, auto only) {
    vector<array<V, 3>> tri; vector<int> who; int n = 0;
    for (size_t i = 0; i < w.bodies.size(); i++) { const Body& b = w.bodies[i]; if (!b.there || !only(i)) continue; const Mesh& m = w.shapes[b.shape].mesh;
      for (auto f : m.f) { array<V, 3> t; bool ok = true; for (int k = 0; k < 3; k++) { t[k] = place(b.x + b.R * m.p[f[k]]); if (!(t[k].z > 0)) ok = false; } if (ok) tri.push_back(t), who.push_back(int(i)); n++; } }
    #pragma omp parallel for schedule(static, 8)
    for (int y0 = 0; y0 < H; y0 += 16) for (size_t t = 0; t < tri.size(); t++) { V a = tri[t][0], b = tri[t][1], c = tri[t][2];
      F lo = min({a.y, b.y, c.y}), hi = max({a.y, b.y, c.y}); if (hi < y0 || lo > y0 + 16) continue; F ar = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); if (ar == 0) continue;
      int x0 = max(0, int(min({a.x, b.x, c.x}))), x1 = min(W - 1, int(max({a.x, b.x, c.x})) + 1);
      for (int y = max(y0, int(lo)); y < min({y0 + 16, H, int(hi) + 2}); y++) for (int x = x0; x <= x1; x++) { F px = x + .5f, py = y + .5f;
        F u = ((px - a.x) * (c.y - a.y) - (py - a.y) * (c.x - a.x)) / ar, v = ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x)) / ar; if (u < 0 || v < 0 || u + v > 1) continue;
        F q = 1 / (1 / a.z + u * (1 / b.z - 1 / a.z) + v * (1 / c.z - 1 / a.z)); size_t k = size_t(y) * W + x; if (q < z[k]) { z[k] = q; if (id) (*id)[k] = who[t]; } } } };
  V f = unit(l.at - l.eye), r = unit(cross(f, {0, 0, 1})), u = cross(r, f); F k = W / 2 / tan(l.wide * F(M_PI) / 360);
  vector<F> z(size_t(W) * H, 1e9f); vector<int> id(z.size(), -1);
  raster(W, H, z, &id, [&](V p) { V d = p - l.eye; F q = dot(d, f); return V{W / 2 + k * dot(d, r) / q, H / 2 - k * dot(d, u) / q, q > .02f ? q : -1}; }, [](int) { return true; });
  V sun = unit(V{-.5f, -.55f, 1.1f}), sr = unit(cross(sun, {0, 1, 0})), su = cross(sr, sun); F sk = D / (2 * l.ground); vector<F> sz(D * D, 1e9f);
  raster(D, D, sz, nullptr, [&](V p) { V d = p - l.at; return V{D / 2 + sk * dot(d, sr), D / 2 + sk * dot(d, su), 100 - dot(d, sun)}; }, [&](int i) { return true; });
  vector<unsigned char> out(size_t(l.W) * l.H * 3);
  auto world = [&](int x, int y, F q) { return l.eye + (f + r * ((x + .5f - W / 2) / k) + u * (-(y + .5f - H / 2) / k)) * q; };
  #pragma omp parallel for
  for (int y = 0; y < l.H; y++) for (int x = 0; x < l.W; x++) { V sum{};
    for (int j = 0; j < S; j++) for (int i = 0; i < S; i++) { int X = x * S + i, Y = y * S + j; size_t c = size_t(Y) * W + X; if (id[c] < 0) { sum += V{.86f, .88f, .9f}; continue; }
      V p = world(X, Y, z[c]); const Body& b = w.bodies[id[c]]; V q = back(b.R, p - b.x), g; const Shape& s = w.shapes[b.shape]; F e = s.reach * 2e-3f;
      g = unit(V{s.exact({q.x + e, q.y, q.z}) - s.exact({q.x - e, q.y, q.z}), s.exact({q.x, q.y + e, q.z}) - s.exact({q.x, q.y - e, q.z}), s.exact({q.x, q.y, q.z + e}) - s.exact({q.x, q.y, q.z - e})});
      V n = b.R * g, d = p + n * (l.ground * 2e-3f) - l.at; F lit = max(F(0), dot(n, sun)), sh = 0; F a = D / 2 + sk * dot(d, sr), bb = D / 2 + sk * dot(d, su), h = 100 - dot(d, sun);
      for (int m = -1; m < 2; m++) for (int o = -1; o < 2; o++) { int A = int(a) + m, B = int(bb) + o; sh += A < 0 || B < 0 || A >= D || B >= D || sz[B * D + A] > h - l.ground * 1e-3f; }
      F tone = .35f + .15f * n.z + .75f * lit * sh / 9; sum += b.color * tone; }
    for (int c = 0; c < 3; c++) out[(size_t(y) * l.W + x) * 3 + c] = (unsigned char)(255 * pow(clamp(sum[c] / (S * S), F(0), F(1)), 1 / 2.2f)); }
  FILE* o = fopen(file.c_str(), "wb"); fprintf(o, "P6 %d %d 255\n", l.W, l.H); fwrite(out.data(), 1, out.size(), o); fclose(o);
}
#include "scenes.h"
int main(int c, char** v) {
  map<string, string> o; string scene = c > 1 ? v[1] : "tower"; for (int i = 2; i < c; i++) { string a = v[i]; size_t e = a.find('='); o[a.substr(0, e)] = e == string::npos ? "1" : a.substr(e + 1); }
  auto num = [&](const char* k, double d) { return o.count(k) ? atof(o[k].c_str()) : d; };
  World w; Look l; F secs = 3; w.T = 1 / num("rate", 600), w.base = num("base", 10), w.most = num("most", 6), w.allow = num("allow", w.allow), w.dt = w.T / w.base; w.tell = num("tell", 99), w.give = num("give", w.give), w.stiff = num("stiff", w.stiff), w.zeta = num("zeta", w.zeta), w.grip = num("grip", w.grip), w.soon = num("soon", w.soon), w.period = num("period", w.period);
  make(scene, w, l, secs, num); secs = num("secs", secs); if (o.count("bounce")) for (auto& b : w.bodies) b.e = num("bounce", 0); if (o.count("mu")) for (auto& b : w.bodies) b.mu = num("mu", 0);
  if (o.count("norods")) for (auto& x : w.shapes) x.rods.clear();
  l.W = num("w", l.W), l.H = l.W * 9 / 16; const int fps = num("fps", 30), subs = lround(1 / (w.T * fps)); const string dir = o.count("out") ? o["out"] : "";
  size_t pts = 0; for (auto& b : w.bodies) pts += w.shapes[b.shape].parts(); printf("%s: %zu bodies, %zu parts, step %.3f ms, %d a frame\n", scene.c_str(), w.bodies.size(), pts, w.dt * 1e3, subs * w.base);
  if (o.count("dump")) {  // for the engine's own solver (cpp/sim/tools/pld_sim_stiff.cpp)
    FILE* f = fopen(o["dump"].c_str(), "w"); fprintf(f, "%zu %zu %.9g %.9g %.9g %.9g\n", w.shapes.size(), w.bodies.size(), secs, w.g.x, w.g.y, w.g.z); const bool mesh = num("mesh", 0);
    for (auto& s : w.shapes) { fprintf(f, "%d %.9g %.9g %.9g %zu %zu\n", mesh && s.kind != 0 ? 3 : s.kind, s.size.x, s.size.y, s.size.z, s.mesh.p.size(), s.mesh.f.size()); for (V p : s.mesh.p) fprintf(f, "%.9g %.9g %.9g\n", p.x, p.y, p.z); for (auto& t : s.mesh.f) fprintf(f, "%d %d %d\n", t[0], t[1], t[2]); }
    for (auto& b : w.bodies) fprintf(f, "%d %.9g %.9g %.9g %.9g  %.9g %.9g %.9g  %.9g %.9g %.9g %.9g  %.9g %.9g %.9g  %.9g %.9g %.9g  %.9g\n", b.shape, b.m, b.mu, b.e, b.roll, b.x.x, b.x.y, b.x.z, b.q.w, b.q.x, b.q.y, b.q.z, b.v.x, b.v.y, b.v.z, b.w.x, b.w.y, b.w.z, b.there ? 0 : b.from);
    fclose(f); return 0; }
  FILE* poses = o.count("poses") ? fopen(o["poses"].c_str(), "rb") : nullptr;
  auto t0 = chrono::steady_clock::now(); vector<V> was; vector<V> first; for (auto& b : w.bodies) first.push_back(b.x);
  for (int f = 0; f <= secs * fps; f++) {
    if (poses) { vector<float> n(13 * w.bodies.size()); if (fread(n.data(), 4, n.size(), poses) != n.size()) break; for (size_t i = 0; i < w.bodies.size(); i++) { Body& b = w.bodies[i]; const float* p = &n[13 * i]; b.x = {p[0], p[1], p[2]}, b.q = norm({p[6], p[3], p[4], p[5]}), b.v = {p[7], p[8], p[9]}, b.w = {p[10], p[11], p[12]}, b.R = mat(b.q); if (!b.there && float(f) / fps >= b.from) b.there = true; } }
    else if (f) for (int s = 0; s < subs; s++) w.go();
    if (!dir.empty()) { char n[64]; snprintf(n, 64, "/f%04d.ppm", f); draw(w, l, dir + n); }
    if (f % max(1, int(fps * num("say", .5))) == 0) { double e = 0; F fast = 0, moved = 0, mx = 0; int up = 0;
      for (size_t i = 0; i < w.bodies.size(); i++) { auto& b = w.bodies[i]; if (!b.im || !b.there) continue; V L = back(b.R, b.w); e += .5 * b.m * dot(b.v, b.v) + .5 * (b.i.x * L.x * L.x + b.i.y * L.y * L.y + b.i.z * L.z * L.z) - b.m * dot(w.g, b.x); fast = max(fast, len(b.v) + len(b.w) * w.shapes[b.shape].reach); if (was.size()) mx = max(mx, len(b.x - was[i])); moved = max(moved, len(b.x - first[i])); up++; }
      was.clear(); for (auto& b : w.bodies) was.push_back(b.x);
      printf("%6.2f s  energy %11.5f J  fastest %9.6f m/s  since last %9.6f mm  since start %8.3f mm  deepest %.3f of r  touching %zu of %zu  level %d (most %d), again %zu, steps %zu strays %zu %.1f s\n", double(f) / fps, e, fast, mx * 1e3, moved * 1e3, w.deepest, w.active, w.seen, w.level, w.highest, w.again, w.small, w.strays, chrono::duration<double>(chrono::steady_clock::now() - t0).count()); w.deepest = 0, w.again = w.small = w.strays = 0, w.highest = w.level; fflush(stdout); }
  }
  double sec = chrono::duration<double>(chrono::steady_clock::now() - t0).count(); printf("%.1f s, %.3g pair steps, %.3g a second\n", sec, w.tests, w.tests / sec);
  if (o.count("say_bodies")) for (auto& b : w.bodies) printf("  %.4f %.4f %.4f | %.5f %.5f %.5f %.5f\n", b.x.x, b.x.y, b.x.z, b.q.w, b.q.x, b.q.y, b.q.z);
}
