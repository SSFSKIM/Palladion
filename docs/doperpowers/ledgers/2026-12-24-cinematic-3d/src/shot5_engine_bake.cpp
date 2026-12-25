// Rays for the engine's shot 5: what the painter's sun and the open sky see from a place. g++ -O3 -march=native -ffast-math -fopenmp -shared -fPIC -std=c++17
#include <cmath>
#include <algorithm>
#include <vector>
#include <cstdint>
#include <omp.h>
struct V { float x, y, z; }; static inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; } static inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; } static inline V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; } static inline V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; } static inline V unit(V a) { return a * (1.f / (sqrtf(dot(a, a)) + 1e-12f)); }
static inline float at(V a, int k) { return (&a.x)[k]; }
struct Node { V lo, hi; int left, count, first; }; struct Tri { V a, e1, e2; int id; };
static std::vector<Node> N; static std::vector<Tri> T;
static void grow(V &lo, V &hi, V p) { lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}; hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)}; }
static inline V mid(const Tri &t) { return t.a + (t.e1 + t.e2) * .3333f; }
static void split(int n, int first, int count) {
    V lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9}, cl = lo, ch = hi; for (int i = first; i < first + count; i++) { grow(lo, hi, T[i].a); grow(lo, hi, T[i].a + T[i].e1); grow(lo, hi, T[i].a + T[i].e2); grow(cl, ch, mid(T[i])); }
    N[n].lo = lo, N[n].hi = hi, N[n].first = first, N[n].count = count, N[n].left = -1; if (count <= 4) return; V d = ch - cl; int k = d.x > d.y ? (d.x > d.z ? 0 : 2) : (d.y > d.z ? 1 : 2); if (at(d, k) < 1e-6f) return;
    const int B = 12; int c[B] = {}; V bl[B], bh[B]; for (int i = 0; i < B; i++) bl[i] = {1e9, 1e9, 1e9}, bh[i] = {-1e9, -1e9, -1e9}; auto bin = [&](const Tri &t) { return std::min(B - 1, int((at(mid(t), k) - at(cl, k)) / at(d, k) * B)); }; for (int i = first; i < first + count; i++) { int b = bin(T[i]); c[b]++; grow(bl[b], bh[b], T[i].a); grow(bl[b], bh[b], T[i].a + T[i].e1); grow(bl[b], bh[b], T[i].a + T[i].e2); }
    auto area = [](V a, V b) { V d = b - a; return d.x < 0 ? 0.f : d.x * d.y + d.y * d.z + d.z * d.x; }; float best = 1e30f; int cut = -1; for (int s = 1; s < B; s++) { V l{1e9, 1e9, 1e9}, h{-1e9, -1e9, -1e9}, l2 = l, h2 = h; int a = 0, b = 0; for (int i = 0; i < B; i++) if (c[i]) { if (i < s) { a += c[i]; grow(l, h, bl[i]); grow(l, h, bh[i]); } else { b += c[i]; grow(l2, h2, bl[i]); grow(l2, h2, bh[i]); } } if (!a || !b) continue; float cost = area(l, h) * a + area(l2, h2) * b; if (cost < best) best = cost, cut = s; } if (cut < 0) return;
    int m = int(std::partition(T.begin() + first, T.begin() + first + count, [&](const Tri &t) { return bin(t) < cut; }) - T.begin()); int l = (int)N.size(); N.resize(l + 2); N[n].left = l; N[n].count = 0; split(l, first, m - first); split(l + 1, m, first + count - m);
}
static bool trace(V o, V d, float far, float *hit = nullptr, int *id = nullptr, float *bu = nullptr, float *bv = nullptr) {
    V inv{1 / (fabsf(d.x) < 1e-12f ? 1e-12f : d.x), 1 / (fabsf(d.y) < 1e-12f ? 1e-12f : d.y), 1 / (fabsf(d.z) < 1e-12f ? 1e-12f : d.z)}; int st[96], sp = 0; st[sp++] = 0; bool got = false;
    while (sp) { const Node &n = N[st[--sp]]; float x0 = (n.lo.x - o.x) * inv.x, x1 = (n.hi.x - o.x) * inv.x, y0 = (n.lo.y - o.y) * inv.y, y1 = (n.hi.y - o.y) * inv.y, z0 = (n.lo.z - o.z) * inv.z, z1 = (n.hi.z - o.z) * inv.z; float a = std::max(std::max(std::min(x0, x1), std::min(y0, y1)), std::max(std::min(z0, z1), 0.f)), b = std::min(std::min(std::max(x0, x1), std::max(y0, y1)), std::min(std::max(z0, z1), far)); if (a > b) continue;
        if (n.left >= 0) { const Node &l = N[n.left]; int k = fabsf(d.x) > fabsf(d.y) ? (fabsf(d.x) > fabsf(d.z) ? 0 : 2) : (fabsf(d.y) > fabsf(d.z) ? 1 : 2); bool near = (at(l.lo, k) + at(l.hi, k) < at(N[n.left + 1].lo, k) + at(N[n.left + 1].hi, k)) == (at(d, k) > 0); st[sp++] = n.left + (near ? 1 : 0); st[sp++] = n.left + (near ? 0 : 1); continue; }
        for (int i = n.first; i < n.first + n.count; i++) { const Tri &t = T[i]; V p = cross(d, t.e2); float det = dot(t.e1, p); if (fabsf(det) < 1e-12f) continue; float q = 1 / det; V s = o - t.a; float u = dot(s, p) * q; if (u < 0 || u > 1) continue; V r = cross(s, t.e1); float v = dot(d, r) * q; if (v < 0 || u + v > 1) continue; float h = dot(t.e2, r) * q; if (h > 0 && h < far) { if (!hit) return true; far = h; got = true; *hit = h; if (id) *id = t.id, *bu = u, *bv = v; } } }
    return got;
}
static inline float r01(uint32_t &s) { s = s * 747796405u + 2891336453u; uint32_t w = ((s >> ((s >> 28) + 4)) ^ s) * 277803737u; return ((w >> 22) ^ w) * 2.3283064e-10f; }
extern "C" {
void build(int nt, const float *P, const int *I) { T.resize(nt); for (int i = 0; i < nt; i++) { V a{P[I[i * 3] * 3], P[I[i * 3] * 3 + 1], P[I[i * 3] * 3 + 2]}, b{P[I[i * 3 + 1] * 3], P[I[i * 3 + 1] * 3 + 1], P[I[i * 3 + 1] * 3 + 2]}, c{P[I[i * 3 + 2] * 3], P[I[i * 3 + 2] * 3 + 1], P[I[i * 3 + 2] * 3 + 2]}; T[i] = {a, b - a, c - a, i}; } N.clear(); N.reserve(nt); N.resize(1); split(0, 0, nt); }
// arrives: the share of a ball of light of radius `r` that is seen; open: of the half of the sky over the normal, how much is free as far as `reach`. two: a leaf, lit from either side
void light(int n, const float *P, const float *Nn, const float *sun, float r, int two, int rays, float reach, float *arrives, float *open, int threads) {
#pragma omp parallel for schedule(dynamic, 256) num_threads(threads)
    for (int i = 0; i < n; i++) { V p{P[i * 3], P[i * 3 + 1], P[i * 3 + 2]}, m = unit({Nn[i * 3], Nn[i * 3 + 1], Nn[i * 3 + 2]}), s{sun[0], sun[1], sun[2]}; uint32_t h = i * 9781u + 7; V L = unit(s - p); V side = (two && dot(L, m) < 0) ? m * -1.f : m; V o = p + side * .04f + L * .06f; int k = 0; for (int j = 0; j < rays; j++) { float z = r01(h) * 2 - 1, a = 6.2831853f * r01(h), q = sqrtf(1 - z * z); V d = s + V{q * cosf(a), q * sinf(a), z} * r - o; k += !trace(o, d, .999f); } arrives[i] = float(k) / rays;
        V u = unit(fabsf(m.x) > .7f ? cross(m, {0, 1, 0}) : cross(m, {1, 0, 0})), w = cross(m, u); k = 0; o = p + m * .05f; for (int j = 0; j < rays; j++) { float a = 6.2831853f * r01(h), q = r01(h), c = sqrtf(1 - q); q = sqrtf(q); V d = u * (q * cosf(a)) + w * (q * sinf(a)) + m * c; k += !trace(o, d, reach); } open[i] = float(k) / rays; }
}
// seen: 1 where the straight line from the eye meets nothing before the place (`slack` metres short of it)
void seen(int n, const float *P, const float *eye, float slack, unsigned char *out, int threads) {
#pragma omp parallel for schedule(dynamic, 256) num_threads(threads)
    for (int i = 0; i < n; i++) { V e{eye[0], eye[1], eye[2]}, d = V{P[i * 3], P[i * 3 + 1], P[i * 3 + 2]} - e; float l = sqrtf(dot(d, d)); out[i] |= !trace(e, d * (1 / l), l - slack); }
}
// first hits of lines of sight: distance (0 where none), triangle, its shares
void hits(int n, const float *O, const float *D, float *t, int *id, float *uv, int threads) {
#pragma omp parallel for schedule(dynamic, 256) num_threads(threads)
    for (int i = 0; i < n; i++) { float h = 0, u = 0, v = 0; int k = -1; trace({O[i * 3], O[i * 3 + 1], O[i * 3 + 2]}, {D[i * 3], D[i * 3 + 1], D[i * 3 + 2]}, 1e9f, &h, &k, &u, &v); t[i] = k < 0 ? 0 : h; id[i] = k; uv[i * 2] = u; uv[i * 2 + 1] = v; }
}
}
