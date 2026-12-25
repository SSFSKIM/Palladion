// What the table costs the processor: the storm's 24 waves at 4,225 places, for a compiled formula that works on eight places at once (four without AVX-512).
//   g++ -std=c++20 -O3 -march=native cost.cpp -o cost && ./cost
// One core. The value; the value with first and second derivatives; bounds of what a cell's edge misses (surfaces.h, Dev), for one width and for eleven.
#include <chrono>
#include <cstring>
#include "surfaces.h"
#ifdef __AVX512F__
constexpr int B = 64;  // bytes in a lane register
#else
constexpr int B = 32;
#endif
typedef double D8 __attribute__((vector_size(B))); typedef long long L8 __attribute__((vector_size(B)));
static D8 pick(L8 m, D8 a, D8 b) { return m ? a : b; }
static D8 mag(D8 x) { return pick(x < 0, -x, x); }
constexpr double kMagic = 6755399441055744.;  // 1.5 * 2^52: adding it rounds to a whole number and leaves that number in the low bits
static D8 near(D8 x) { return (x + kMagic) - kMagic; }
static D8 flr(D8 x) { D8 n = near(x); return pick(n > x, n - 1, n); }
static D8 most(D8 a, D8 b) { return pick(a > b, a, b); }
static D8 least(D8 a, D8 b) { return pick(a < b, a, b); }
static void sc(D8 q, D8& s, D8& c) {
  D8 t = q * (2 / M_PI) + kMagic, n = t - kMagic, r = (q - n * 1.5707963267341256) - n * 6.077100506506192e-11, z = r * r; L8 k; std::memcpy(&k, &t, B);
  D8 a = r + r * z * (-1.6666666666666632e-1 + z * (8.333333333322118e-3 + z * (-1.984126982958954e-4 + z * (2.7557313621385722e-6 + z * (-2.5050747762857807e-8 + z * 1.5896230157654656e-10)))));
  D8 b = 1 - .5 * z + z * z * (4.16666666666666e-2 + z * (-1.388888888887411e-3 + z * (2.480158728885e-5 + z * (-2.7557314351390663e-7 + z * (2.087570084197473e-9 - z * 1.1358536521387682e-11)))));
  L8 odd = (k & 1) != 0; D8 x = pick(odd, b, a), y = pick(odd, a, b); s = pick((k & 2) != 0, -x, x); c = pick(((k + 1) & 2) != 0, -y, y);
}
int main() {
  auto s = storm(); const int n = 4232, K = int(s->a.size()); static double X[n], Y[n], O[n][9]; for (int i = 0; i < n; i++) X[i] = i % 65 / 64. * 160 - 80, Y[i] = i / 65 / 64. * 130 - 10;
  auto run = [&](const char* what, auto f) { double best = 1e9; for (int r = 0; r < 300; r++) { auto t = std::chrono::steady_clock::now(); for (int i = 0; i < n; i += B / 8) { D8 x, y; std::memcpy(&x, X + i, B); std::memcpy(&y, Y + i, B); f(x, y, &O[i][0]); } best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count()); } printf("%-62s %.3f ms for %d places, %.1f ns a place\n", what, best, n, best * 1e6 / n); };
  run("value", [&](D8 x, D8 y, double* o) { D8 a = x, b = y, c = x * 0; for (int i = 0; i < K; i++) { D8 S, C; sc(s->k[i] * (s->cx[i] * x + s->cy[i] * y) + s->ph[i], S, C); a -= s->cx[i] * s->a[i] * S; b -= s->cy[i] * s->a[i] * S; c += s->a[i] * C; } D8 r = a + b + c; std::memcpy(o, &r, B); });
  run("value, first and second derivatives", [&](D8 x, D8 y, double* o) {
    D8 v[3] = {x, y, x * 0}, u[3] = {x * 0 + 1, x * 0, x * 0}, w[3] = {x * 0, x * 0 + 1, x * 0}, uu[3] = {}, uw[3] = {}, ww[3] = {};
    for (int i = 0; i < K; i++) { D8 S, C; double k = s->k[i], X_ = s->cx[i], Y_ = s->cy[i], A = s->a[i], d[2] = {X_, Y_}; sc(k * (X_ * x + Y_ * y) + s->ph[i], S, C);
      for (int j = 0; j < 3; j++) { D8 f = j < 2 ? -A * d[j] * S : A * C, g = j < 2 ? -A * d[j] * C : -A * S; v[j] += f; u[j] += g * k * X_; w[j] += g * k * Y_; uu[j] -= f * (k * k * X_ * X_); uw[j] -= f * (k * k * X_ * Y_); ww[j] -= f * (k * k * Y_ * Y_); } }
    D8 r = x * 0; for (int j = 0; j < 3; j++) r += v[j] + u[j] * w[j] + uu[j] + uw[j] + ww[j]; std::memcpy(o, &r, B); });
  run("bounds over a tile, one cell width, three directions", [&](D8 x, D8 y, double* o) {
    const double hx = 160 / 128., hy = 130 / 128., h = 160 / 64. / 16, P = M_PI; D8 e[3][3] = {};
    for (int i = 0; i < K; i++) { double kx = s->k[i] * s->cx[i], ky = s->k[i] * s->cy[i], half = std::fabs(kx) * (hx + h / 2) + std::fabs(ky) * (hy + h / 2), D[3] = {std::fabs(kx) * h, std::fabs(ky) * h, std::fabs(kx + ky) * h};
      D8 q = kx * x + ky * y + s->ph[i], lo = q - half, hi = q + half, sa, ca, sb, cb; sc(lo, sa, ca); sc(hi, sb, cb); L8 S1 = flr(hi / P - .5) != flr(lo / P - .5), C1 = flr(hi / P) != flr(lo / P); D8 S = pick(S1, x * 0 + 1, most(mag(sa), mag(sb))), C = pick(C1, x * 0 + 1, most(mag(ca), mag(cb)));
      for (int d = 0; d < 3; d++) { double g = std::min(2., D[d] * D[d] / 8); D8 f = least(S * g, x * 0 + 2) * s->a[i], c = least(C * g, x * 0 + 2) * s->a[i]; e[d][0] += f * std::fabs(s->cx[i]); e[d][1] += f * std::fabs(s->cy[i]); e[d][2] += c; } }
    D8 m = x * 0; for (auto& d : e) m = most(m, d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); std::memcpy(o, &m, B); });
  run("the same for eleven widths, the waves' ranges taken once", [&](D8 x, D8 y, double* o) {
    const double hx = 160 / 128., hy = 130 / 128., h0 = 160 / 16., P = M_PI; D8 e[11][3][3] = {};
    for (int i = 0; i < K; i++) { double kx = s->k[i] * s->cx[i], ky = s->k[i] * s->cy[i], half = 2 * (std::fabs(kx) * hx + std::fabs(ky) * hy), a = s->a[i], ax = std::fabs(s->cx[i]), ay = std::fabs(s->cy[i]);
      D8 q = kx * x + ky * y + s->ph[i], lo = q - half, hi = q + half, sa, ca, sb, cb; sc(lo, sa, ca); sc(hi, sb, cb); L8 S1 = flr(hi / P - .5) != flr(lo / P - .5), C1 = flr(hi / P) != flr(lo / P); D8 S = pick(S1, x * 0 + 1, most(mag(sa), mag(sb))), C = pick(C1, x * 0 + 1, most(mag(ca), mag(cb)));
      double h = h0; for (int w = 0; w < 11; w++, h *= .5) { double D[3] = {std::fabs(kx) * h, std::fabs(ky) * h, std::fabs(kx + ky) * h}; for (int d = 0; d < 3; d++) { double g = std::min(2., D[d] * D[d] / 8) * a; D8 f = S * g; e[w][d][0] += f * ax; e[w][d][1] += f * ay; e[w][d][2] += C * g; } } }
    D8 m = x * 0; for (auto& w : e) { D8 b = x * 0; for (auto& d : w) b = most(b, d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); m += b; } std::memcpy(o, &m, B); });
  double z = 0; for (auto& o : O) z += o[0]; fprintf(stderr, "%g\n", z);
}
