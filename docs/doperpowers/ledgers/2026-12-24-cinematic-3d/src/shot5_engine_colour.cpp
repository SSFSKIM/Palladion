// The target's own formulas (shot5_paint.cpp) at single places instead of pixels, for strokes that are copies: a copy takes no material of an author's, so its colours are worked out before.
#include "shot5_paint.cpp"
extern "C" {
void colours(int n, const float *P, const float *N, const float *what, const float *data, const float *tint, const float *light, const float *ao, const float *area, const float *camf, const Par *q, float *out) {
    Cam c = cam_(camf);
#pragma omp parallel for schedule(dynamic, 64)
    for (int i = 0; i < n; i++) { V p(P[i * 3], P[i * 3 + 1], P[i * 3 + 2]), s(0.f); for (int j = 0; j < 5; j++) { float a = 1.2566f * j; V g = p + c.r * (area[i] * cosf(a)) + c.u * (area[i] * sinf(a)); float d = dot(g - c.at, c.f), L[1] = {light[i]}; G one{what + i * 3, data + i * 3, nullptr, tint + i * 3, &g.x, N + i * 3, L, ao + i}; int k; s = s + thing(one, 0, (g - c.at) * (1 / d), d, c, *q, k) * .2f; } out[i * 3] = s.x; out[i * 3 + 1] = s.y; out[i * 3 + 2] = s.z; }
}
void dawns(int n, const float *P, const Par *q, float *out) { for (int i = 0; i < n; i++) out[i] = dawn_at(V(P[i * 3], P[i * 3 + 1], P[i * 3 + 2]), *q); }
void airs(int n, const float *D, const Par *q, float *out) { for (int i = 0; i < n; i++) { V o = haze_col(V(D[i * 3], D[i * 3 + 1], D[i * 3 + 2]), *q); out[i * 3] = o.x; out[i * 3 + 1] = o.y; out[i * 3 + 2] = o.z; } }
void skies(int n, const float *D, const Par *q, const float *plate, float *out) { for (int i = 0; i < n; i++) { V d = unit(V(D[i * 3], D[i * 3 + 1], D[i * 3 + 2])), o = sky(d, *q, plate); sundisc(d, *q, o, 0); out[i * 3] = o.x; out[i * 3 + 1] = o.y; out[i * 3 + 2] = o.z; } }
void waters(int n, const float *P, const float *camf, const Par *q, float *c) { Cam k = cam_(camf); for (int i = 0; i < n; i++) { V p(P[i * 3], P[i * 3 + 1], P[i * 3 + 2]), o(c[i * 3], c[i * 3 + 1], c[i * 3 + 2]), e = unit(p - k.at); o = mix(hex(0x3f5f86), o * V(.95f, .95f, .98f), mirror_k(-e.z)); o = lit_water(o, p, *q); c[i * 3] = o.x; c[i * 3 + 1] = o.y; c[i * 3 + 2] = o.z; } }
// one place at a time through the mist: a picture of one pixel whose camera looks straight along the line
void veil(int n, const float *D, const float *z, const float *camf, const Par *q, int m, const float *sheets, float *col) {
    Cam c = cam_(camf);
#pragma omp parallel for schedule(dynamic, 64)
    for (int i = 0; i < n; i++) { V d(D[i * 3], D[i * 3 + 1], D[i * 3 + 2]); float x = (.5f + c.foc * dot(d, c.r)) * 1920, y = 540 - 1920 * c.foc * dot(d, c.u); V o(col[i * 3], col[i * 3 + 1], col[i * 3 + 2]); float zp = z[i], yp = zp > 1e8f ? 1e9f : c.at.y + d.y * zp; if (zp < 100) continue; V hz = haze_col(d, *q); (void)x; (void)y;
        for (int k = 0; k < m; k++) { const float *e = sheets + k * 10; if (yp <= e[0]) continue; float s = (e[0] - c.at.y) / d.y; V P = c.at + d * s; if (P.x < e[1] - e[3] || P.x > e[2] + e[3]) continue; float zz = std::max(P.z, 0.f), sc = e[6], n1 = fbm(V(P.x / sc + q->t * .035f * (40 / sc) + e[0], zz / (sc * .30f) - q->t * .01f, e[0]), 83, 4), v = (e[4] - zz) / e[5] + n1 * 1.15f; v = std::min(v, (zz - e[9]) / e[5] + n1 * 1.15f + (e[9] <= 0 ? 9 : 0)); float a = .50f * ss(-.45f, .75f, v) + .30f * ss(.10f, .30f, v) + .20f * ss(.60f, .72f, v); a *= ss(e[1] - e[3], e[1] + e[3], P.x) * ss(e[2] + e[3], e[2] - e[3], P.x) * e[7] * ss(e[0], e[0] + 26, yp); V mc = mix(mix(hz, hex(0xcdb4dc), .55f), mix(hz, hex(0xffdcb0), .5f), e[8] * q->tw); mc = mix(mc, mc * V(.92f, .92f, 1.02f), 1 - q->tw); o = mix(o, mc, cl(a)); }
        col[i * 3] = o.x; col[i * 3 + 1] = o.y; col[i * 3 + 2] = o.z; }
}
}
