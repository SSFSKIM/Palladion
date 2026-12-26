// The painter's inner loops for shot 5 (called from shot5_paint.py). Colours are sRGB codes 0..1, as a painter picks them, until the picture is saved.
//   field    one pixel's colour from what is there: the light as few drawn shapes in chosen colours, air by distance; also sky and water
//   probe    the field's colour at a mark's place, if the place is seen
//   strokes  brush marks laid over the canvas in order, hidden by what is nearer, free to run over what is farther
//   glaze    mist in layers, shafts, by depth
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>
#include <omp.h>
struct V { float x, y, z; V(float a = 0) : x(a), y(a), z(a) {} V(float a, float b, float c) : x(a), y(b), z(c) {} };
static inline V operator+(V a, V b) { return V(a.x + b.x, a.y + b.y, a.z + b.z); } static inline V operator-(V a, V b) { return V(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V operator*(V a, V b) { return V(a.x * b.x, a.y * b.y, a.z * b.z); } static inline V operator*(V a, float s) { return V(a.x * s, a.y * s, a.z * s); }
static inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; } static inline float len(V a) { return sqrtf(dot(a, a)); } static inline V unit(V a) { return a * (1.f / (len(a) + 1e-9f)); }
static inline float cl(float x, float a = 0, float b = 1) { return x < a ? a : x > b ? b : x; } static inline float ss(float a, float b, float x) { float t = cl((x - a) / (b - a)); return t * t * (3 - 2 * t); }
static inline V mix(V a, V b, float t) { return a + (b - a) * t; } static inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
static inline V hex(uint32_t h) { return V(((h >> 16) & 255) / 255.f, ((h >> 8) & 255) / 255.f, (h & 255) / 255.f); }
static inline uint32_t hash(int x, int y, int z, int s) { uint32_t h = x * 374761393u + y * 668265263u + z * 2147483647u + s * 1274126177u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
static inline float rnd(int x, int y, int z, int s) { return (hash(x, y, z, s) & 0xffffff) / 16777216.f; }
static float noise(V p, int s) { int i = (int)floorf(p.x), j = (int)floorf(p.y), k = (int)floorf(p.z); float u = p.x - i, v = p.y - j, w = p.z - k; u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v); w = w * w * (3 - 2 * w); float r = 0; for (int c = 0; c < 2; c++) for (int b = 0; b < 2; b++) for (int a = 0; a < 2; a++) r += (a ? u : 1 - u) * (b ? v : 1 - v) * (c ? w : 1 - w) * rnd(i + a, j + b, k + c, s); return r * 2 - 1; }
static float fbm(V p, int s, int o = 3) { float r = 0, a = 1, n = 0; for (int i = 0; i < o; i++) { r += a * noise(p, s + i); n += a; a *= .5f; p = p * 2.03f; } return r / n; }
// noise whose bumps keep about the same size on the screen: two octaves of the surface's own metres, mixed by distance
static float sticky(V p, float metres, int s) { float l = log2f(std::max(metres, 1e-4f)), f = floorf(l), t = l - f; float a = powf(2, f), b = a * 2; return (noise(p * (1 / a), s + ((int)f & 7)) * (1 - t) + noise(p * (1 / b), s + (((int)f + 1) & 7)) * t) * 1.15f; }

struct Cam { V at, r, u, f; float foc; };
static Cam cam_(const float *c) { return {V(c[0], c[1], c[2]), V(c[3], c[4], c[5]), V(c[6], c[7], c[8]), V(c[9], c[10], c[11]), c[12]}; }
static inline V ray(const Cam &c, float x, float y, int W, int H) { return c.f + c.r * ((x / W - .5f) / c.foc) - c.u * ((y - H * .5f) / W / c.foc); }   // a step of 1 along it is 1 m of depth
static inline bool proj(const Cam &c, V p, int W, int H, float &x, float &y, float &d) { V q = p - c.at; d = dot(q, c.f); if (d < .05f) return false; x = (.5f + c.foc * dot(q, c.r) / d) * W; y = H * .5f - W * c.foc * dot(q, c.u) / d; return true; }

struct Par { float t, dawn, shapes, hue, haze, edges, water, twos, sunaz, sunel, sunr, drift, px, tw; float sun[3]; float skyu, skyv, skys; int pw, ph; };
enum { SKY = 0, GROUND, BUSH, FROND, TRUNK, WALL, ROOF, WINDOW, WOOD, HULL, SPAR, SAIL, PENNANT, BOAT, LEAF, BARK, FLOWER, ROCK, FAR, CREW, WATER = 30, BIRD = 31 };

// -- the colour script: five colours for each thing: the depth of the shadow, shadow, half light, light, the hot edge
struct Pal { V c[5]; };
static Pal pal(int k, float lot) {
    auto P = [](uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) { Pal p; p.c[0] = hex(a); p.c[1] = hex(b); p.c[2] = hex(c); p.c[3] = hex(d); p.c[4] = hex(e); return p; };
    auto M = [](Pal a, Pal b, float t) { Pal p; for (int i = 0; i < 5; i++) p.c[i] = mix(a.c[i], b.c[i], t); return p; };
    switch (k) {
    case GROUND: return P(0x1b3850, 0x27595f, 0x4f8263, 0xb9a552, 0xf4c566);
    case BUSH: return M(P(0x16344c, 0x1f5560, 0x3a7a68, 0x97a04f, 0xefc163), P(0x1d3a50, 0x2f6560, 0x5a8c5c, 0xc0ac4e, 0xffce6e), lot);
    case FROND: return M(P(0x17405a, 0x2a6e70, 0x4d9474, 0xb7b755, 0xffd982), P(0x24485a, 0x3b7a66, 0x79a05c, 0xd9b854, 0xffdf8c), lot);
    case TRUNK: return P(0x33304e, 0x5a4660, 0x8f6262, 0xd9925f, 0xffcb82);
    case WALL: return P(0x6a5c90, 0x8f7cab, 0xc79db4, 0xffd9a6, 0xffeec4);
    case ROOF: return P(0x5a3358, 0x8a4560, 0xb95a5a, 0xf28e56, 0xffc27c);
    case WOOD: return P(0x2c2140, 0x4c3450, 0x7c4c50, 0xc27c4c, 0xffc070);
    case HULL: return P(0x33203e, 0x5c3448, 0x8c4f42, 0xd28444, 0xffc670);
    case SPAR: return P(0x2f2038, 0x553546, 0x84503f, 0xd08a4a, 0xffd080);
    case SAIL: return P(0x8a74aa, 0xb793b8, 0xe6b8a8, 0xffe2a6, 0xfff6d8);
    case PENNANT: return P(0x7a2a50, 0xa93a58, 0xd8505a, 0xff7f5c, 0xffb070);
    case BOAT: return P(0x2b2742, 0x4c3a58, 0x7e5358, 0xd0885a, 0xffc67c);
    case LEAF: return M(P(0x0c2a3e, 0x12505c, 0x2b8070, 0xa6b04e, 0xffd06a), P(0x10304a, 0x1d5f5c, 0x4d9462, 0xcdb44c, 0xffd772), lot);
    case BARK: return P(0x2a1a3a, 0x54304a, 0x8f4c48, 0xdd8850, 0xffc878);
    case FLOWER: return P(0x8a2a5c, 0xb93a62, 0xe8586a, 0xff8f72, 0xffc48a);
    case ROCK: return P(0x3a2c56, 0x5e4776, 0x93647c, 0xe09868, 0xffcb86);
    case FAR: return P(0x4a4a7e, 0x5f5f92, 0x86749c, 0xd89a92, 0xffc896);
    case CREW: return P(0x241a34, 0x3e2a44, 0x6a4048, 0xc07a50, 0xffc070);
    }
    return P(0xff00ff, 0xff00ff, 0xff00ff, 0xff00ff, 0xff00ff);
}
static const V WHITE(1.f);
// one tone of the five from an amount of light: flat steps whose edges are torn by the grain, or (without shapes) a plain ramp
static V tone(const Pal &p, float s, float grain, const Par &q, float soft = .035f) {
    if (!q.shapes) { float x = cl(s * 3.4f + .35f, 0, 4); int i = std::min((int)x, 3); return mix(p.c[i], p.c[i + 1], x - i); }
    s += grain; V c = p.c[0]; c = mix(c, p.c[1], ss(.10f - soft, .10f + soft, s)); c = mix(c, p.c[2], ss(.36f - soft, .36f + soft, s)); c = mix(c, p.c[3], ss(.62f - soft, .62f + soft, s)); return mix(c, p.c[4], ss(.93f - soft, .93f + soft, s));
}
// first light: the shadow of the ridge leaves the bay. An edge that travels: down the cliff, over the village, across the water from left to right, up to the ship's bow and along her
static float dawn_at(V P, const Par &q) { if (q.dawn >= 1) return 1; float a = 3.05f + .036f * cl(P.x + 28, 0, 95) - .020f * cl(P.z, 0, 95) + .16f * noise(V(P.x / 13, P.y / 13, P.z / 13), 95); return ss(a, a + .55f, q.t); }
static V haze_col(V dir, const Par &q) {                                       // the air's colour by where one looks: gold by the sun, rose, then violet, teal far left and high
    float az = atan2f(dir.x, dir.y) - q.sunaz, el = dir.z / sqrtf(dir.x * dir.x + dir.y * dir.y); float a = sqrtf(az * az * 1.0f + (el - .05f) * (el - .05f) * 2.2f); V c = mix(hex(0xffc98a), hex(0xf5a596), ss(.02f, .20f, a)); c = mix(c, hex(0xc392b8), ss(.16f, .40f, a)); c = mix(c, hex(0x9a86bb), ss(.36f, .70f, a)); V pre = mix(hex(0xc9a0b8), hex(0x8f86b6), ss(.05f, .5f, a)); return mix(pre, c, q.tw);
}
struct Pic { const float *a; int w, h; };
static V tex(const float *a, int w, int h, float x, float y) { x = cl(x - .5f, 0, w - 1.001f); y = cl(y - .5f, 0, h - 1.001f); int i = (int)x, j = (int)y; float u = x - i, v = y - j; const float *p = a + (j * w + i) * 3, *r = p + w * 3; V c; float *o = &c.x; for (int k = 0; k < 3; k++) o[k] = (p[k] * (1 - u) + p[k + 3] * u) * (1 - v) + (r[k] * (1 - u) + r[k + 3] * u) * v; return c; }
static V sky(V d, const Par &q, const float *plate, float *wx = 0, float *wy = 0) {
    float az = atan2f(d.x, d.y), el = atan2f(d.z, sqrtf(d.x * d.x + d.y * d.y)); float u = q.skyu + (az - q.drift) * q.skys, v = q.skyv - el * q.skys * q.pw / q.ph; u = fabsf(u); if (u > 1) u = 2 - u; v = cl(v); if (wx) { *wx = u; *wy = v; }
    V c = tex(plate, q.pw, q.ph, u * q.pw, v * q.ph); float a = hypotf(az - q.sunaz, (el - q.sunel)); V g = mix(hex(0xffe2a0), hex(0xffb98c), ss(0, .16f, a)); float k = .75f * expf(-a * a / (.085f * .085f)) + .30f * expf(-a / .20f);
    c = mix(c, g, cl(k * (.30f + .70f * q.tw))); float lu = .3f * c.x + .59f * c.y + .11f * c.z; V cool = mix(V(lu, lu, lu), c, .72f) * V(.70f, .80f, .96f); return mix(cool, c, .12f + .88f * q.tw);
}
static bool sundisc(V d, const Par &q, V &c, float grain) { float az = atan2f(d.x, d.y), el = atan2f(d.z, sqrtf(d.x * d.x + d.y * d.y)); float a = hypotf(az - q.sunaz, el - q.sunel) / q.sunr + grain * .03f; if (a > 1.04f) return false; V s = mix(hex(0xfffbe2), hex(0xffe588), ss(.45f, 1.f, a)); c = mix(s, c, ss(.98f, 1.03f, a)); return true; }

struct G { const float *what, *data, *flow, *tint, *P, *N, *light, *ao; };
static V thing(const G &g, size_t i, V dir, float depth, const Cam &cam, const Par &q, int &kind) {
    V P(g.P[i * 3], g.P[i * 3 + 1], g.P[i * 3 + 2]), N(g.N[i * 3], g.N[i * 3 + 1], g.N[i * 3 + 2]), dat(g.data[i * 3], g.data[i * 3 + 1], g.data[i * 3 + 2]); int k = (int)(g.what[i * 3] + .5f); kind = k; float group = g.what[i * 3 + 1], lot = g.what[i * 3 + 2]; V S(q.sun[0], q.sun[1], q.sun[2]); V L = S - P; float d2 = dot(L, L); L = unit(L); V E = unit(dir * -1.f); if (dot(N, E) < 0) N = N * -1.f;
    float nl = dot(N, L), own = g.light[i] * d2 * 1e-4f, vis = cl(own / std::max(fabsf(nl), .12f)); own = cl(own); float ao = cl(g.ao[i]); float m = depth * q.px;           // m: metres in one pixel of the finished picture
    float D = dawn_at(P, q), gr = q.shapes ? .085f * sticky(P, m * 11, 5) + .05f * sticky(P, m * 4, 9) : 0; float facing = cl(dot(N, E)), rim = powf(1 - facing, 2.5f) * vis; float up = cl(N.z); float s = 0; Pal p = pal(k, lot);
    switch (k) {
    case GROUND: case FAR: {
        float st = 1 - ss(.60f, .78f, N.z + .10f * sticky(P, 5, 21)); Pal r = pal(ROCK, 0); if (k == GROUND) for (int j = 0; j < 5; j++) p.c[j] = mix(p.c[j], r.c[j], st); float grp = dat.x;
        s = k == GROUND ? mixf(.10f + .85f * grp + .12f * own + .06f * up, .06f + 1.02f * own + .12f * noise(P * V(.16f, .16f, .05f), 77), st) : .10f + .95f * own + .10f * up; if (k == GROUND) s -= .25f * (1 - ao) * (1 - st); break; }
    case BUSH: s = .02f + .72f * group + .36f * own * (.75f + .7f * group) + .13f * up - .22f * (1 - ao); break;
    case FROND: { float thru = nl < 0 ? .55f : 0.f; s = .10f + .50f * group + (.42f + .25f * thru) * own + .10f * up * (nl > 0) - .10f * (1 - cl(dat.x * 2.2f)); if (depth < 60) { p = pal(LEAF, .5f); s = .06f + .74f * sqrtf(own) * (nl < 0 ? 1.1f : .8f) + .16f * (dat.z - .5f) + .10f * up; } else s += .10f * (dat.z - .5f); break; }
    case TRUNK: s = .05f + .85f * own + .25f * rim; break;
    case WALL: s = .20f + .80f * own + .10f * up - .28f * (1 - ao); break;
    case ROOF: s = .16f + .82f * own + .16f * up - .2f * (1 - ao); break;
    case ROCK: s = .07f + .92f * own + .22f * cl(dot(N, V(-.45f, -.30f, .84f))) * up - .30f * (1 - ao) + .06f * noise(P * .6f, 78); if (P.z < .5f) s -= .22f * ss(.5f, .1f, P.z); break;
    case WOOD: case BOAT: case CREW: s = .08f + .80f * own + .5f * rim; break;
    case SPAR: s = .10f + .70f * own + .45f * rim; break;
    case HULL: {                                                              // the photographed planks speak only as two colours: dark work and light work
        float l = .3f * g.tint[i * 3] + .6f * g.tint[i * 3 + 1] + .1f * g.tint[i * 3 + 2]; float a = ss(.075f, .12f, l); for (int j = 0; j < 5; j++) p.c[j] = mix(p.c[j] * .90f, p.c[j] * V(1.22f, 1.14f, 1.02f) + V(.03f, .02f, .0f), a); s = .16f + .85f * own + .60f * rim + .22f * up - .26f * (1 - ao) + .10f * noise(P * V(.35f, .35f, .9f), 79); break; }
    case SAIL: { float seam = fabsf(fmodf((dat.x * .5f + .5f) * 5.f + 10, 1.f) - .5f); float fold = .07f * noise(V(dat.x * 4, dat.y * 1.2f, dat.z * 40), 51); s = nl < 0 ? .50f + .52f * vis * sqrtf(fabsf(nl)) : .28f + .60f * own; { float e = dat.x + .30f * (dat.y - .5f) + .10f * noise(V(dat.y * 3, dat.z * 40, 0), 55); s += .06f - .44f * ss(.30f, .46f, e) - .16f * ss(-.80f, -.96f, dat.x) * (dat.x < 0); } s += fold - .12f * ss(.80f, .90f, dat.y) - .06f * (seam > .47f) - .10f * (dat.y < .06f) - .20f * (1 - vis) * (1 - dat.y * .5f);
        float px_ = dat.x, py = dat.y; int id = (int)(dat.z * 6); static const float pt[6][4] = {{-.45f, .62f, .20f, .13f}, {.35f, .40f, .16f, .10f}, {.30f, .60f, .20f, .14f}, {-.3f, .5f, .15f, .1f}, {9, 9, 1, 1}, {.1f, .35f, .16f, .10f}}; float hx = fabsf(px_ - pt[id][0] + .08f * (py - pt[id][1])) / pt[id][2], hy = fabsf(py - pt[id][1] - .10f * (px_ - pt[id][0])) / pt[id][3]; float h = std::max(hx, hy) + .06f * noise(V(px_ * 9, py * 9, id), 52);
        if (h < 1) { V a = id % 2 ? hex(0xb8606a) : hex(0xc9785c); for (int j = 0; j < 5; j++) p.c[j] = mix(p.c[j], p.c[j] * a * 1.25f, .80f); if (h > .86f) s -= .12f; } break; }
    case PENNANT: s = .30f + .62f * own + .15f * (dat.x < .4f); break;
    case LEAF: { float rib = fabsf(dat.y); s = .05f + (nl < 0 ? .74f : .56f) * sqrtf(own) + .17f * up + .10f * (dat.z - .5f) * 2 - .10f * (rib < .06f) - .20f * (1 - ao) + .05f * noise(V(dat.x * 22, dat.y * 2.f, dat.z * 30), 53) + .10f * ss(.55f, 1.f, dat.x); break; }
    case BARK: { float ring = dat.z; s = .13f + 1.0f * own + .25f * rim + .52f * D * ss(.25f, .85f, dot(N, cam.r)) + .08f * (ring - .5f) - .07f * (N.z < -.2f) + .10f * cl(-N.x) ; break; }
    case FLOWER: s = .40f + .40f * own + .22f * ss(.35f, .9f, dat.x) - .34f * (dat.x < .30f) - .16f * (dat.y > .05f) - .2f * (1 - ao); { float heart = ss(.42f, .12f, dat.x), side = ss(-.05f, .30f, dat.y); for (int j = 0; j < 5; j++) p.c[j] = mix(mix(p.c[j], p.c[j] * V(.80f, .62f, .92f), .75f * side), hex(0x7c1c4c), heart); } break;
    case WINDOW: { V c = mix(hex(0x5a4a86), mix(hex(0xffd27a), hex(0xff9a4e), cl(1.2f * dat.y + .25f * noise(V(dat.x * 3, dat.y * 3, P.x), 54))), cl(dat.z)); if (dat.z < .05f) c = hex(0x5f4d84); float fr = std::max(fabsf(dat.x - .5f), fabsf(dat.y - .5f)); if (fr > .44f || fabsf(dat.x - .5f) < .035f) c = mix(c, hex(0x7a4a52), .7f); return c; }
    }
    if (k != FAR) s = .02f + (s - .02f) * mixf(k == SAIL ? .66f : .56f, 1.f, D); if (k != FAR) s = std::min(s, mixf(k == SAIL ? .56f : .60f, 2.f, D)); if (k == HULL) s -= .10f * (1 - D);
    if (!q.hue) { V b = p.c[3]; float w = .72f; p.c[0] = b * (.16f * w); p.c[1] = b * (.32f * w); p.c[2] = b * (.62f * w); p.c[4] = mix(b, WHITE, .35f); }
    V c = tone(p, s, gr, q); if (q.hue) { c = mix(c, hex(0x6f7fb8), .16f * up * (1 - cl(s * 1.6f)) * (k != SAIL)); if (s > .5f) c = mix(c, c * V(1.04f, .97f, .90f), D); }
    if (k == HULL && q.hue) c = mix(c, hex(0xc27350), .42f * D * ss(.35f, -.55f, N.z + .15f * sticky(P, 1.2f, 31)));
    float a = 0; if (depth > 90) { a = 1 - expf(-(depth - 90) / 760.f); V h = haze_col(dir, q); if (k == FAR) { a = cl(a + .05f - .10f * ss(20, 100, P.z)); h = mix(h, hex(0x8a80b8), .25f); } if (!q.haze) a = 0; c = mix(c, h, a * (k == FAR ? .76f : .92f)); }
    return c;
}
static inline float mirror_k(float down) { return .74f + .24f * powf(1 - cl(down), 6); }
static V lit_water(V c, V P, const Par &q) { float m = 7 - .030f * (P.y - 75), w = 9 + .16f * P.y; float k = .46f * dawn_at(P, q) * expf(-(P.x - m) * (P.x - m) / (w * w)) * ss(12, 90, P.y); return mix(c, hex(0xffc890), k); }

extern "C" {
// what: kinds to colours. rcol/rcam: the picture from under the water, already glazed. Out: colour, depth (metres along the axis), kind.
void field(int W, int H, const float *camf, const Par *q, const float *what, const float *data, const float *flow, const float *tint, const float *Pp, const float *Np, const float *light, const float *ao, const float *plate, const float *rcol, int RW, int RH, const float *rcamf, float *out, float *zout, float *kout) {
    Cam c = cam_(camf); G g{what, data, flow, tint, Pp, Np, light, ao}; Cam rc = rcamf ? cam_(rcamf) : c;
#pragma omp parallel for schedule(dynamic, 8)
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        size_t i = (size_t)y * W + x; V d = ray(c, x + .5f, y + .5f, W, H); int k = (int)(what[i * 3] + .5f); float z = 1e9f; V col; if (k) z = dot(V(Pp[i * 3], Pp[i * 3 + 1], Pp[i * 3 + 2]) - c.at, c.f);
        float zw = (rcol && d.z < 0) ? -c.at.z / d.z : 1e9f;
        if (zw < z && zw < 4000) { V P = c.at + d * zw; float rx, ry, rd; k = WATER; z = zw; proj(rc, P, RW, RH, rx, ry, rd); float n = q->water ? 0 : 1; float dx = 0, dy = 0; if (n) { dy = 9.f * fbm(V(P.x * .22f, P.y * .5f, q->t * .6f), 61, 3) * RH / 1080.f; dx = dy * .3f; } if (n) col = tex(rcol, RW, RH, rx + dx, ry + dy); else { V a(0.f); float w = 0; for (int j = -4; j <= 4; j++) for (int l = -1; l <= 1; l++) { float g = expf(-j * j / 8.f); a = a + tex(rcol, RW, RH, rx + j * .010f * RW, ry + (l * .012f + .003f * j) * RH) * g; w += g; } col = a * (1 / w); } float dn = -d.z / len(d); col = mix(hex(0x3f5f86), col * V(.95f, .95f, .98f), mirror_k(dn)); col = lit_water(col, P, *q); }
        else if (!k) { V u = unit(d); col = sky(u, *q, plate); }
        else col = thing(g, i, d, z, c, *q, k);
        out[i * 3] = col.x; out[i * 3 + 1] = col.y; out[i * 3 + 2] = col.z; zout[i] = z; kout[i] = k;
    }
}

// the water's colour for each mark: the mirror read `off` (picture heights) higher or lower than a still pool would show it
void pool(int n, const float *P, const float *off, const float *camf, const float *rcol, int RW, int RH, const float *rcamf, const Par *q, float *out) {
    Cam c = cam_(camf), rc = cam_(rcamf);
#pragma omp parallel for
    for (int i = 0; i < n; i++) { V p(P[i * 3], P[i * 3 + 1], P[i * 3 + 2]); float x, y, d; V o(.6f, .5f, .6f); if (proj(rc, p, RW, RH, x, y, d)) { float bx = 0; V a = tex(rcol, RW, RH, x + off[i * 2] * RH, y + off[i * 2 + 1] * RH); o = a; } V e = unit(p - c.at); o = mix(hex(0x3f5f86), o * V(.95f, .95f, .98f), mirror_k(-e.z)); o = lit_water(o, p, *q); out[i * 3] = o.x; out[i * 3 + 1] = o.y; out[i * 3 + 2] = o.z; }
}

// colour of the field round each place (radius in pixels) among pixels of its own kind and depth, and how much of the place is seen
void probe(int W, int H, const float *col, const float *z, const float *kind, int n, const float *xs, const float *ys, const float *ds, const float *ks, const float *rad, float *out, float *seen) {
#pragma omp parallel for schedule(dynamic, 256)
    for (int i = 0; i < n; i++) { V s(0.f); float m = 0, all = 0; float r = rad[i]; for (int b = -2; b <= 2; b++) for (int a = -2; a <= 2; a++) { int x = (int)floorf(xs[i] + a * r * .5f), y = (int)floorf(ys[i] + b * r * .5f); if (x < 0 || y < 0 || x >= W || y >= H) continue; all += 1; size_t j = (size_t)y * W + x; if (kind[j] != ks[i]) continue; if (ks[i] != SKY && fabsf(z[j] - ds[i]) > .04f * ds[i] + .4f) continue; m += 1; s = s + V(col[j * 3], col[j * 3 + 1], col[j * 3 + 2]); }
        seen[i] = all > 0 ? m / all : 0; if (m > 0) s = s * (1 / m); out[i * 3] = s.x; out[i * 3 + 1] = s.y; out[i * 3 + 2] = s.z; }
}

// marks: (n, 16): x y depth angle length width r g b alpha brush flip bend spill kind relief. x, y, length, width in pixels of the canvas.
// spill 0: the mark stays on pixels of its own kind; else it may run over anything farther away. brushes: (nb, 64, 256, 2) coverage and relief.
void strokes(int W, int H, float *col, float *z, float *kind, int n, const float *m, const float *br, int nb) {
    const int BW = 256, BH = 64; int T = omp_get_max_threads(); int bands = T * 4;
    struct Box { int y0, y1; }; std::vector<Box> bx(n);
#pragma omp parallel for
    for (int i = 0; i < n; i++) { const float *s = m + i * 16; float r = .5f * (fabsf(sinf(s[3])) * s[4] + fabsf(cosf(s[3])) * (s[5] + 2 * fabsf(s[12]) * s[4])) + 2; bx[i] = {(int)floorf(s[1] - r), (int)ceilf(s[1] + r)}; if (s[9] <= .004f) bx[i] = {1, 0}; }
#pragma omp parallel for schedule(dynamic, 1)
    for (int b = 0; b < bands; b++) { int Y0 = (int)((int64_t)H * b / bands), Y1 = (int)((int64_t)H * (b + 1) / bands);
        for (int i = 0; i < n; i++) { if (bx[i].y1 < Y0 || bx[i].y0 >= Y1) continue; const float *s = m + i * 16; float ca = cosf(s[3]), sa = sinf(s[3]), L = s[4], Wd = s[5]; float rx = .5f * (fabsf(ca) * L + fabsf(sa) * (Wd + 2 * fabsf(s[12]) * L)) + 2; int x0 = std::max(0, (int)floorf(s[0] - rx)), x1 = std::min(W - 1, (int)ceilf(s[0] + rx)), y0 = std::max(Y0, bx[i].y0), y1 = std::min(Y1 - 1, bx[i].y1); const float *B = br + (size_t)((int)s[10] % nb) * BW * BH * 2; bool line = s[10] < 0; float lim = s[2] * .985f - .25f;
            for (int y = y0; y <= y1; y++) { float dy = y + .5f - s[1]; for (int x = x0; x <= x1; x++) { float dx = x + .5f - s[0], a = (ca * dx + sa * dy) / L, e = (-sa * dx + ca * dy); if (fabsf(a) > .5f) continue; e -= s[12] * L * (4 * a * a - .5f) * .5f; float v = e / Wd; if (fabsf(v) > (line ? 2.f : .5f)) continue; size_t j = (size_t)y * W + x; if (z[j] < lim) continue; if (s[13] <= 0 && kind[j] != s[14]) continue;
                float cov, rel = .5f; if (line) cov = cl(.5f * Wd + .5f - fabsf(e)); else { float u = (a + .5f) * (BW - 1), w = ((s[11] > 0 ? v : -v) + .5f) * (BH - 1); int iu = std::min((int)u, BW - 2), iw = std::min((int)w, BH - 2); float fu = u - iu, fw = w - iw; const float *p = B + (iw * BW + iu) * 2, *r = p + BW * 2; cov = (p[0] * (1 - fu) + p[2] * fu) * (1 - fw) + (r[0] * (1 - fu) + r[2] * fu) * fw; rel = (p[1] * (1 - fu) + p[3] * fu) * (1 - fw) + (r[1] * (1 - fu) + r[3] * fu) * fw; }
                float al = cov * s[9]; if (al < .004f) continue; float h = 1 + s[15] * (rel - .5f); float *c = col + j * 3; c[0] += (s[6] * h - c[0]) * al; c[1] += (s[7] * h - c[1]) * al; c[2] += (s[8] * h - c[2]) * al; if (al > .5f && s[2] < z[j]) { z[j] = s[2]; if (s[13] > 0) kind[j] = s[14]; } } } } }
}

// mist as painted sheets standing across the bay: rows of (y, x0, x1, fade, top, soft, scale, strength, warm), far to near; then shafts from the sun
void glaze(int W, int H, const float *camf, const Par *q, float *col, const float *z, int n, const float *sh, int mirrored) {
    Cam c = cam_(camf); V sd(sinf(q->sunaz) * cosf(q->sunel), cosf(q->sunaz) * cosf(q->sunel), sinf(q->sunel)); float sx, sy, sdp; if (mirrored) sd.z = sd.z; proj(c, c.at + sd * 1000, W, H, sx, sy, sdp);
#pragma omp parallel for schedule(dynamic, 8)
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { size_t i = (size_t)y * W + x; V d = ray(c, x + .5f, y + .5f, W, H); V o(col[i * 3], col[i * 3 + 1], col[i * 3 + 2]); float zp = z[i], yp = zp > 1e8f ? 1e9f : c.at.y + d.y * zp; if (zp > 1e8f) { V u = unit(d); sundisc(u, *q, o, q->edges ? noise(u * 45, 3) : 0); } if (zp < 100) continue; V hz = haze_col(d, *q); bool shaft = false;
        for (int k = 0; k <= n; k++) {
            if (!shaft && (k == n || sh[k * 10] < 330)) { shaft = true; float sw = q->dawn >= 1 ? 1 : ss(1.3f, 4.2f, q->t); if (yp > 215 && sw > 0) {
                float ax = (x - sx) / W, ay = (y - sy) / W; if (mirrored) ay = ay; float r = hypotf(ax, ay), th = atan2f(ay, ax); float b = 0; static const float ray_[7][3] = {{.36f, .040f, .55f}, {.58f, .070f, 1.f}, {.80f, .030f, .5f}, {.96f, .055f, .85f}, {1.22f, .05f, .6f}, {1.48f, .03f, .3f}, {.16f, .03f, .3f}}; for (auto &e : ray_) { float w = e[1] * (1 + .12f * sinf(q->t * .5f + e[0] * 9)); float a = fabsf(th - e[0]) / w; b = std::max(b, e[2] * ss(1.15f, .72f, a + .10f * noise(V(r * 30, e[0] * 50, 0), 91))); }
                float fall = ss(.02f, .06f, r) * ss(.42f, .10f, r); float s = b * fall * .60f * sw * ss(215, 330, yp); if (!q->haze) s = 0; o = mix(o, hex(0xffcf86), s); float gl = expf(-r * r / (.07f * .07f)) * .45f * q->tw * ss(260, 420, yp); o = mix(o, hex(0xffd890), gl); } }
            if (k == n) break; const float *e = sh + k * 10; if (yp <= e[0]) continue; float s = (e[0] - c.at.y) / d.y; V P = c.at + d * s; if (P.x < e[1] - e[3] || P.x > e[2] + e[3]) continue; float zz = mirrored ? P.z : P.z; if (zz < 0) zz = 0;
            float sc = e[6], n1 = fbm(V(P.x / sc + q->t * .035f * (40 / sc) + e[0], zz / (sc * .30f) - q->t * .01f, e[0]), 83, 4), n2 = q->shapes ? noise(V(P.x / (sc * .10f), zz / (sc * .022f), e[0]), 87) : 0; float v = (e[4] - zz) / e[5] + n1 * 1.15f + n2 * .10f; v = std::min(v, (zz - e[9]) / e[5] + n1 * 1.15f + (e[9] <= 0 ? 9 : 0)); float a = .50f * ss(-.45f, .75f, v) + .30f * ss(.10f, .30f, v) + .20f * ss(.60f, .72f, v); a *= ss(e[1] - e[3], e[1] + e[3], P.x) * ss(e[2] + e[3], e[2] - e[3], P.x) * e[7] * ss(e[0], e[0] + 26, yp);
            V mc = mix(mix(hz, hex(0xcdb4dc), .55f), mix(hz, hex(0xffdcb0), .5f), e[8] * q->tw); mc = mix(mc, mc * V(.92f, .92f, 1.02f), 1 - q->tw); o = mix(o, mc, cl(a));
        }
        col[i * 3] = o.x; col[i * 3 + 1] = o.y; col[i * 3 + 2] = o.z; }
}
int threads(int n) { if (n > 0) omp_set_num_threads(n); return omp_get_max_threads(); }
}
