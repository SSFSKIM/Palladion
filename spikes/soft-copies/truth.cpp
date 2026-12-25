// The exact picture of many soft copies, by counting: every pixel has S x S places, every place sees the scene at T instants; what lies over it at an instant is laid in the
// order of its depth there, whatever copy it is of. Light is averaged over the instants at a place, then developed, then averaged over the places (root I4).
//   truth CASE OUT exact|today|solids PLACES_A_SIDE INSTANTS [x0 y0 w h]
// ORDER=mid in the environment: copies are laid in the order of their middles' depths, all else exact: what crossing costs.
// today: the raster's four places, one read of the picture a pixel at its middle with the mip that fits, INSTANTS in the middle of their intervals.
// OUT: float4 developed (display-linear), then float4 of the mean light and cover before the look; with "solids" also four depths a pixel, of the raster's places at the middle of the shutter.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
struct V3 { float r, g, b; };
static V3 film(V3 c) {  // shaders/view3d/developed.slang, DEVELOP_FILM
    static const float in[9] = {0.544814746, 0.373787398, 0.0813978551, 0.140416948, 0.754137555, 0.105445497, 0.0888104196, 0.178871756, 0.732317824};
    static const float out[9] = {1.29171069, -0.259251839, -0.0324588477, -0.205037121, 1.23749597, -0.0324588477, -0.205037121, -0.259251839, 1.46428896};
    static const float back[9] = {1.660491, -0.587641139, -0.0728498633, -0.124550475, 1.1328999, -0.0083494226, -0.0181507634, -0.100578898, 1.11872966};
    auto mul = [](const float* m, const float* v, float* o) { for (int i = 0; i < 3; ++i) o[i] = m[3 * i] * v[0] + m[3 * i + 1] * v[1] + m[3 * i + 2] * v[2]; };
    float v[3] = {std::max(c.r, 0.f), std::max(c.g, 0.f), std::max(c.b, 0.f)}, a[3], y[3], o[3]; mul(in, v, a);
    for (int i = 0; i < 3; ++i) { const float x = std::clamp((std::log2(std::max(a[i], 1e-10f)) + 12.969008f) / 16.499999f, 0.f, 1.f); float p = x * -17.86f + 78.01f; p = p * x - 126.7f, p = p * x + 92.06f, p = p * x - 28.72f, p = p * x + 4.361f, p = p * x - 0.1718f, p = p * x + 0.002857f; y[i] = std::pow(std::max(p, 0.f), 1.2f); }
    mul(out, y, a); for (float& x : a) x = std::pow(std::max(x, 0.f), 2.2f);
    mul(back, a, o); return {std::clamp(o[0], 0.f, 1.f), std::clamp(o[1], 0.f, 1.f), std::clamp(o[2], 0.f, 1.f)};
}
struct Head { int32_t magic, w, h, k, n, ns, np, side; float f, cx, cy, bg[3], p0, p1; };
struct Own { float op; float pic; float plus; float pad; };
struct Hit { float z, r, g, b, a; };
int main(int argc, char** argv) {
    if (argc < 6) return std::fprintf(stderr, "truth CASE OUT exact|today|solids PLACES INSTANTS [x0 y0 w h]\n"), 1;
    std::FILE* f = std::fopen(argv[1], "rb"); if (!f) return 2; Head H; auto rd = [&](void* p, size_t n) { if (n && std::fread(p, 1, n, f) != n) { std::fprintf(stderr, "short file\n"); std::exit(2); } }; rd(&H, sizeof H); if (H.magic != 0x50F7) return 3;
    const bool today = !std::strcmp(argv[3], "today"), solids = !std::strcmp(argv[3], "solids"); const int S = today ? 2 : std::atoi(argv[4]), P = S * S, T = std::atoi(argv[5]), K = H.k, N = solids ? 0 : H.n; if (P > 64) return 4;
    std::vector<float> key(size_t(K) * H.n * 12), sk(size_t(K) * H.ns * 12), s2(size_t(H.ns) * 8); std::vector<Own> own(H.n); rd(key.data(), key.size() * 4), rd(own.data(), own.size() * 16), rd(sk.data(), sk.size() * 4), rd(s2.data(), s2.size() * 4);
    int levels = 1; while ((H.side >> levels) > 0) ++levels; std::vector<std::vector<float>> mip(levels); mip[0].resize(size_t(H.np) * H.side * H.side * 4); rd(mip[0].data(), mip[0].size() * 4); std::fclose(f);
    for (int l = 1; l < levels; ++l) { const int m = H.side >> l, q = m * 2; mip[l].resize(size_t(H.np) * m * m * 4); for (int p = 0; p < H.np; ++p) for (int y = 0; y < m; ++y) for (int x = 0; x < m; ++x) for (int c = 0; c < 4; ++c) { auto at = [&](int X, int Y) { return mip[l - 1][((size_t(p) * q + Y) * q + X) * 4 + c]; }; mip[l][((size_t(p) * m + y) * m + x) * 4 + c] = .25f * (at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1)); } }
    const bool bymid = std::getenv("ORDER") != nullptr; const int W = H.w, HT = H.h; int X0 = 0, Y0 = 0, X1 = W, Y1 = HT; if (argc > 9) X0 = std::atoi(argv[6]), Y0 = std::atoi(argv[7]), X1 = std::min(W, X0 + std::atoi(argv[8])), Y1 = std::min(HT, Y0 + std::atoi(argv[9]));
    static const float four[4][2] = {{.375f, .125f}, {.875f, .375f}, {.125f, .625f}, {.625f, .875f}};
    std::vector<float> dev(size_t(W) * HT * 4), mean(dev.size()), depth(solids ? dev.size() : 0);
    // the poses at each instant: the inverse of pixel(u, v) as rows of (u', v', w'), its bound, its depth's plane
    struct Pose { float m[9]; int x0, y0, x1, y1; float lod; bool on; V3 c; float mid; };
    auto poseOf = [&](const float* base, int n, int i, float t, Pose& o) {
        const float x = t * (K - 1); const int k = std::min(int(x), K - 2); const float u = x - k; const float *a = base + (size_t(k) * n + i) * 12, *b = a + size_t(n) * 12; float q[12]; for (int j = 0; j < 12; ++j) q[j] = a[j] + (b[j] - a[j]) * u; o.on = false;
        float lo[2] = {1e9, 1e9}, hi[2] = {-1e9, -1e9}, zmin = 1e9; for (int e = 0; e < 4; ++e) { float p[3]; for (int j = 0; j < 3; ++j) p[j] = q[6 + j] + (e & 1 ? q[j] : 0) + (e & 2 ? q[3 + j] : 0); zmin = std::min(zmin, p[2]); const float z = std::max(p[2], .02f), px[2] = {H.f * p[0] / z + H.cx, H.f * p[1] / z + H.cy}; for (int j = 0; j < 2; ++j) lo[j] = std::min(lo[j], px[j]), hi[j] = std::max(hi[j], px[j]); }
        if (zmin < .02f) { bool any = false; for (int e = 0; e < 4; ++e) any |= q[8] + (e & 1 ? q[2] : 0) + (e & 2 ? q[5] : 0) > .02f; if (!any || n == H.n) return; lo[0] = lo[1] = 0, hi[0] = W, hi[1] = HT; }
        // [a b c] (u, v, 1) = z (X, Y, 1), X = (x - cx) / f: rows of the inverse, taken to pixels
        const double A[3][3] = {{q[0], q[3], q[6]}, {q[1], q[4], q[7]}, {q[2], q[5], q[8]}}; double I[3][3]; const double det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]); if (std::fabs(det) < 1e-14) return;
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) I[r][c] = (A[(c + 1) % 3][(r + 1) % 3] * A[(c + 2) % 3][(r + 2) % 3] - A[(c + 1) % 3][(r + 2) % 3] * A[(c + 2) % 3][(r + 1) % 3]) / det;
        for (int r = 0; r < 3; ++r) o.m[3 * r] = float(I[r][0] / H.f), o.m[3 * r + 1] = float(I[r][1] / H.f), o.m[3 * r + 2] = float(I[r][2] - (I[r][0] * H.cx + I[r][1] * H.cy) / H.f);
        o.x0 = std::max(X0, int(std::floor(lo[0]))), o.y0 = std::max(Y0, int(std::floor(lo[1]))), o.x1 = std::min(X1 - 1, int(std::floor(hi[0]))), o.y1 = std::min(Y1 - 1, int(std::floor(hi[1]))); o.on = o.x0 <= o.x1 && o.y0 <= o.y1; o.c = {q[9], q[10], q[11]}, o.mid = q[8] + .5f * (q[2] + q[5]);
    };
    auto read = [&](int l, int p, float u, float v, float* o) { const int m = H.side >> l; const float *t = &mip[l][size_t(p) * m * m * 4]; const float x = std::clamp(u * m - .5f, 0.f, float(m - 1)), y = std::clamp(v * m - .5f, 0.f, float(m - 1)); const int xi = std::min(int(x), std::max(m - 2, 0)), yi = std::min(int(y), std::max(m - 2, 0)), xj = std::min(xi + 1, m - 1), yj = std::min(yi + 1, m - 1); const float fx = x - xi, fy = y - yi; const float *a = t + (yi * m + xi) * 4, *b = t + (yi * m + xj) * 4, *c = t + (yj * m + xi) * 4, *d = t + (yj * m + xj) * 4; for (int k = 0; k < 4; ++k) o[k] = (a[k] * (1 - fx) + b[k] * fx) * (1 - fy) + (c[k] * (1 - fx) + d[k] * fx) * fy; };
    const int B = 16, nx = (X1 - X0 + B - 1) / B, ny = (Y1 - Y0 + B - 1) / B; const int nt = std::getenv("THREADS") ? std::atoi(std::getenv("THREADS")) : int(std::thread::hardware_concurrency());
    std::vector<double> acc_(size_t(0)); std::vector<float> acc(size_t(X1 - X0) * (Y1 - Y0) * P * 4);     // the light at every place
    std::vector<Pose> pose(H.n), sp(H.ns); std::vector<std::vector<int>> bins(size_t(nx) * ny);
    for (int it = 0; it < T; ++it) {
        const float t = (it + .5f) / T; for (int i = 0; i < H.ns; ++i) poseOf(sk.data(), H.ns, i, t, sp[i]);
        { std::atomic<int> nx_{0}; std::vector<std::thread> th; for (int w = 0; w < nt; ++w) th.emplace_back([&] { for (int a; (a = nx_.fetch_add(512)) < N;) for (int i = a; i < std::min(N, a + 512); ++i) poseOf(key.data(), H.n, i, t, pose[i]); }); for (auto& q : th) q.join(); }
        for (auto& b : bins) b.clear(); for (int i = 0; i < N; ++i) if (pose[i].on) for (int y = (pose[i].y0 - Y0) / B; y <= (pose[i].y1 - Y0) / B; ++y) for (int x = (pose[i].x0 - X0) / B; x <= (pose[i].x1 - X0) / B; ++x) bins[size_t(y) * nx + x].push_back(i);
        std::atomic<int> next{0}; auto work = [&] {
            std::vector<std::vector<Hit>> hits(size_t(B) * B * P); std::vector<float> zs(hits.size()); std::vector<V3> cs(hits.size());
            for (int tile; (tile = next++) < nx * ny;) {
                const int tx = X0 + tile % nx * B, ty = Y0 + tile / nx * B, ex = std::min(X1, tx + B), ey = std::min(Y1, ty + B); for (auto& h : hits) h.clear(); std::fill(zs.begin(), zs.end(), 1e9f); std::fill(cs.begin(), cs.end(), V3{0, 0, 0});
                auto place = [&](int s, float& dx, float& dy) { if (today || (solids && T == 1 && S == 2)) dx = four[s][0], dy = four[s][1]; else dx = (s % S + .5f) / S, dy = (s / S + .5f) / S; };
                for (int i = 0; i < H.ns; ++i) { const Pose& p = sp[i]; if (!p.on || p.x0 >= ex || p.x1 < tx || p.y0 >= ey || p.y1 < ty) continue; const float *m = p.m, *q = &s2[size_t(i) * 8]; for (int y = std::max(ty, p.y0); y <= std::min(ey - 1, p.y1); ++y) for (int x = std::max(tx, p.x0); x <= std::min(ex - 1, p.x1); ++x) for (int s = 0; s < P; ++s) { float dx, dy; place(s, dx, dy); const float X = x + dx, Y = y + dy, w = m[6] * X + m[7] * Y + m[8]; if (w <= 0) continue; const float u = (m[0] * X + m[1] * Y + m[2]) / w, v = (m[3] * X + m[4] * Y + m[5]) / w; if (u < 0 || u > 1 || v < 0 || v > 1) continue; const size_t at = size_t((y - ty) * B + x - tx) * P + s; const float z = 1 / w; if (z >= zs[at]) continue; zs[at] = z; cs[at] = (int(u * q[3]) + int(v * q[4])) & 1 ? V3{q[0], q[1], q[2]} : p.c; } }
                for (int i : bins[tile]) { const Pose& p = pose[i]; const Own& o = own[i]; const float* m = p.m; const int pc = int(o.pic + .5f), px0 = std::max(tx, p.x0), px1 = std::min(ex - 1, p.x1);
                    for (int y = std::max(ty, p.y0); y <= std::min(ey - 1, p.y1); ++y) for (int x = px0; x <= px1; ++x) {
                        float c[4]; if (today) { bool any = false; for (int s = 0; s < 4 && !any; ++s) { const float X = x + four[s][0], Y = y + four[s][1], w = m[6] * X + m[7] * Y + m[8], u = (m[0] * X + m[1] * Y + m[2]) / w, v = (m[3] * X + m[4] * Y + m[5]) / w; any = w > 0 && u >= 0 && u <= 1 && v >= 0 && v <= 1; } if (!any) continue;
                            const float X = x + .5f, Y = y + .5f, w = m[6] * X + m[7] * Y + m[8], u = (m[0] * X + m[1] * Y + m[2]) / w, v = (m[3] * X + m[4] * Y + m[5]) / w; const float ux = (m[0] - u * m[6]) / w, uy = (m[1] - u * m[7]) / w, vx = (m[3] - v * m[6]) / w, vy = (m[4] - v * m[7]) / w; const float big = std::max(std::hypot(ux, vx), std::hypot(uy, vy)) * H.side, l = std::clamp(std::log2(std::max(big, 1e-6f)), 0.f, float(levels - 1)); const int l0 = std::min(int(l), levels - 1), l1 = std::min(l0 + 1, levels - 1); float a[4], b[4]; read(l0, pc, u, v, a), read(l1, pc, u, v, b); for (int k = 0; k < 4; ++k) c[k] = a[k] + (b[k] - a[k]) * (l - l0); }
                        for (int s = 0; s < P; ++s) { float dx, dy; place(s, dx, dy); const float X = x + dx, Y = y + dy, w = m[6] * X + m[7] * Y + m[8]; if (w <= 0) continue; const float iw = 1 / w, u = (m[0] * X + m[1] * Y + m[2]) * iw, v = (m[3] * X + m[4] * Y + m[5]) * iw; if (!(u >= 0 && u <= 1 && v >= 0 && v <= 1)) continue; const size_t at = size_t((y - ty) * B + x - tx) * P + s; if (iw >= zs[at]) continue;
                            if (!today) read(0, pc, u, v, c); if (c[3] <= 0) continue; hits[at].push_back({bymid ? p.mid : iw, c[0] * o.op * p.c.r, c[1] * o.op * p.c.g, c[2] * o.op * p.c.b, o.plus > .5f ? 0 : c[3] * o.op}); }
                    } }
                for (int y = ty; y < ey; ++y) for (int x = tx; x < ex; ++x) for (int s = 0; s < P; ++s) { const size_t at = size_t((y - ty) * B + x - tx) * P + s; auto& h = hits[at]; if (h.size() > 1) std::sort(h.begin(), h.end(), [](const Hit& a, const Hit& b) { return a.z < b.z; }); float see = 1, L[4] = {}; for (const Hit& q : h) L[0] += see * q.r, L[1] += see * q.g, L[2] += see * q.b, see *= 1 - q.a; const bool any = zs[at] < 1e8f; L[3] = 1 - see * (any ? 0 : 1); if (any) L[0] += see * cs[at].r, L[1] += see * cs[at].g, L[2] += see * cs[at].b;
                    float* a = &acc[(size_t(y - Y0) * (X1 - X0) + x - X0) * P * 4 + s * 4]; for (int k = 0; k < 4; ++k) a[k] += L[k] / T; if (solids && T == 1 && s < 4) depth[(size_t(y) * W + x) * 4 + s] = zs[at]; }
            } };
        std::vector<std::thread> th; for (int w = 0; w < nt; ++w) th.emplace_back(work); for (auto& q : th) q.join();
    }
    { std::atomic<int> row{Y0}; std::vector<std::thread> th; for (int w = 0; w < nt; ++w) th.emplace_back([&] { for (int y; (y = row++) < Y1;) for (int x = X0; x < X1; ++x) { float o[4] = {0, 0, 0, 1}, m[4] = {}; for (int s = 0; s < P; ++s) { const float* a = &acc[((size_t(y - Y0) * (X1 - X0) + x - X0) * P + s) * 4]; const float w = std::clamp(a[3], 0.f, 1.f); const V3 p = film({a[0], a[1], a[2]}), q = w > 1e-6f ? film({a[0] / w, a[1] / w, a[2] / w}) : V3{0, 0, 0}; const float pp[3] = {p.r, p.g, p.b}, qq[3] = {q.r, q.g, q.b}; for (int c = 0; c < 3; ++c) o[c] += ((1 - w) * H.bg[c] + (1 - H.bg[c]) * pp[c] + H.bg[c] * w * qq[c]) / P; for (int c = 0; c < 4; ++c) m[c] += a[c] / P; } std::memcpy(&dev[(size_t(y) * W + x) * 4], o, 16), std::memcpy(&mean[(size_t(y) * W + x) * 4], m, 16); } }); for (auto& q : th) q.join(); }
    std::FILE* o = std::fopen(argv[2], "wb"); std::fwrite(dev.data(), 4, dev.size(), o), std::fwrite(mean.data(), 4, mean.size(), o); if (solids) std::fwrite(depth.data(), 4, depth.size(), o); std::fclose(o); return 0;
}
