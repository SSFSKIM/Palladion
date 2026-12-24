// The exact picture of lines in space, by counting: every pixel has PxP places, every place sees the scene at T instants. At one place and
// one instant a line is the round tube that it is (the union of its pieces, so a curve never counts twice), whatever is nearer comes first,
// and what is seen through it adds up in the order of depth. Light is averaged over the instants at a place, then developed, then averaged
// over the places (root I4).
//   truth CASE.bin OUT.bin PLACES|4 INSTANTS wide|strict lines|none      PLACES 4: the raster's four places (what is drawn today)
// wide: a line narrower than a pixel is a pixel wide and as much fainter. OUT: W*H float4 developed (display-linear), then W*H float4 of the
// mean light and cover before the look; with "none" also W*H*4 depths at the middle of the shutter.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
struct V3 { float r, g, b; };
static V3 film(V3 c) {  // shaders/view3d/developed.slang, DEVELOP_FILM
    static const float in[9] = {0.544814746, 0.373787398, 0.0813978551, 0.140416948, 0.754137555, 0.105445497, 0.0888104196, 0.178871756, 0.732317824};
    static const float out[9] = {1.29171069, -0.259251839, -0.0324588477, -0.205037121, 1.23749597, -0.0324588477, -0.205037121, -0.259251839, 1.46428896};
    static const float back[9] = {1.660491, -0.587641139, -0.0728498633, -0.124550475, 1.1328999, -0.0083494226, -0.0181507634, -0.100578898, 1.11872966};
    auto mul = [](const float* m, const float* v, float* o) { for (int i = 0; i < 3; ++i) o[i] = m[3 * i] * v[0] + m[3 * i + 1] * v[1] + m[3 * i + 2] * v[2]; };
    float v[3] = {std::max(c.r, 0.f), std::max(c.g, 0.f), std::max(c.b, 0.f)}, a[3], y[3], o[3];
    mul(in, v, a);
    for (int i = 0; i < 3; ++i) {
        const float x = std::clamp((std::log2(std::max(a[i], 1e-10f)) + 12.969008f) / 16.499999f, 0.f, 1.f);
        float p = x * -17.86f + 78.01f; p = p * x - 126.7f, p = p * x + 92.06f, p = p * x - 28.72f, p = p * x + 4.361f, p = p * x - 0.1718f, p = p * x + 0.002857f;
        y[i] = std::pow(std::max(p, 0.f), 1.2f);
    }
    mul(out, y, a); for (float& x : a) x = std::pow(std::max(x, 0.f), 2.2f);
    mul(back, a, o); return {std::clamp(o[0], 0.f, 1.f), std::clamp(o[1], 0.f, 1.f), std::clamp(o[2], 0.f, 1.f)};
}
struct Head { int32_t magic, w, h, t, n, m, nsph, npane; float f, cx, cy, haze, hr, hg, hb, wall, wr, wg, wb, br, bg, bb, split, dr, dg, db; };
struct Pane { float x0, y0, x1, y1, z, r, g, b, a; };
struct Piece { int32_t a, b, curve, pad; };
int main(int argc, char** argv) {
    if (argc < 7) return std::fprintf(stderr, "truth CASE OUT PLACES INSTANTS wide|strict lines|none\n"), 1;
    std::FILE* f = std::fopen(argv[1], "rb"); Head H; auto rd = [&](void* p, size_t n) { if (n && std::fread(p, 1, n, f) != n) std::exit(2); };
    if (!f) return 2; rd(&H, sizeof H);
    const int W = H.w, HT = H.h, K = H.t; const bool msaa = std::atoi(argv[3]) == 4; const int S = msaa ? 4 : std::atoi(argv[3]), P = msaa ? 4 : S * S, T = std::atoi(argv[4]); const bool wide = !std::strcmp(argv[5], "wide"), lines = !std::strcmp(argv[6], "lines");
    std::vector<float> pts(size_t(K) * H.n * 4), col(size_t(H.n) * 4), sph(size_t(H.nsph) * K * 4), scol(size_t(H.nsph) * 4); std::vector<Piece> pc(H.m); std::vector<Pane> pn(H.npane);
    rd(pts.data(), pts.size() * 4), rd(col.data(), col.size() * 4), rd(pc.data(), pc.size() * 16), rd(sph.data(), sph.size() * 4), rd(scol.data(), scol.size() * 4), rd(pn.data(), pn.size() * sizeof(Pane)); std::fclose(f);
    if (!lines) pc.clear();
    std::vector<int> many(H.m + 1); for (const Piece& p : pc) ++many[p.curve];
    static const float four[4][2] = {{.375f, .125f}, {.875f, .375f}, {.125f, .625f}, {.625f, .875f}};
    // places of a pixel, and per row of places
    std::vector<float> out(size_t(W) * HT * 4), mean(size_t(W) * HT * 4), depth(lines ? 0 : size_t(W) * HT * 4);
    const int B = 8, bands = (HT + B - 1) / B; std::atomic<int> next{0};
    auto pose = [&](const float* base, int stride, int n, float t, int i, float* o) { const float x = t * (K - 1); const int k = std::min(int(x), K - 2); const float u = K > 1 ? x - k : 0; const float *a = base + (size_t(K > 1 ? k : 0) * n + i) * stride, *b = K > 1 ? a + size_t(n) * stride : a; for (int j = 0; j < stride; ++j) o[j] = a[j] + (b[j] - a[j]) * u; };
    auto work = [&] {
        struct Hit { float z; int curve; float r, g, b, a; int next; };
        std::vector<int> head; std::vector<Hit> pool; std::vector<float> acc, zs, own;
        for (int band; (band = next++) < bands;) {
            const int y0 = band * B, y1 = std::min(HT, y0 + B), n = (y1 - y0) * W; head.assign(size_t(n) * P, -1), acc.assign(size_t(n) * P * 4, 0);
            std::vector<int> mine; for (int j = 0; j < int(pc.size()); ++j) { float lo = 1e9, hi = -1e9, ww = 1; for (int k = 0; k < K; ++k) for (int e : {pc[j].a, pc[j].b}) { const float* p = &pts[(size_t(k) * H.n + e) * 4]; lo = std::min(lo, p[1]), hi = std::max(hi, p[1]), ww = std::max(ww, p[3]); } if (hi + ww / 2 >= y0 && lo - ww / 2 <= y1) mine.push_back(j); }
            for (int it = 0; it < T; ++it) {
                const float t = (it + .5f) / T; pool.clear(); std::fill(head.begin(), head.end(), -1);
                for (int j : mine) {
                    float a[4], b[4]; pose(pts.data(), 4, H.n, t, pc[j].a, a), pose(pts.data(), 4, H.n, t, pc[j].b, b); if (a[2] <= .01f || b[2] <= .01f) continue;
                    const float *ca = &col[pc[j].a * 4], *cb = &col[pc[j].b * 4], wm = std::max(std::max(a[3], b[3]), wide ? 1.f : 0.f) / 2;
                    const float dx = b[0] - a[0], dy = b[1] - a[1], q = dx * dx + dy * dy;
                    const int px0 = std::max(0, int(std::floor(std::min(a[0], b[0]) - wm))), px1 = std::min(W - 1, int(std::floor(std::max(a[0], b[0]) + wm))), py0 = std::max(y0, int(std::floor(std::min(a[1], b[1]) - wm))), py1 = std::min(y1 - 1, int(std::floor(std::max(a[1], b[1]) + wm)));
                    for (int y = py0; y <= py1; ++y) for (int x = px0; x <= px1; ++x) for (int s = 0; s < P; ++s) {
                        const float X = x + (msaa ? four[s][0] : (s % S + .5f) / S) - a[0], Y = y + (msaa ? four[s][1] : (s / S + .5f) / S) - a[1];
                        const float u = q > 1e-12f ? std::clamp((X * dx + Y * dy) / q, 0.f, 1.f) : 0, ex = X - u * dx, ey = Y - u * dy, w = a[3] + (b[3] - a[3]) * u, we = wide ? std::max(w, 1.f) : w;
                        if (ex * ex + ey * ey > we * we / 4) continue;
                        const float z = a[2] + (b[2] - a[2]) * u, al = (ca[3] + (cb[3] - ca[3]) * u) * (w / we) * (many[pc[j].curve] > 1 ? 1.f : w / we + (1 - w / we) * std::min(1.f, std::sqrt(q))); int& h = head[size_t((y - y0) * W + x) * P + s];
                        int k = h; while (k >= 0 && pool[k].curve != pc[j].curve) k = pool[k].next;
                        if (k >= 0) { if (pool[k].z <= z) continue; } else { pool.push_back({}), k = int(pool.size()) - 1, pool[k].next = h, pool[k].curve = pc[j].curve, h = k; }
                        pool[k].z = z, pool[k].r = ca[0] + (cb[0] - ca[0]) * u, pool[k].g = ca[1] + (cb[1] - ca[1]) * u, pool[k].b = ca[2] + (cb[2] - ca[2]) * u, pool[k].a = al;
                    }
                }
                std::vector<float> sp(H.nsph * 4); for (int i = 0; i < H.nsph; ++i) { const float x = t * (K - 1); const int k = std::min(int(x), std::max(K - 2, 0)); const float u = K > 1 ? x - k : 0; for (int j = 0; j < 4; ++j) sp[i * 4 + j] = sph[(size_t(i) * K + k) * 4 + j] * (1 - u) + (K > 1 ? sph[(size_t(i) * K + k + 1) * 4 + j] * u : 0); }
                std::vector<Hit> ls;
                for (int y = y0; y < y1; ++y) for (int x = 0; x < W; ++x) for (int s = 0; s < P; ++s) {
                    const float X = x + (msaa ? four[s][0] : (s % S + .5f) / S), Y = y + (msaa ? four[s][1] : (s / S + .5f) / S); const size_t at = size_t((y - y0) * W + x) * P + s;
                    float z = 1e9, r = 0, g = 0, b = 0, w = 0; if (H.wall > 0) z = H.wall, r = X < H.split ? H.wr : H.dr, g = X < H.split ? H.wg : H.dg, b = X < H.split ? H.wb : H.db, w = 1;
                    for (int i = 0; i < H.nsph; ++i) {
                        const float dx = (X - H.cx) / H.f, dy = (Y - H.cy) / H.f, *c = &sp[i * 4], A = dx * dx + dy * dy + 1, Bq = dx * c[0] + dy * c[1] + c[2], C = c[0] * c[0] + c[1] * c[1] + c[2] * c[2] - c[3] * c[3], D = Bq * Bq - A * C; if (D < 0) continue;
                        const float d = (Bq - std::sqrt(D)) / A; if (d > z || d < .01f) continue; const float nx = (dx * d - c[0]) / c[3], ny = (dy * d - c[1]) / c[3], nz = (d - c[2]) / c[3], l = std::max(0.f, nx * -.5f + ny * -.6f + nz * -.62f) * .9f + .06f; z = d, r = scol[i * 4] * l, g = scol[i * 4 + 1] * l, b = scol[i * 4 + 2] * l, w = 1;
                    }
                    if (!lines && it == T / 2 && s < 4 && msaa) depth[(size_t(y) * W + x) * 4 + s] = z;
                    float seen = 1, R = 0, G = 0, Bl = 0, cov = 0; const float haze = H.haze;
                    ls.clear(); for (int k = head[at]; k >= 0; k = pool[k].next) if (pool[k].z < z) ls.push_back(pool[k]);
                    for (const Pane& p : pn) if (X >= p.x0 && X < p.x1 && Y >= p.y0 && Y < p.y1 && p.z < z) ls.push_back({p.z, -1, p.r, p.g, p.b, p.a, 0});
                    if (ls.size() > 1) std::sort(ls.begin(), ls.end(), [](const Hit& a, const Hit& b) { return a.z < b.z; });
                    auto lay = [&](float z, float a, float r, float g, float b) { const float D = haze > 0 ? std::exp(-haze * z) : 1, k = seen * a; R += k * (r * D + H.hr * (1 - D)), G += k * (g * D + H.hg * (1 - D)), Bl += k * (b * D + H.hb * (1 - D)), cov += k, seen -= k; };
                    for (const Hit& h : ls) lay(h.z, h.a, h.r, h.g, h.b); if (w > 0) lay(z, 1, r, g, b);
                    float* a = &acc[at * 4]; a[0] += R / T, a[1] += G / T, a[2] += Bl / T, a[3] += cov / T;
                }
            }
            for (int y = y0; y < y1; ++y) for (int x = 0; x < W; ++x) {
                float o[4] = {}, m[4] = {};
                for (int s = 0; s < P; ++s) {
                    const float* a = &acc[(size_t((y - y0) * W + x) * P + s) * 4]; const float w = std::min(a[3], 1.f); const V3 p = film({a[0], a[1], a[2]}), q = w > 1e-6f ? film({a[0] / w, a[1] / w, a[2] / w}) : V3{0, 0, 0}; const float bg[3] = {H.br, H.bg, H.bb}, pp[3] = {p.r, p.g, p.b}, qq[3] = {q.r, q.g, q.b};
                    for (int c = 0; c < 3; ++c) o[c] += ((1 - w) * bg[c] + (1 - bg[c]) * pp[c] + bg[c] * w * qq[c]) / P; for (int c = 0; c < 4; ++c) m[c] += a[c] / P;
                }
                std::memcpy(&out[(size_t(y) * W + x) * 4], o, 16), std::memcpy(&mean[(size_t(y) * W + x) * 4], m, 16);
            }
        }
    };
    std::vector<std::thread> th; const int nt = std::getenv("THREADS") ? std::atoi(std::getenv("THREADS")) : int(std::thread::hardware_concurrency()); for (int i = 0; i < nt; ++i) th.emplace_back(work); for (auto& t : th) t.join();
    std::FILE* o = std::fopen(argv[2], "wb"); std::fwrite(out.data(), 4, out.size(), o), std::fwrite(mean.data(), 4, mean.size(), o); if (!lines) std::fwrite(depth.data(), 4, depth.size(), o); std::fclose(o); return 0;
}
