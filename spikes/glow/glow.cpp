// A glowing thing that moves, as one lamp of many pieces: the exact light, the form, and its rivals, on a processor.
// GLOW.md says what the form is; glow.py calls this. Every pixel function is written as a card's kernel would do it.
#include <embree4/rtcore.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <thread>
#include <vector>

struct V { float x = 0, y = 0, z = 0; };
static inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline V operator*(V a, V b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
static inline V& operator+=(V& a, V b) { a = a + b; return a; }
static inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static inline float len(V a) { return std::sqrt(dot(a, a)); }
static inline V unit(V a) { return a * (1.f / std::max(len(a), 1e-20f)); }
static inline float grey(V c) { return .34f * c.x + .46f * c.y + .20f * c.z; }  // what a colour counts for, a pure red's too
static const float PI = 3.14159265f;

struct Sym { float xx = 0, yy = 0, zz = 0, xy = 0, xz = 0, yz = 0; };
static inline Sym outer(V a, float w) { return {a.x * a.x * w, a.y * a.y * w, a.z * a.z * w, a.x * a.y * w, a.x * a.z * w, a.y * a.z * w}; }
static inline Sym operator+(Sym a, Sym b) { return {a.xx + b.xx, a.yy + b.yy, a.zz + b.zz, a.xy + b.xy, a.xz + b.xz, a.yz + b.yz}; }
static inline Sym operator*(Sym a, float s) { return {a.xx * s, a.yy * s, a.zz * s, a.xy * s, a.xz * s, a.yz * s}; }
static inline float form(Sym s, V a) { return s.xx * a.x * a.x + s.yy * a.y * a.y + s.zz * a.z * a.z + 2 * (s.xy * a.x * a.y + s.xz * a.x * a.z + s.yz * a.y * a.z); }

static int threads_ = 24;
extern "C" void set_threads(int n) { threads_ = n; }
static void rows(int n, const std::function<void(int)>& f) {
    std::atomic<int> next{0};
    std::vector<std::thread> t;
    for (int k = 0; k < threads_; ++k) t.emplace_back([&] { for (int y; (y = next++) < n;) f(y); });
    for (auto& x : t) x.join();
}

struct Rng {  // pcg, for the exact pictures alone
    uint32_t s;
    explicit Rng(uint32_t a, uint32_t b = 0, uint32_t c = 0) { s = a * 747796405u + 2891336453u; s ^= b * 2654435761u; next(); s ^= c * 40503u; next(); }
    uint32_t next() { const uint32_t o = s; s = s * 747796405u + 2891336453u; const uint32_t w = ((o >> ((o >> 28) + 4u)) ^ o) * 277803737u; return (w >> 22) ^ w; }
    float f() { return float(next() >> 8) * (1.f / 16777216.f); }
};
static uint32_t hash(uint32_t a) { a ^= a >> 16; a *= 0x7feb352du; a ^= a >> 15; a *= 0x846ca68bu; a ^= a >> 16; return a; }

// ---- The body: triangles in an order that follows its shape, sums over runs of them, and the tree of these.
struct Node {
    V light;         // sum of emission times area, by channel
    float w = 0;     // the same as one number: the weight of all means below
    V mid;           // mean place
    Sym cov;         // spread of the places
    V n;             // mean normal
    Sym nn;          // mean of the normals' squares: sqrt(d nn d) bounds the mean of |n d| from above, and is exact where all normals agree
    float area = 0;  // over which the emission is spread: light / area is the brightness
    float size = 0;  // the spread's square root, as a radius
    float bound = 0; // no part is further from the middle
    V low{1e30f, 1e30f, 1e30f}, high{-1e30f, -1e30f, -1e30f};  // its box
    float even = 0;  // the part of the weight that shines every way alike: a density's
    float bend = 1;  // sqrt(d nn d) counts too much where normals differ: 1 for a plane, .9 for a rod, .866 for a ball, and between by the squares' own square
};
struct Tri { V a, b, c, n, e; float area; bool cell = false; uint32_t from = 0; };  // or a cell of a density: `a` its low corner, `area` its volume, `e` its light a metre

struct Body {
    std::vector<Tri> tri;
    std::vector<V> move;          // of each, over an open shutter; empty: it stands
    std::vector<Node> node;       // a heap: node 1 is all, 2i and 2i+1 its halves; level `deep` are single triangles
    std::vector<double> cdf;
    int deep = 0, blockLevel = 0;
    size_t count = 0;             // triangles, before padding to a power of two
    int cells[3] = {0, 0, 0};     // of a density: its grid
    V low;
    float side = 0;
    std::vector<V> shines;
    std::vector<float> takes;     // a metre
    RTCScene rtc = nullptr;
    double total = 0;
};
struct Mat { V albedo; float rough, metal; };
struct World {
    std::vector<V> v, vn;
    std::vector<uint32_t> t;
    std::vector<Mat> m;
    RTCScene rtc = nullptr;
    Body body;
};
static RTCDevice device() { static RTCDevice d = rtcNewDevice("threads=16"); return d; }
static RTCScene mesh(const float* v, size_t nv, const uint32_t* t, size_t nt, bool high) {
    RTCScene s = rtcNewScene(device());
    rtcSetSceneFlags(s, RTC_SCENE_FLAG_ROBUST);
    rtcSetSceneBuildQuality(s, high ? RTC_BUILD_QUALITY_HIGH : RTC_BUILD_QUALITY_MEDIUM);
    if (nt) {
        RTCGeometry g = rtcNewGeometry(device(), RTC_GEOMETRY_TYPE_TRIANGLE);
        memcpy(rtcSetNewGeometryBuffer(g, RTC_BUFFER_TYPE_VERTEX, 0, RTC_FORMAT_FLOAT3, 12, nv), v, nv * 12);
        memcpy(rtcSetNewGeometryBuffer(g, RTC_BUFFER_TYPE_INDEX, 0, RTC_FORMAT_UINT3, 12, nt), t, nt * 12);
        rtcCommitGeometry(g);
        rtcAttachGeometry(s, g);
        rtcReleaseGeometry(g);
    }
    rtcCommitScene(s);
    return s;
}
static bool blocked(RTCScene s, V o, V d, float near, float far) {
    RTCRay r{o.x, o.y, o.z, near, d.x, d.y, d.z, 0, far, ~0u, 0, 0};
    rtcOccluded1(s, &r);
    return r.tfar < 0;
}
static float meets(RTCScene s, V o, V d, float near, float far, uint32_t* prim = nullptr, float* u = nullptr, float* v = nullptr) {
    RTCRayHit r{};
    r.ray = {o.x, o.y, o.z, near, d.x, d.y, d.z, 0, far, ~0u, 0, 0};
    r.hit.geomID = r.hit.instID[0] = RTC_INVALID_GEOMETRY_ID;
    rtcIntersect1(s, &r);
    if (r.hit.geomID == RTC_INVALID_GEOMETRY_ID) return 1e30f;
    if (prim) *prim = r.hit.primID, *u = r.hit.u, *v = r.hit.v;
    return r.ray.tfar;
}

extern "C" World* world_new(const float* v, const float* vn, size_t nv, const uint32_t* t, size_t nt, const float* mat) {
    World* w = new World;
    w->v.assign((const V*)v, (const V*)v + nv), w->vn.assign((const V*)vn, (const V*)vn + nv), w->t.assign(t, t + 3 * nt);
    w->m.assign((const Mat*)mat, (const Mat*)mat + nt);
    w->rtc = mesh(v, nv, t, nt, true);
    return w;
}
// Takes all that rests out of the way: what is left is the body and what it hides of itself.
extern "C" void world_open(World* w) { rtcReleaseScene(w->rtc); w->rtc = mesh(nullptr, 0, nullptr, 0, false); }
extern "C" void world_free(World* w) { rtcReleaseScene(w->rtc); if (w->body.rtc) rtcReleaseScene(w->body.rtc); delete w; }

static uint32_t spread10(uint32_t x) { x &= 1023; x = (x | x << 16) & 0x30000ff; x = (x | x << 8) & 0x300f00f; x = (x | x << 4) & 0x30c30c3; return (x | x << 2) & 0x9249249; }
static Node join(const Node& a, const Node& b) {
    Node o;
    o.light = a.light + b.light, o.w = a.w + b.w, o.area = a.area + b.area;
    if (o.w <= 0) { o.mid = a.mid; return o; }
    o.low = {std::min(a.low.x, b.low.x), std::min(a.low.y, b.low.y), std::min(a.low.z, b.low.z)}, o.high = {std::max(a.high.x, b.high.x), std::max(a.high.y, b.high.y), std::max(a.high.z, b.high.z)};
    const float p = a.w / o.w, q = b.w / o.w;
    o.mid = a.mid * p + b.mid * q, o.n = a.n * p + b.n * q, o.nn = a.nn * p + b.nn * q;
    o.even = a.even * p + b.even * q;
    const float f = std::max(1 - o.even, 1e-6f);
    o.bend = .8f + .2f / (f * f) * (o.nn.xx * o.nn.xx + o.nn.yy * o.nn.yy + o.nn.zz * o.nn.zz + 2 * (o.nn.xy * o.nn.xy + o.nn.xz * o.nn.xz + o.nn.yz * o.nn.yz));
    const V d = b.mid - a.mid;
    o.cov = a.cov * p + b.cov * q + outer(d, p * q);
    o.size = std::sqrt(std::max(o.cov.xx + o.cov.yy + o.cov.zz, 0.f));
    o.bound = std::max(a.w > 0 ? a.bound + len(a.mid - o.mid) : 0.f, b.w > 0 ? b.bound + len(b.mid - o.mid) : 0.f);
    return o;
}
static Node leaf_(const Tri& t) {
    Node o;
    if (t.cell) {
        const float h = std::cbrt(t.area);
        o.light = t.e * t.area, o.w = grey(o.light), o.mid = t.a + V{h, h, h} * .5f, o.even = 1, o.cov = {h * h / 12, h * h / 12, h * h / 12, 0, 0, 0}, o.size = h * .5f, o.bound = h * .866f, o.low = t.a, o.high = t.a + V{h, h, h};
        return o;
    }
    o.area = t.area, o.light = t.e * t.area, o.w = grey(o.light);
    for (V p : {t.a, t.b, t.c}) o.low = {std::min(o.low.x, p.x), std::min(o.low.y, p.y), std::min(o.low.z, p.z)}, o.high = {std::max(o.high.x, p.x), std::max(o.high.y, p.y), std::max(o.high.z, p.z)};
    o.mid = (t.a + t.b + t.c) * (1 / 3.f);
    const V a = t.a - o.mid, b = t.b - o.mid, c = t.c - o.mid;
    o.cov = (outer(a, 1) + outer(b, 1) + outer(c, 1)) * (1 / 12.f);
    o.n = t.n, o.nn = outer(t.n, 1);
    o.size = std::sqrt(o.cov.xx + o.cov.yy + o.cov.zz), o.bound = std::sqrt(std::max({dot(a, a), dot(b, b), dot(c, c)}));
    return o;
}
// corners: 9 a triangle; light: 3 a triangle. order 0: as given (an engine's blocks by index); 1: along a curve through space.
// The grid of cells rests in the frame that the body's shape is given in, so that a thing that moves as a whole keeps its cells: this is that frame's origin and axes in the world.
static V frame_[4] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
extern "C" void frame(const float* f) { memcpy(frame_, f, sizeof frame_); }
static uint32_t keyOf(V p) {
    p = p - frame_[0];
    auto q = [](float x) { return uint32_t(std::clamp(x / .02f + 512.f, 0.f, 1023.f)); };
    return spread10(q(dot(p, frame_[1]))) | spread10(q(dot(p, frame_[2]))) << 1 | spread10(q(dot(p, frame_[3]))) << 2;
}
static std::vector<uint32_t> along(const std::vector<V>& mid, int order) {
    std::vector<uint32_t> at(mid.size()), key(mid.size());
    for (size_t i = 0; i < at.size(); ++i) at[i] = i, key[i] = order ? keyOf(mid[i]) : 0;  // by a grid 2 cm wide over 20 m
    std::stable_sort(at.begin(), at.end(), [&](uint32_t x, uint32_t y) { return key[x] < key[y]; });
    return at;
}
static void finish(Body& b, int blockTris) {
    b.count = b.tri.size();
    while ((size_t(1) << b.deep) < std::max<size_t>(b.count, 1)) ++b.deep;
    const size_t n = size_t(1) << b.deep;
    b.node.resize(2 * n);
    for (size_t i = 0; i < b.count; ++i) b.node[n + i] = leaf_(b.tri[i]);
    for (size_t i = n - 1; i >= 1; --i) b.node[i] = join(b.node[2 * i], b.node[2 * i + 1]);
    int bl = 0;
    while ((1 << bl) < blockTris) ++bl;
    b.blockLevel = std::max(b.deep - bl, 0);
    b.cdf.resize(b.count);
    for (size_t i = 0; i < b.count; ++i) b.total += b.node[n + i].w, b.cdf[i] = b.total;
}
extern "C" void body_set(World* w, const float* corners, const float* light, size_t nt, int order, int blockTris) {
    Body& b = w->body;
    if (b.rtc) rtcReleaseScene(b.rtc);
    b = Body{};
    const V* c = (const V*)corners;
    std::vector<V> mid(nt), v;
    for (size_t i = 0; i < nt; ++i) mid[i] = (c[3 * i] + c[3 * i + 1] + c[3 * i + 2]) * (1 / 3.f);
    for (uint32_t i : along(mid, order)) {
        Tri t{c[3 * i], c[3 * i + 1], c[3 * i + 2], {}, ((const V*)light)[i], 0};
        const V n = cross(t.b - t.a, t.c - t.a);
        t.area = .5f * len(n);
        if (t.area < 1e-12f) continue;
        t.n = unit(n);
        t.from = i;
        b.tri.push_back(t);
    }
    std::vector<uint32_t> ix;
    for (auto& t : b.tri) v.push_back(t.a), v.push_back(t.b), v.push_back(t.c);
    for (size_t i = 0; i < v.size(); ++i) ix.push_back(i);
    b.rtc = mesh((float*)v.data(), v.size(), ix.data(), b.tri.size(), false);
    finish(b, blockTris);
}
// How far each triangle goes while the shutter is open (as given to body_set, whose triangles stand where they are at its middle).
extern "C" void body_moves(World* w, const float* move) { Body& b = w->body; b.move.resize(b.count); for (size_t i = 0; i < b.count; ++i) b.move[i] = ((const V*)move)[b.tri[i].from]; }
extern "C" void body_cells(World* w, const float* low, float side, const int* n, const float* light, const float* takes, int blockTris) {
    Body& b = w->body;
    if (b.rtc) rtcReleaseScene(b.rtc);
    b = Body{};
    b.rtc = mesh(nullptr, 0, nullptr, 0, false);
    const size_t all = size_t(n[0]) * n[1] * n[2];
    b.low = *(const V*)low, b.side = side, b.shines.assign((const V*)light, (const V*)light + all), b.takes.assign(takes, takes + all);
    std::copy(n, n + 3, b.cells);
    std::vector<Tri> t;
    std::vector<V> mid;
    for (int x = 0; x < n[0]; ++x) for (int y = 0; y < n[1]; ++y) for (int z = 0; z < n[2]; ++z) {
        const V e = b.shines[(size_t(x) * n[1] + y) * n[2] + z];
        if (grey(e) <= 1e-4f) continue;
        Tri q;
        q.a = b.low + V{float(x), float(y), float(z)} * side, q.e = e, q.area = side * side * side, q.cell = true;
        t.push_back(q), mid.push_back(q.a + V{side, side, side} * .5f);
    }
    for (uint32_t i : along(mid, 1)) b.tri.push_back(t[i]);
    finish(b, blockTris);
}
// Along a way through the density: what it lets by, and what it sends.
static float lets(const Body& b, V o, V d, float far, V* sends = nullptr) {
    if (!b.side) return 1;
    float t0 = 0, t1 = far;
    const float p[3] = {o.x, o.y, o.z}, q[3] = {d.x, d.y, d.z}, l[3] = {b.low.x, b.low.y, b.low.z};
    for (int k = 0; k < 3; ++k) {
        const float a = (l[k] - p[k]) / (std::abs(q[k]) > 1e-9f ? q[k] : 1e-9f), c = (l[k] + b.cells[k] * b.side - p[k]) / (std::abs(q[k]) > 1e-9f ? q[k] : 1e-9f);
        t0 = std::max(t0, std::min(a, c)), t1 = std::min(t1, std::max(a, c));
    }
    if (t1 <= t0) return 1;
    const int n = int(std::ceil((t1 - t0) / (b.side * .7f)));
    const float step = (t1 - t0) / n;
    float open = 1;
    for (int k = 0; k < n; ++k) {
        const V at = (o + d * (t0 + (k + .5f) * step) - b.low) * (1 / b.side);
        const int x = std::clamp(int(at.x), 0, b.cells[0] - 1), y = std::clamp(int(at.y), 0, b.cells[1] - 1), z = std::clamp(int(at.z), 0, b.cells[2] - 1);
        const size_t i = (size_t(x) * b.cells[1] + y) * b.cells[2] + z;
        const float part = std::exp(-b.takes[i] * step);
        if (sends) *sends += b.shines[i] * (open * std::sqrt(part) * step);
        open *= part;
    }
    return open;
}
// Rays through what rests: the triangle met, or ~0; and places on it.
extern "C" void cast(World* w, const float* from, const float* way, size_t n, uint32_t* prim, float* at) {
    rows(int(n / 4096 + 1), [&](int r) {
        for (size_t i = size_t(r) * 4096; i < std::min(n, size_t(r + 1) * 4096); ++i) {
            const V o = ((const V*)from)[i], d = ((const V*)way)[i];
            float u, v;
            prim[i] = ~0u;
            const float t = meets(w->rtc, o, d, 1e-4f, 1e30f, &prim[i], &u, &v);
            ((V*)at)[i] = o + d * std::min(t, 1e6f);
        }
    });
}
extern "C" size_t body_info(World* w, double* o) { o[0] = w->body.total, o[1] = w->body.count, o[2] = 1 << w->body.blockLevel; return w->body.count; }

// ---- What the camera sees.
struct Spot { V at, g, n, v; Mat m; int id; float through; };  // id: -1 nothing, -2 the body, else a surface's triangle
struct Camera { V from, right, up, ahead; };    // right and up as long as half the picture at distance 1
extern "C" void spots(World* w, const Camera* c, int W, int H, const float* crop, Spot* out, float* glow) {
    rows(H, [&](int y) {
        for (int x = 0; x < W; ++x) {
            const float fx = crop[0] + (crop[2] - crop[0]) * (x + .5f) / W, fy = crop[1] + (crop[3] - crop[1]) * (y + .5f) / H;
            const V d = unit(c->ahead + c->right * (2 * fx - 1) + c->up * (1 - 2 * fy));
            uint32_t p = 0;
            float u = 0, v = 0, t = meets(w->rtc, c->from, d, 1e-3f, 1e30f, &p, &u, &v);
            uint32_t bp = 0;
            float bu, bv, tb = w->body.count ? meets(w->body.rtc, c->from, d, 1e-3f, t, &bp, &bu, &bv) : 1e30f;
            Spot& s = out[y * W + x];
            V& e = ((V*)glow)[y * W + x];
            s = {}, e = {}, s.id = -1, s.through = 1;
            if (w->body.side) s.through = lets(w->body, c->from, d, t, &e);
            if (tb < t) { s.id = -2, s.at = c->from + d * tb; const Tri& q = w->body.tri[bp]; if (dot(q.n, d) < 0) e = q.e; continue; }
            if (t > 1e29f) continue;
            const uint32_t* i = &w->t[3 * p];
            s.id = p, s.at = c->from + d * t, s.v = d * -1, s.m = w->m[p];
            s.g = unit(cross(w->v[i[1]] - w->v[i[0]], w->v[i[2]] - w->v[i[0]]));
            s.n = unit(w->vn[i[0]] * (1 - u - v) + w->vn[i[1]] * u + w->vn[i[2]] * v);
            if (dot(s.g, d) > 0) s.g = s.g * -1, s.n = s.n * -1;
            if (dot(s.n, s.g) < 0) s.n = s.n * -1;
            if (dot(s.n, d) > -1e-3f) s.n = unit(s.n - d * (dot(s.n, d) + 1e-3f));
        }
    });
}

// ---- How a surface answers: matte (over pi, for a white one) and its lobe, both times the cosine.
struct Lobe { float a2, k; V f0; float nv; };
static Lobe lobeOf(const Spot& s) {
    const float a = std::max(s.m.rough * s.m.rough, .002f);
    return {a * a, 0, V{.04f, .04f, .04f} * (1 - s.m.metal) + s.m.albedo * s.m.metal, std::max(dot(s.n, s.v), 1e-3f)};
}
static float smith(float a2, float nl, float nv) { return .5f / std::max(nl * std::sqrt(nv * nv * (1 - a2) + a2) + nv * std::sqrt(nl * nl * (1 - a2) + a2), 1e-9f); }
static V lobe(const Lobe& b, const Spot& s, V l, float wider = 0) {  // wider: added to a2, for a piece that is not a point
    const float nl = dot(s.n, l);
    if (nl <= 0) return {};
    const V h = unit(l + s.v);
    const float nh = std::max(dot(s.n, h), 0.f), vh = std::max(dot(s.v, h), 0.f), a2 = std::min(b.a2 + wider, 1.f);
    const float q = nh * nh * (a2 - 1) + 1, D = a2 / (PI * q * q), f = std::pow(1 - vh, 5.f);
    return (b.f0 + (V{1, 1, 1} - b.f0) * f) * (D * smith(b.a2, nl, b.nv) * nl);
}
static void basis(V n, V& a, V& b) { const float s = n.z < 0 ? -1.f : 1.f, k = -1 / (s + n.z), m = n.x * n.y * k; a = {1 + s * n.x * n.x * k, s * m, -s * n.x}, b = {m, s + n.y * n.y * k, -n.y}; }
static V bent(V l, V g) { const float gl = dot(g, l); return gl > 0 ? l : unit(l - g * (gl - 1e-4f)); }  // along the triangle, where a coarse mesh's true side faces away

// ---- The exact light of one meeting: matte (radiance that a white surface sends on) and lobe. Rays by the cosine, by the lobe and by the body's area, weighed together.
extern "C" void exact(World* w, const Spot* s, int W, int H, int n, uint32_t seed, float* matte_, float* lobe_) {
    const Body& b = w->body;
    rows(H, [&](int y) {
        for (int x = 0; x < W; ++x) {
            const int i = y * W + x;
            V m, l;
            if (s[i].id >= 0 && b.count) {
                const Spot& p = s[i];
                const Lobe lo = lobeOf(p);
                const bool shiny = lobe_ && p.m.rough < 1;
                Rng r(seed, i);
                V tx, ty;
                basis(p.n, tx, ty);
                const V o = p.at + p.g * 1e-4f;
                const bool cells = b.side > 0;
                const float na = cells ? n : n / 2, nc = cells ? 0 : shiny ? n / 4 : n / 2, nl = cells ? 0 : shiny ? n / 4 : 0;
                auto add = [&](V d, const Tri& t, float far, bool byWay = false) {
                    const float c = -dot(t.n, d), nd = dot(p.n, d);
                    if (c <= 0 || nd <= 0) return;
                    const float byArea = grey(t.e) / b.total * far * far / c;
                    float byLobe = 0;
                    if (nl) { const V h = unit(d + p.v); const float nh = std::max(dot(p.n, h), 0.f), q = nh * nh * (lo.a2 - 1) + 1; byLobe = lo.a2 / (PI * q * q) * nh / std::max(4 * dot(p.v, h), 1e-9f); }
                    const bool turned = dot(p.g, d) <= 0;  // a ray that is bent over its own face doesn't find the light it was sent for: only those sent to the light count
                    if (turned && byWay) return;
                    const float k = turned ? 1 / (na * byArea) : 1 / (na * byArea + nc * nd / PI + nl * byLobe);
                    m += t.e * (nd / PI * k);
                    if (shiny) l += lobe(lo, p, d) * t.e * k;
                };
                for (int j = 0; j < int(na); ++j) {
                    const double u = (j + r.f()) / na * b.total;
                    const size_t k = std::min<size_t>(std::upper_bound(b.cdf.begin(), b.cdf.end(), u) - b.cdf.begin(), b.count - 1);
                    const Tri& t = b.tri[k];
                    if (t.cell) {
                        const V q = t.a + V{r.f(), r.f(), r.f()} * b.side - o;
                        const float d2 = dot(q, q), far = std::sqrt(d2), nd = dot(q, p.n) / far;
                        const V d = q * (1 / far);
                        if (nd <= 0) continue;
                        const V e = bent(d, p.g);
                        if (blocked(w->rtc, o, e, 1e-4f, far)) continue;
                        const float k = lets(b, o, e, far) * float(b.total) / (grey(t.e) * d2 * na);
                        m += t.e * (nd / PI * k);
                        if (shiny) l += lobe(lo, p, d) * t.e * k;
                        continue;
                    }
                    float a = r.f(), c = r.f();
                    if (a + c > 1) a = 1 - a, c = 1 - c;
                    const V q = t.a + (t.b - t.a) * a + (t.c - t.a) * c - o;  // from where the ray starts: else a slant face stands in its own way
                    const float far = len(q);
                    const V d = q * (1 / far);
                    if (dot(d, t.n) >= 0 || dot(d, p.n) <= 0) continue;
                    const V e = bent(d, p.g);
                    if (blocked(w->rtc, o, e, 1e-4f, far * .9999f) || blocked(b.rtc, o, e, 0, far * .9998f - 1e-5f)) continue;
                    add(d, t, far);
                }
                for (int j = 0; j < int(nc + nl); ++j) {
                    V d;
                    if (j < nc) { const float a = 2 * PI * r.f(), u = (j + r.f()) / nc, c = std::sqrt(u); d = unit(tx * (std::cos(a) * c) + ty * (std::sin(a) * c) + p.n * std::sqrt(1 - u)); }
                    else { const float a = 2 * PI * r.f(), u = (j - nc + r.f()) / nl, c = std::sqrt((1 - u) / (1 + (lo.a2 - 1) * u)), q = std::sqrt(1 - c * c); const V h = tx * (std::cos(a) * q) + ty * (std::sin(a) * q) + p.n * c; d = h * (2 * dot(h, p.v)) - p.v; if (dot(d, p.n) <= 0) continue; }
                    uint32_t t = 0;
                    float u, v;
                    const V e = bent(d, p.g);
                    const float far = meets(b.rtc, o, e, 0, 1e30f, &t, &u, &v);
                    if (far > 1e29f || blocked(w->rtc, o, e, 1e-4f, far * .9999f)) continue;
                    add(d, b.tri[t], far, true);
                }
            }
            ((V*)matte_)[i] = m;
            if (lobe_) ((V*)lobe_)[i] = l;
        }
    });
}

// All that comes after the first meeting: light that surfaces throw on, by paths. What falls straight from the body on the seen surface is left out. steps: how many meetings before it, at most.
extern "C" void thrown(World* w, const Spot* s, int W, int H, int n, int steps, uint32_t seed, float* matte_) {
    const Body& b = w->body;
    rows(H, [&](int y) {
        for (int x = 0; x < W; ++x) {
            const int i = y * W + x;
            V sum;
            if (s[i].id >= 0 && b.count)
                for (int j = 0; j < n; ++j) {
                    Rng r(seed + j * 7919u, i);
                    V at = s[i].at, g = s[i].g, nn = s[i].n, through{1, 1, 1};
                    for (int k = 0; k < steps; ++k) {
                        V tx, ty;
                        basis(nn, tx, ty);
                        const float a = 2 * PI * r.f(), u = r.f(), c = std::sqrt(u);
                        const V d = bent(unit(tx * (std::cos(a) * c) + ty * (std::sin(a) * c) + nn * std::sqrt(1 - u)), g), o = at + g * 1e-4f;
                        uint32_t p = 0, q = 0;
                        float hu = 0, hv = 0, x0, x1;
                        const float t = meets(w->rtc, o, d, 1e-4f, 1e30f, &p, &hu, &hv), tb = meets(b.rtc, o, d, 0, t, &q, &x0, &x1);
                        if (tb < t || t > 1e29f) break;  // straight from the body: counted where it falls, by the ray below
                        const uint32_t* ix = &w->t[3 * p];
                        g = unit(cross(w->v[ix[1]] - w->v[ix[0]], w->v[ix[2]] - w->v[ix[0]]));
                        nn = unit(w->vn[ix[0]] * (1 - hu - hv) + w->vn[ix[1]] * hu + w->vn[ix[2]] * hv);
                        if (dot(g, d) > 0) g = g * -1, nn = nn * -1;
                        if (dot(nn, g) < 0) nn = nn * -1;
                        at = o + d * t;
                        through = through * w->m[p].albedo;
                        // The body's light there: one way by the cosine and one to a point of the body, weighed together.
                        const V o2 = at + g * 1e-4f;
                        auto weigh = [&](const Tri& tr, V l, float far) { const float cb = -dot(tr.n, l), nl = dot(nn, l); if (cb <= 0 || nl <= 0) return V{}; return tr.e * (nl / PI / (grey(tr.e) / b.total * far * far / cb + nl / PI)); };
                        const double z = r.f() * b.total;
                        const Tri& tr = b.tri[std::min<size_t>(std::upper_bound(b.cdf.begin(), b.cdf.end(), z) - b.cdf.begin(), b.count - 1)];
                        if (tr.cell) {
                            const V q = tr.a + V{r.f(), r.f(), r.f()} * b.side - o2;
                            const float d2 = dot(q, q), far = std::sqrt(d2);
                            const V l = q * (1 / far);
                            if (dot(l, nn) > 0) { const V m = bent(l, g); if (!blocked(w->rtc, o2, m, 1e-4f, far)) sum += through * tr.e * (lets(b, o2, m, far) * dot(l, nn) / PI * float(b.total) / (grey(tr.e) * d2)); }
                            continue;
                        }
                        float e = r.f(), f = r.f();
                        if (e + f > 1) e = 1 - e, f = 1 - f;
                        const V to = tr.a + (tr.b - tr.a) * e + (tr.c - tr.a) * f - o2;
                        const float far = len(to);
                        const V l = to * (1 / far);
                        if (dot(l, tr.n) < 0 && dot(l, nn) > 0) { const V m = bent(l, g); if (!blocked(w->rtc, o2, m, 1e-4f, far * .9999f) && !blocked(b.rtc, o2, m, 0, far * .9998f - 1e-5f)) sum += through * weigh(tr, l, far); }
                        V t2x, t2y;
                        basis(nn, t2x, t2y);
                        const float a2 = 2 * PI * r.f(), u2 = r.f(), c2 = std::sqrt(u2);
                        const V d2 = bent(unit(t2x * (std::cos(a2) * c2) + t2y * (std::sin(a2) * c2) + nn * std::sqrt(1 - u2)), g);
                        const float f2 = meets(b.rtc, o2, d2, 0, 1e30f, &q, &x0, &x1);
                        if (f2 < 1e29f && !blocked(w->rtc, o2, d2, 1e-4f, f2 * .9999f)) sum += through * weigh(b.tri[q], d2, f2);
                    }
                }
            ((V*)matte_)[i] = sum * (1.f / n);
        }
    });
}

// ---- The form.
struct Set {
    float open = .35f;     // a piece is taken whole where its size is under this part of its distance
    float soft = .0f;      // and from this part less than that on it is mixed with its halves, so that nothing jumps
    float corners = 0;     // over this size to distance the finest piece is taken corner by corner, exactly; 0: never
    int finest = 0;        // 0: down to blocks, else levels below them
    int rays = 4, own = 32;
    int ratio = 1;         // 1: closed form, put right by its rays, times the share; 2: not put right; 0: the rays' light alone, filtered the same (a light tree)
    float reach = .5f;     // the filter's half width, in widths of the edge
    float least = 3;       // pixels: an edge narrower than this gets rays of its own
    int widest = 8;        // pixels
    int still = 1;         // 0: every frame other points
    uint32_t frame = 0;
    int filter = 1;
    int colour = 1;        // the share by channel
    int groups = 1;        // shares of their own for so many parts of the body
    int classic = 0;       // for a rival: pieces are picked from the top by power over distance squared and bounds of the angles, as light trees do
    int settle = 1;
    float few = 24;
    int held = 1;
    float sharp = 1.2f;    // with a lobe: a piece's size to its distance is held under this times the lobe's width, roughness squared
    float astride = 2.5f;  // a cell that the place's horizon cuts counts as so much nearer
    float close = .16f;    // metres: from here on nearer the rays look at the body itself too
    float even = .1f;      // what the closed form misses is even over this part of the distance to the body
    float bend = 0;        // the filter is held under the width in which the share's mean goes wrong by this part of itself; 0: not
    float sure = 2;        // .. and by so many deviations of what chance does to it
    float dense = 0;       // pixels: where that is narrower than this, a place gets rays of its own
    int apart = 0;         // 1: the filter by rows, then by columns
    float fair = 0;        // the part of a place's light at which a cell is opened by `open`; one of less may be larger, by the root of it
    float fairMost = 3, fairLeast = 1.5f;
};
struct Piece { uint32_t node; float mix, c; V m, l; };
struct Pieces { Piece p[1024]; int n = 0; V m, l; float c = 0; int looked = 0; Sym ways; V way; float near = 0; };

// The light of a triangle on a white surface, exactly, what is under the horizon cut off (Lambert's sum over its sides).
static float cornersLight(const Tri& t, V at, V n) {
    if (t.cell) { const float h = std::cbrt(t.area); const V d = t.a + V{h, h, h} * .5f - at; const float d2 = dot(d, d) + h * h * .25f; return std::max(dot(d, n), 0.f) * t.area / (d2 * std::sqrt(d2) * PI); }
    V p[4], q[3] = {t.a - at, t.b - at, t.c - at};
    if (dot(q[0], t.n) >= 0) return 0;
    int k = 0;
    for (int i = 0; i < 3; ++i) {
        const V a = q[i], b = q[(i + 1) % 3];
        const float da = dot(a, n), db = dot(b, n);
        if (da > 0) p[k++] = a;
        if (da * db < 0) p[k++] = a + (b - a) * (da / (da - db));
    }
    if (k < 3) return 0;
    float sum = 0;
    for (int i = 0; i < k; ++i) {
        const V a = unit(p[i]), b = unit(p[(i + 1) % k]), c = cross(a, b);
        const float s = len(c);
        if (s > 1e-9f) sum += std::atan2(s, dot(a, b)) * dot(n, c) / s;
    }
    return std::max(-sum, 0.f) / (2 * PI);  // seen from its front, corners run the other way round
}
// What a piece brings to a place, as if it were a spread of small faces about its middle: brightness times the solid angle of what faces the place, times the cosine of what stands over the horizon.
// The part of its surface that a piece turns towards a place, `to` the way from there.
static int faces_ = 1;
extern "C" void faces(int n) { faces_ = n; }
static float facesOf(const Node& q, V to) {
    const float two = std::max(form(q.nn, to) * (1 - q.even), 0.f), all = q.bend * std::sqrt(two), up = -dot(q.n, to);
    if (!faces_) return q.even + std::max(.5f * (all + up), q.bend < .9999f ? .01f * all : 0.f);
    // Normals about one mean: what is turned away of them falls off fast with the mean's height over the horizon; about none, half of all.
    const float over = .5f * std::max(all - std::abs(up), 0.f) * std::exp(-.7f * up * up / std::max(two - up * up, 1e-9f));
    return q.even + std::max(up, 0.f) + over;
}
static float wide_ = .5f;
extern "C" void wide(float f) { wide_ = f; }
static void bringNode(const Node& q, const Spot& s, const Lobe* lo, V& m, V& l, V& to, float& far, const V* sends = nullptr) {
    const V d = q.mid - s.at;
    const float d2 = dot(d, d), dist = std::sqrt(std::max(d2, 1e-12f));
    to = d * (1 / dist), far = dist;
    const float faces = facesOf(q, to);
    if (faces <= 1e-6f) { m = l = {}; return; }
    // The height over the horizon, its mean where cut at 0: the spread taken as even between two heights, so that what lies wholly under the horizon brings nothing.
    const float h = dot(d, s.n), sg = std::sqrt(std::max(form(q.cov, s.n), 0.f)) * 1.7320508f + 1e-9f;
    const V half = (q.high - q.low) * .5f, middle = (q.high + q.low) * .5f - s.at;
    const float reach = std::abs(s.n.x) * half.x + std::abs(s.n.y) * half.y + std::abs(s.n.z) * half.z, high = std::min(h + sg, dot(middle, s.n) + reach), low = std::max(h - sg, dot(middle, s.n) - reach);
    const float up = low >= 0 ? h : high <= 0 ? 0.f : high * high / (2 * std::max(high - low, 1e-9f));
    // A disc of the same area seen face on: exact on its axis, and never more than half of all directions.
    float solid;
    if (sends) {
        // The mean of (n d) / r^3 over the spread, to the second order: spread evenly all ways it adds nothing.
        const Sym& cv = q.cov;
        const V cd{cv.xx * d.x + cv.xy * d.y + cv.xz * d.z, cv.xy * d.x + cv.yy * d.y + cv.yz * d.z, cv.xz * d.x + cv.yz * d.y + cv.zz * d.z};
        const float tr = cv.xx + cv.yy + cv.zz, e = (7.5f * dot(d, cd) / d2 - 1.5f * tr) / d2 - (h > sg ? 3 * dot(s.n, cd) / (h * d2) : 0.f);
        solid = faces / d2 * std::clamp(1 + e, .4f, 1.6f);
    } else solid = faces / (d2 + std::max(q.area * faces / PI, q.size * q.size));
    const V light = sends ? *sends * (1 / faces) : q.light;
    m = light * (solid * up / dist / PI);
    if (lo) l = lobe(*lo, s, to, wide_ * q.size * q.size / d2) * light * solid;
}
static void bring(const Body& b, size_t i, const Spot& s, const Lobe* lo, const Set&, V& m, V& l, V& to, float& far) { bringNode(b.node[i], s, lo, m, l, to, far); }
static float classicOf(const Node& q, const Spot& s) {
    const V d = q.mid - s.at;
    const float dist = std::max(len(d), q.size), nl = std::clamp(dot(d, s.n) / std::max(len(d), 1e-9f), -1.f, 1.f), k = len(q.n);
    const float spread = std::asin(std::min(q.bound / dist, 1.f)), here = std::max(std::acos(nl) - spread, 0.f);
    const float turn = k > .5f ? std::acos(std::min(k, 1.f)) * 1.4f : PI, there = k > .5f ? std::max(std::acos(std::clamp(-dot(q.n, d) / (k * std::max(len(d), 1e-9f)), -1.f, 1.f)) - turn - spread, 0.f) : 0.f;
    return q.w * std::max(std::cos(std::min(here, PI / 2)), 0.f) * std::max(std::cos(std::min(there, PI / 2)), 0.f) / (dist * dist);
}
static void gather(const Body& b, const Spot& s, const Lobe* lo, const Set& set, Pieces& o) {
    o.n = 0, o.m = o.l = {}, o.c = 0, o.looked = 0;
    if (!b.count) return;
    const size_t last = size_t(1) << std::min(b.blockLevel + set.finest, b.deep);
    struct { size_t i; float mix; } stack[128];
    int top = 0;
    stack[top++] = {1, 1};
    const float white = grey(s.m.albedo) * (1 - s.m.metal);
    V way;
    Sym ways;
    float close = 0;
    while (top) {
        const auto e = stack[--top];
        const Node& q = b.node[e.i];
        if (q.w <= 0) continue;
        const float dist = len(q.mid - s.at), ratio = q.size / std::max(dist, 1e-9f);
        ++o.looked;
        float mix = e.mix;
        if (e.i < last) {
            const float part = std::clamp(set.soft > 0 ? (ratio / set.open - (1 - set.soft)) / set.soft : ratio > set.open ? 1.f : 0.f, 0.f, 1.f), t = part * part * (3 - 2 * part);
            if (t > 0) stack[top++] = {2 * e.i, e.mix * t}, stack[top++] = {2 * e.i + 1, e.mix * t};
            mix = e.mix * (1 - t);
            if (mix <= 0) continue;
        }
        if (o.n >= 1024) continue;
        Piece& p = o.p[o.n];
        p.node = e.i, p.mix = mix;
        V to;
        float far;
        bring(b, e.i, s, lo, set, p.m, p.l, to, far);
        if (set.corners > 0 && e.i >= last && ratio > set.corners) {  // near: every triangle by its corners
            const size_t n = size_t(1) << b.deep;
            size_t first = e.i, count = 1;
            while (first < n) first *= 2, count *= 2;
            V sum;
            for (size_t t = first - n; t < std::min(first - n + count, b.count); ++t) sum += b.tri[t].e * cornersLight(b.tri[t], s.at, s.n), ++o.looked;
            // over a little more nearness it takes the piece's place
            const float k = std::min((ratio / set.corners - 1) * 2, 1.f);
            p.m = p.m * (1 - k) + sum * k;
        }
        p.m = p.m * mix, p.l = p.l * mix;
        p.c = grey(p.m) * std::max(white, .02f) + grey(p.l);
        if (p.c <= 0) continue;
        o.m += p.m, o.l += p.l, o.c += p.c;
        close += p.c / std::max(far - .5f * q.size, .1f * far), way += to * p.c, ways = ways + outer(to, p.c) + q.cov * (p.c / std::max(far * far, 1e-9f));
        ++o.n;
    }
    o.near = close > 0 ? o.c / close : 0;
    if (o.c > 0) { way = way * (1 / o.c); o.way = way, o.ways = ways * (1 / o.c) + outer(way, -1); }
}
extern "C" void unshadowed(World* w, const Spot* s, int W, int H, const Set* set, float* matte_, float* lobe_, float* looked) {
    rows(H, [&](int y) {
        thread_local Pieces p;
        for (int x = 0; x < W; ++x) {
            const int i = y * W + x;
            p.m = p.l = {}, p.looked = 0;
            const Lobe lo = lobeOf(s[i]);
            if (s[i].id >= 0) gather(w->body, s[i], lobe_ ? &lo : nullptr, *set, p);
            ((V*)matte_)[i] = p.m;
            if (lobe_) ((V*)lobe_)[i] = p.l;
            if (looked) looked[2 * i] = p.looked, looked[2 * i + 1] = p.n;
        }
    });
}
// The same with nothing in the way, exactly: every triangle by its corners. Slow; for a grid of places.
extern "C" void unshadowed_exact(World* w, const Spot* s, int n, float* matte_) {
    rows(n, [&](int i) {
        V m;
        if (s[i].id >= 0) for (auto& t : w->body.tri) m += t.e * cornersLight(t, s[i].at, s[i].n);
        ((V*)matte_)[i] = m;
    });
}

// One point of the body for a number along it: down the tree by what each half brings here, then on the triangle. Returns how thickly points lie there, by area.
static float choose(const Body& b, const Spot& s, const Lobe* lo, const Set& set, const Pieces& p, float u, float a, float c, V& at, size_t& tri, int& steps) {
    float x = u * p.c;
    int k = 0;
    while (k + 1 < p.n && x >= p.p[k].c) x -= p.p[k].c, ++k;
    const Piece& q = p.p[k];
    u = std::clamp(x / std::max(q.c, 1e-30f), 0.f, .999999f);
    float dens = q.c / p.c;
    size_t i = q.node;
    const size_t n = size_t(1) << b.deep;
    const float white = std::max(grey(s.m.albedo) * (1 - s.m.metal), .02f);
    while (i < n) {
        float v[2];
        for (int h = 0; h < 2; ++h) {
            V m, l, to;
            float far;
            v[h] = 0;
            if (set.classic) { v[h] = b.node[2 * i + h].w > 0 ? classicOf(b.node[2 * i + h], s) + 1e-9f : 0; continue; }
            if (b.node[2 * i + h].w > 0) { bring(b, 2 * i + h, s, lo, set, m, l, to, far); v[h] = grey(m) * white + (lo ? grey(l) : 0) + 1e-3f * b.node[2 * i + h].w / std::max(b.node[i].w, 1e-30f) * q.c; }
        }
        ++steps;
        const float f = v[0] + v[1] > 0 ? v[0] / (v[0] + v[1]) : 0;
        if (u < f) u = std::min(u / f, .999999f), dens *= f, i = 2 * i;
        else u = std::min((u - f) / std::max(1 - f, 1e-9f), .999999f), dens *= 1 - f, i = 2 * i + 1;
    }
    tri = i - n;
    if (tri >= b.count) return 0;
    const Tri& t = b.tri[tri];
    if (t.cell) { at = t.a + V{a, c, u} * b.side; return dens / t.area / std::max(q.mix, 1e-6f); }
    if (a + c > 1) a = 1 - a, c = 1 - c;
    at = t.a + (t.b - t.a) * a + (t.c - t.a) * c;
    return dens / t.area / std::max(q.mix, 1e-6f);  // where a piece is mixed with its halves, each brings its part
}
// Of the 1024 points of a pattern. A pixel's place in a block of 4 x 4, its quarters first, turned from block to block.
static float radical(uint32_t i) { i = (i << 16) | (i >> 16); i = ((i & 0x00ff00ffu) << 8) | ((i & 0xff00ff00u) >> 8); i = ((i & 0x0f0f0f0fu) << 4) | ((i & 0xf0f0f0f0u) >> 4); i = ((i & 0x33333333u) << 2) | ((i & 0xccccccccu) >> 2); i = ((i & 0x55555555u) << 1) | ((i & 0xaaaaaaaau) >> 1); return i * (1.f / 4294967296.f); }
static uint32_t shareOf(int x, int y) { return (x & 1) | (y & 1) << 1 | (x >> 1 & 1) << 2 | (y >> 1 & 1) << 3 | (x >> 2 & 1) << 4 | (y >> 2 & 1) << 5; }

// The same place in 64 x 64 pixels, and a second number that spreads evenly beside the first (Sobol's second row).
static uint32_t longShare(int x, int y) { uint32_t o = 0; for (int k = 0; k < 6; ++k) o |= uint32_t(x >> k & 1) << (2 * k) | uint32_t(y >> k & 1) << (2 * k + 1); return o; }
static float second(uint32_t i) { uint32_t o = 0; for (uint32_t v = 0x80000000u; i; i >>= 1, v ^= v >> 1) if (i & 1) o ^= v; return o * (1.f / 4294967296.f); }
struct Told {  // sums over a place's rays, by channel
    V told, open;        // what its points bring where the body itself lets them, over how thickly they lie; and of that what nothing else stops
    V ltold, lopen;      // the same of the lobe
    float n = 0;         // rays
    V narrow;            // of what is stopped by other things: how fast its edge crosses the body as one goes along, and how many
    float met = 0, stopped = 0;
};
static void ask(World* w, const Spot& s, const Lobe* lo, const Set& set, const Pieces& p, float u, float a, float c, Told& o, int& steps, int& cast) {
    V at;
    size_t tri = 0;
    o.n += 1;
    const float dens = choose(w->body, s, lo, set, p, u, a, c, at, tri, steps);
    if (dens <= 0) return;
    const Tri& t = w->body.tri[tri];
    const V o2 = s.at + s.g * 1e-4f, q = at - o2;  // from where the ray starts: else a slant face stands in its own way
    const float d2 = dot(q, q), far = std::sqrt(d2);
    const V d = q * (1 / far);
    const float cb = t.cell ? 1 : -dot(t.n, d), nl = dot(s.n, d);
    if (cb <= 0 || nl <= 0) return;
    const float k = cb / d2 / dens;
    V m = t.e * (nl / PI * k), l = lo ? lobe(*lo, s, d) * t.e * k : V{};
    const V e = bent(d, s.g);
    ++cast;
    const float hit = meets(w->rtc, o2, e, 1e-4f, far * .9999f);
    const bool stopped = hit < 1e29f;
    if (stopped) ++cast;
    if (t.cell) { const float by = lets(w->body, o2, e, far); m = m * by, l = l * by; }
    else if (blocked(w->body.rtc, o2, e, 0, far * .9998f - 1e-5f)) return;
    o.met += 1, o.stopped += stopped;
    o.told += m, o.ltold += l;
    if (!stopped) o.open += m, o.lopen += l;
    else o.narrow += V{1 / std::max(hit, 1e-4f) - 1 / far, 1, 0};
}
static V over(V a, V b) { auto f = [](float x, float y) { return y > 1e-20f ? x / y : 0.f; }; return {f(a.x, b.x), f(a.y, b.y), f(a.z, b.z)}; }

extern "C" void lit(World* w, const Spot* s, int W, int H, const Set* set_, float* matte_, float* lobe_, float* share_, double* stats) {
    const Set set = *set_;
    const Body& b = w->body;
    const int N = W * H;
    struct Whole { V m, l; Sym ways; float near = 0, c = 0; };
    std::vector<Told> told(N);
    std::vector<Whole> whole(N);
    std::vector<uint8_t> state(N, 0);  // 1: open all about, 2: stopped all about
    std::atomic<long long> cast{0}, steps{0}, looked{0}, lit{0}, owned{0}, needed{0}, taken{0};
    const uint32_t salt = set.still ? 0 : hash(set.frame + 1);
    auto few = [&](int x, int y, int from, int to, Pieces& p) {
        const int i = y * W + x;
        if (s[i].id < 0) return;
        const Lobe lo = lobeOf(s[i]);
        const Lobe* l = lobe_ ? &lo : nullptr;
        gather(b, s[i], l, set, p);
        if (from == 0) whole[i] = {p.m, p.l, p.ways, p.near, p.c}, looked += p.looked, taken += p.n, ++lit;
        if (p.c <= 0) return;
        int st = 0, ca = 0;
        const uint32_t share = shareOf(x, y);
        const float turn = radical(share);
        for (int k = from; k < to; ++k) {
            const uint32_t j = share + 64u * k;
            const float a = std::fmod(j * .7548777f + .5f + radical(salt), 1.f), c = std::fmod(j * .5698403f + .5f + radical(hash(salt)), 1.f);
            ask(w, s[i], l, set, p, std::fmod(turn + (k + k / 64.f) / set.rays + (salt ? radical(hash(salt ^ 77)) : 0.f), 1.f), a, c, told[i], st, ca);
        }
        cast += ca, steps += st;
    };
    const int first = set.settle ? 1 : set.rays;
    rows(H, [&](int y) { thread_local Pieces p; for (int x = 0; x < W; ++x) few(x, y, 0, first, p); });
    const int BW = (W + 3) / 4, BH = (H + 3) / 4;
    if (set.settle) {
        // Where no first ray of 20 x 20 pixels is stopped by anything but the body itself, or all are, nothing more is asked.
        std::vector<uint8_t> say(BW * BH, 0);
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const Told& t = told[y * W + x]; if (t.met > 0) say[y / 4 * BW + x / 4] |= t.stopped > 0 ? 2 : 1; }
        rows(H, [&](int y) {
            thread_local Pieces p;
            for (int x = 0; x < W; ++x) {
                int all = 0;
                for (int v = -2; v <= 2; ++v) for (int u = -2; u <= 2; ++u) { const int X = x / 4 + u, Y = y / 4 + v; if (X >= 0 && Y >= 0 && X < BW && Y < BH) all |= say[Y * BW + X]; }
                state[y * W + x] = all == 1 ? 1 : all == 2 ? 2 : 0;
                if (all == 3 && s[y * W + x].id >= 0) few(x, y, 1, set.rays, p), ++needed;
            }
        });
    }
    // The edges' width by 4 x 4 blocks.
    std::vector<V> edge(BW * BH);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) edge[y / 4 * BW + x / 4] += told[y * W + x].narrow;
    struct Window { float x = 1, y = 1, whole = 1, tol = 0; };
    std::vector<Window> window(N);
    auto gatherOver = [&](int x, int y, float hx, float hy, auto&& take) {
        const int i = y * W + x, X = int(std::ceil(hx)), Y = int(std::ceil(hy));
        for (int v = -Y; v <= Y; ++v) for (int u = -X; u <= X; ++u) {
            const int j = (y + v) * W + x + u;
            if (x + u < 0 || y + v < 0 || x + u >= W || y + v >= H || s[j].id < 0) continue;
            const float k = std::max(1 - std::abs(u) / (hx + 1), 0.f) * std::max(1 - std::abs(v) / (hy + 1), 0.f);
            if (k <= 0 || std::abs(dot(s[j].at - s[i].at, s[i].g)) > window[i].tol || dot(s[j].n, s[i].n) < .9f || whole[j].c <= 0) continue;
            take(j, k);
        }
    };
    std::vector<Told> mine(N);
    if (set.filter || set.own) rows(H, [&](int y) {
        thread_local Pieces p;
        for (int x = 0; x < W; ++x) {
            const int i = y * W + x;
            if (s[i].id < 0 || whole[i].c <= 0) continue;
            V e;
            for (int v = -1; v <= 1; ++v) for (int u = -1; u <= 1; ++u) { const int X = x / 4 + u, Y = y / 4 + v; if (X >= 0 && Y >= 0 && X < BW && Y < BH) e += edge[Y * BW + X]; }
            const float fast = e.y > 0 ? e.x / e.y : 0;
            // a pixel's step along the row and the column, on this surface
            auto side = [&](int dx, int dy) {
                for (int k : {1, -1}) { const int X = x + k * dx, Y = y + k * dy; if (X < 0 || Y < 0 || X >= W || Y >= H) continue; const Spot& q = s[Y * W + X]; if (q.id < 0) continue; const V d = q.at - s[i].at; if (std::abs(dot(d, s[i].g)) < .35f * len(d) + 1e-5f) return d * float(k); }
                return V{};
            };
            const V ax = side(1, 0), ay = side(0, 1);
            // the body's width as seen along a step, over how fast the edge crosses it
            auto wide = [&](V a) { const float l = len(a); if (l <= 0) return 0.f; return fast > 0 ? 3.46f * std::sqrt(std::max(form(whole[i].ways, a * (1 / l)), 1e-10f)) / fast / l : 1e9f; };
            const float wx = wide(ax), wy = wide(ay), step = std::max(len(ax), len(ay));
            Window& win = window[i];
            win.tol = 1.5f * step + 1e-4f;
            win.x = std::clamp(set.reach * wx, 1.f, float(set.widest)), win.y = std::clamp(set.reach * wy, 1.f, float(set.widest));
            win.whole = std::clamp(set.even * whole[i].near / std::max(step, 1e-9f), 1.f, float(set.widest * 2));
            bool alone = !set.filter;
            float n = 0;
            if (set.filter && !state[i]) { gatherOver(x, y, win.x, win.y, [&](int j, float k) { n += k * told[j].n; }); alone = std::min(wx, wy) < set.least || n < set.few; }
            if (set.filter && !alone) { n = 0; gatherOver(x, y, win.whole, win.whole, [&](int j, float k) { n += k * told[j].n; }); alone = n < set.few; }
            if (!alone || set.own <= 0) continue;
            const Lobe lo = lobeOf(s[i]);
            gather(b, s[i], lobe_ ? &lo : nullptr, set, p);
            int st = 0, ca = 0;
            const uint32_t base = hash(shareOf(x, y) + 1 + salt);
            const float turn = radical(base);
            for (int k = 0; k < set.own; ++k)
                ask(w, s[i], lobe_ ? &lo : nullptr, set, p, (k + turn) / set.own, std::fmod(k * .7548777f + radical(hash(base)), 1.f), std::fmod(k * .5698403f + radical(hash(base + 1)), 1.f), mine[i], st, ca);
            cast += ca, steps += st, ++owned;
        }
    });
    for (int i = 0; i < N; ++i) if (mine[i].n > 0) told[i] = mine[i];
    rows(H, [&](int y) {
        for (int x = 0; x < W; ++x) {
            const int i = y * W + x;
            const Whole& u = whole[i];
            V m, l;
            float sh = 0;
            if (s[i].id >= 0 && u.c > 0) {
                Told A, S;
                auto add = [&](Told& o, int j, float k) {  // each in units of its own place's whole light
                    const Told& t = told[j];
                    const float a = k / std::max(grey(whole[j].m), 1e-20f), c = lobe_ ? k / std::max(grey(whole[j].l), 1e-20f) : 0;
                    const float r = 1 / std::max(t.n, 1.f);
                    o.told += t.told * (a * r), o.open += t.open * (a * r), o.ltold += t.ltold * (c * r), o.lopen += t.lopen * (c * r), o.n += k;
                };
                if (set.filter) gatherOver(x, y, window[i].x, window[i].y, [&](int j, float k) { add(S, j, k); });
                else add(S, i, 1);
                const V one{1, 1, 1};
                V part = one, lpart = one;  // what other things let by
                if (state[i] != 1) part = over(S.open, S.told), lpart = over(S.lopen, S.ltold);
                if (state[i] == 2 && grey(S.open) <= 0) part = lpart = {};
                if (set.ratio) {
                    if (set.filter) gatherOver(x, y, window[i].whole, window[i].whole, [&](int j, float k) { add(A, j, k); });
                    else add(A, i, 1);
                    // The closed form put right: what its pieces bring by the exact rule and past the body itself, over what it said.
                    const float r = 1 / A.n;
                    if (set.ratio == 2) A.told = u.m * (1 / std::max(grey(u.m), 1e-20f)), A.ltold = u.l * (1 / std::max(grey(u.l), 1e-20f)), A.n = 1;
                    m = A.told * (grey(u.m) / A.n) * part, l = A.ltold * (grey(u.l) / A.n) * lpart;
                    sh = grey(part);
                    (void)r;
                } else m = S.open * (grey(u.m) / S.n), l = S.lopen * (grey(u.l) / S.n), sh = S.n;
            }
            ((V*)matte_)[i] = m;
            if (lobe_) ((V*)lobe_)[i] = l;
            if (share_) share_[i] = sh;
        }
    });
    if (stats) { const double k = std::max<double>(lit, 1); stats[0] = cast / k, stats[1] = steps / k, stats[2] = looked / k, stats[3] = owned / k, stats[4] = needed / k, stats[5] = k, stats[6] = taken / k; }
}

// ---- The form by places: cells of space that stand still, so what a ray finds holds from frame to frame.
//  - The body's triangles are summed into cells of a grid that rests in the world, and those by halves of space up to one.
//  - What the body hides of itself, and what stands closer to a cell than its own size, is found once a frame for each cell of a middle size, by direction; nothing of it is asked again from the picture.
//  - A lit place sums the cells by closed form, and asks by rays only what other things let by. Which cells it asks is settled by numbers that belong to the pixel and the cell: they hold while the body moves, and a ray is given up or added only where a cell's part has changed.
static int kKept = 8;
extern "C" void kept(int n) { kKept = n; }
static const int kWays = 8;  // directions of a map, a side
struct Cell {
    Node of;
    int child[2] = {-1, -1};
    uint32_t first = 0, count = 0, id = 0;
    int map = -1;
    bool leaf = false, mapped = false;  // mapped: the map is this very cell's
};
struct Cells {
    std::vector<Cell> cell;     // parents first
    std::vector<V> move;        // of each cell over an open shutter: its faces' mean; empty: all stand
    std::vector<V> sends;       // by map and direction: the light that gets out there, past its own body and what lies against it
    std::vector<V> hidden;      // and what more of it (one number) reaches a place that stands before the part of the body that hides it, and that times how far off that part is
    float side = 0, near = 0;
    std::vector<int> mapOf;     // the cell of a map
    std::vector<V> tints;       // their colours, by one number of light
    std::vector<V> points;      // of the maps of the cells themselves (not of sums): by direction, some of the places whose light got out there; the picture's rays go to these
    std::vector<uint8_t> npoints;
    std::vector<float> run;     // by direction and own map: what this map and all before it send there, as one number. Own maps are numbered in the tree's order, so a larger cell has some that follow one another
    std::vector<int> from, to;  // which, by cell
    int own = 0;
    int maps = 0;
};
static Cells cells_;
static float turned(uint32_t id) { return (hash(id) >> 8) * (1.f / 16777216.f); }
static V octa(float u, float v) { u = 2 * u - 1, v = 2 * v - 1; V o{u, v, 1 - std::abs(u) - std::abs(v)}; if (o.z < 0) { const float x = (1 - std::abs(o.y)) * (o.x < 0 ? -1 : 1), y = (1 - std::abs(o.x)) * (o.y < 0 ? -1 : 1); o.x = x, o.y = y; } return unit(o); }
static void octaOf(V d, float& u, float& v) { const float s = 1 / (std::abs(d.x) + std::abs(d.y) + std::abs(d.z)); float x = d.x * s, y = d.y * s; if (d.z < 0) { const float a = (1 - std::abs(y)) * (x < 0 ? -1 : 1), b = (1 - std::abs(x)) * (y < 0 ? -1 : 1); x = a, y = b; } u = x * .5f + .5f, v = y * .5f + .5f; }

// finest, maps: sides of the finest cells and of those with a map, in steps of 2 cm by powers of two (0: 2 cm). rays: a direction.
extern "C" int cells_make(World* w, int finest, int maps, int rays) {
    const Body& b = w->body;
    Cells& c = cells_;
    c = Cells{};
    c.side = .02f * (1 << finest), c.near = c.side;
    if (!b.count) return 0;
    std::vector<uint32_t> key(b.count);
    for (size_t i = 0; i < b.count; ++i) {
        key[i] = keyOf(b.node[(size_t(1) << b.deep) + i].mid);
        if (i && key[i] < key[i - 1]) key[i] = key[i - 1];  // the rounding of a middle at a cell's side
    }
    std::function<int(uint32_t, uint32_t, int, int)> make = [&](uint32_t lo, uint32_t hi, int bit, int map) -> int {
        while (bit >= 3 * finest && (key[lo] >> bit) == (key[hi - 1] >> bit)) --bit;  // all on one side
        const int me = int(c.cell.size());
        c.cell.emplace_back();
        const bool leaf = bit < 3 * finest;
        const uint32_t shift = leaf ? 3 * finest : bit + 1;
        const bool mapped = map < 0 && int(shift) <= 3 * maps;
        if (mapped) map = c.maps++;
        c.cell[me].first = lo, c.cell[me].count = hi - lo, c.cell[me].id = hash((key[lo] >> shift) * 32u + shift), c.cell[me].leaf = leaf, c.cell[me].map = map, c.cell[me].mapped = mapped;
        if (leaf) {
            Node n = leaf_(b.tri[lo]);
            for (uint32_t i = lo + 1; i < hi; ++i) n = join(n, leaf_(b.tri[i]));
            c.cell[me].of = n;
        } else {
            const uint32_t split = uint32_t(std::partition_point(key.begin() + lo, key.begin() + hi, [&](uint32_t k) { return !(k >> bit & 1); }) - key.begin());
            const int l = make(lo, split, bit - 1, map), r = make(split, hi, bit - 1, map);
            c.cell[me].child[0] = l, c.cell[me].child[1] = r;
            c.cell[me].of = join(c.cell[l].of, c.cell[r].of);
        }
        return me;
    };
    make(0, uint32_t(b.count), 29, -1);
    if (!b.move.empty()) {
        c.move.assign(c.cell.size(), V{});
        for (int i = int(c.cell.size()) - 1; i >= 0; --i) {
            const Cell& k = c.cell[i];
            if (k.leaf) for (uint32_t t = k.first; t < k.first + k.count; ++t) c.move[i] += b.move[t] * (b.tri[t].area * grey(b.tri[t].e));
            else c.move[i] = c.move[k.child[0]] + c.move[k.child[1]];
        }
        for (size_t i = 0; i < c.cell.size(); ++i) c.move[i] = c.move[i] * (1 / std::max(c.cell[i].of.w, 1e-20f));
    }
    const int own = c.maps;
    // maps of the cells above: sums of those below
    for (auto& k : c.cell) if (k.map < 0) k.map = c.maps++, k.mapped = true;
    c.mapOf.assign(c.maps, 0);
    for (size_t i = 0; i < c.cell.size(); ++i) if (c.cell[i].mapped) c.mapOf[c.cell[i].map] = int(i);
    const int dirs = kWays * kWays;
    c.hidden.assign(size_t(c.maps) * dirs, V{}), c.sends.assign(size_t(c.maps) * dirs, V{});
    std::vector<int> of(own, -1);
    for (size_t i = 0; i < c.cell.size(); ++i) if (c.cell[i].map < own && of[c.cell[i].map] < 0) of[c.cell[i].map] = int(i);
    c.own = own, c.points.assign(size_t(own) * dirs * kKept, V{}), c.tints.assign(size_t(own) * dirs * kKept, V{}), c.npoints.assign(size_t(own) * dirs, 0);
    rows(own, [&](int m) {
        const Cell& k = c.cell[of[m]];
        std::vector<float> cdf(k.count);
        for (int d = 0; d < dirs; ++d) {
            const V mid = octa((d % kWays + .5f) / kWays, (d / kWays + .5f) / kWays);
            auto facing = [&](const Tri& t, V to) { return t.area * (t.cell ? 1.f : std::max(dot(t.n, to), 0.f)); };
            V sum;
            float all = 0;
            for (uint32_t i = 0; i < k.count; ++i) { const Tri& t = b.tri[k.first + i]; const float f = facing(t, mid); sum += t.e * f, all += grey(t.e) * f, cdf[i] = all; }
            V& out = c.sends[size_t(m) * dirs + d];
            out = sum;
            if (all <= 0 || rays <= 0) continue;
            // Rays from triangles picked by what they send this way, along ways spread over the map's square.
            float open = 0, back = 0, far = 0;
            V got[64] = {}, behind[64] = {}, gotOf[64] = {}, behindOf[64] = {};
            int ngot = 0, nbehind = 0;
            for (int r = 0; r < rays; ++r) {
                const float g = r * .7548777f + radical(d), h = r * .5698403f + radical(hash(d));
                V to = octa((d % kWays + g - std::floor(g)) / kWays, (d / kWays + h - std::floor(h)) / kWays);
                const float u = (r + radical(hash(d) ^ 0x55u)) / rays * all;
                const Tri& t = b.tri[k.first + std::min<size_t>(std::upper_bound(cdf.begin(), cdf.end(), u) - cdf.begin(), k.count - 1)];
                if (!t.cell && dot(t.n, to) < .02f) to = mid;
                const V o = t.cell ? t.a + V{b.side, b.side, b.side} * .5f : (t.a + t.b + t.c) * (1 / 3.f) + t.n * 1e-4f;
                if (blocked(w->rtc, o, to, 1e-4f, c.near)) continue;
                if (t.cell) { open += lets(b, o, to, 1e9f), gotOf[ngot & 63] = t.e, got[ngot++ & 63] = o; continue; }
                const float hit = meets(b.rtc, o, to, 1e-4f, 1e30f);
                if (hit < 1e29f) back += 1, far += hit, behindOf[nbehind & 63] = t.e, behind[nbehind++ & 63] = o; else open += 1, gotOf[ngot & 63] = t.e, got[ngot++ & 63] = o;
            }
            // Some of the places whose light gets out; where there are none, of those that the body hides from afar.
            const int n = std::min(ngot ? ngot : nbehind, 64);
            const int keep = std::min(n, kKept);
            for (int j = 0; j < keep; ++j) { const V e = (ngot ? gotOf : behindOf)[j * n / keep]; c.points[(size_t(m) * dirs + d) * kKept + j] = (ngot ? got : behind)[j * n / keep], c.tints[(size_t(m) * dirs + d) * kKept + j] = e * (1 / std::max(grey(e), 1e-20f)); }
            c.npoints[size_t(m) * dirs + d] = uint8_t(keep);
            const float lum = grey(sum) / rays;
            out = sum * (open / rays), c.hidden[size_t(m) * dirs + d] = {back * lum, far * lum, 0};
        }
    });
    c.run.assign(size_t(own + 1) * dirs, 0);
    for (int d = 0; d < dirs; ++d) { double sum = 0; for (int m = 0; m < own; ++m) { const size_t i = size_t(m) * dirs + d; sum += c.npoints[i] ? grey(c.sends[i]) + 1e-3 * c.hidden[i].x : 0; c.run[size_t(d) * (own + 1) + m + 1] = float(sum); } }
    c.from.assign(c.cell.size(), 0), c.to.assign(c.cell.size(), 0);
    for (int i = int(c.cell.size()) - 1; i >= 0; --i) {
        const Cell& k = c.cell[i];
        if (k.map < own) c.from[i] = k.map, c.to[i] = k.map + 1; else c.from[i] = c.from[k.child[0]], c.to[i] = c.to[k.child[1]];
    }
    for (int i = int(c.cell.size()) - 1; i >= 0; --i) {
        const Cell& k = c.cell[i];
        if (k.map < own) continue;
        for (int h = 0; h < 2; ++h) {
            const Cell& q = c.cell[k.child[h]];
            for (int d = 0; d < dirs; ++d) c.hidden[size_t(k.map) * dirs + d] += c.hidden[size_t(q.map) * dirs + d], c.sends[size_t(k.map) * dirs + d] += c.sends[size_t(q.map) * dirs + d];
        }
    }
    return int(c.cell.size());
}
// Which of these rays meet the body before `at`.
extern "C" void cast_body(World* w, const float* from, const float* way, const float* at, size_t n, uint8_t* met) {
    rows(int(n / 4096 + 1), [&](int r) {
        for (size_t i = size_t(r) * 4096; i < std::min(n, size_t(r + 1) * 4096); ++i) { const V o = ((const V*)from)[i]; met[i] = blocked(w->body.rtc, o, ((const V*)way)[i], 0, len(((const V*)at)[i] - o) * .9999f); }
    });
}
// All that a card's kernels need of the cells: 32 numbers a cell, in the order of a walk from the top; the maps; the places.
extern "C" void cells_write(float* cell, float* sends, float* hidden, float* points, uint8_t* npoints) {
    const Cells& c = cells_;
    std::vector<int> skip(c.cell.size());
    for (int i = int(c.cell.size()) - 1; i >= 0; --i) skip[i] = c.cell[i].leaf ? i + 1 : skip[c.cell[i].child[1]];
    for (size_t i = 0; i < c.cell.size(); ++i) {
        const Cell& k = c.cell[i];
        const Node& q = k.of;
        float* o = cell + 32 * i;
        const float v[32] = {q.mid.x, q.mid.y, q.mid.z, q.size, q.light.x, q.light.y, q.light.z, q.w, q.cov.xx, q.cov.yy, q.cov.zz, q.cov.xy, q.cov.xz, q.cov.yz, q.bend, q.even, q.n.x, q.n.y, q.n.z, q.area, q.nn.xx, q.nn.yy, q.nn.zz, q.nn.xy, q.nn.xz, q.nn.yz, 0, 0, 0, 0, 0, 0};
        memcpy(o, v, sizeof v);
        const uint32_t w[6] = {uint32_t(skip[i]), uint32_t(k.map) | (k.mapped ? 1u << 30 : 0) | (k.leaf ? 1u << 31 : 0), k.id, k.first, k.count, uint32_t(c.mapOf[k.map])};
        memcpy(o + 26, w, sizeof w);
    }
    memcpy(sends, c.sends.data(), c.sends.size() * 12), memcpy(hidden, c.hidden.data(), c.hidden.size() * 12), memcpy(points, c.points.data(), c.points.size() * 12), memcpy(npoints, c.npoints.data(), c.npoints.size());
}
extern "C" void cells_spans(int* o) { for (size_t i = 0; i < cells_.cell.size(); ++i) o[2 * i] = cells_.from[i], o[2 * i + 1] = cells_.to[i]; }
extern "C" void cells_boxes(float* box) { for (size_t i = 0; i < cells_.cell.size(); ++i) { const Node& q = cells_.cell[i].of; const float v[6] = {q.low.x, q.low.y, q.low.z, q.high.x, q.high.y, q.high.z}; memcpy(box + 6 * i, v, sizeof v); } }
extern "C" void body_write(World* w, float* corners, float* light) { for (size_t i = 0; i < w->body.count; ++i) memcpy(corners + 9 * i, &w->body.tri[i].a, 36), memcpy(light + 3 * i, &w->body.tri[i].e, 12); }
extern "C" void cells_info(double* o) { o[0] = cells_.cell.size(), o[1] = cells_.maps, o[2] = 0, o[3] = cells_.own; for (auto& c : cells_.cell) o[2] += c.leaf; }

// What the cells of a map send a way, to a place so far off.
static V letsOut(const Cells& c, int map, V to, float far, float even = 0) {
    float u, v;
    octaOf(to, u, v);
    u = u * kWays - .5f, v = v * kWays - .5f;
    const int x = int(std::floor(u)), y = int(std::floor(v));
    const float fx = u - x, fy = v - y;
    V sent, hid, way;
    for (int k = 0; k < 4; ++k) {
        int a = x + (k & 1), e = y + (k >> 1);
        if (a < 0) a = 0, e = kWays - 1 - e; else if (a >= kWays) a = kWays - 1, e = kWays - 1 - e;  // over the map's edge: turned about, as it folds
        if (e < 0) e = 0, a = kWays - 1 - a; else if (e >= kWays) e = kWays - 1, a = kWays - 1 - a;
        const float by = (k & 1 ? fx : 1 - fx) * (k >> 1 ? fy : 1 - fy);
        const size_t i = size_t(map) * kWays * kWays + e * kWays + a;
        sent += c.sends[i] * by, hid += c.hidden[i] * by, way += octa((a + .5f) / kWays, (e + .5f) / kWays) * by;
    }
    const float full = 1 + (1 - even) * (1 / len(way) - 1);  // between directions a flat face's cosine would come out too small, by just what the mean of the directions falls short
    sent = sent * full;
    if (hid.x <= 0) return sent;
    hid = hid * full;
    const float t = std::clamp(1.5f - far * hid.x / hid.y * 1.5f, 0.f, 1.f), more = hid.x * t * t * (3 - 2 * t), have = grey(sent);
    return more > 0 ? sent + (have > 0 ? sent * (more / have) : V{more, more, more}) : sent;
}
struct Part { int cell; float mix, c; V m, l; float close, out; };  // close: how far its own hiding is asked of rays instead of the map, and what the map says
struct Parts { Part p[1024]; int n = 0; V m, l; float c = 0, near = 0, close = 0; int looked = 0; Sym ways; V way; };
static void sumCells(const Body& b, const Spot& s, const Lobe* lo, const Set& set, Parts& o, const V* carried = nullptr) {  // carried: how far the place itself goes while the shutter is open
    const Cells& cs = cells_;
    o.n = 0, o.m = o.l = {}, o.c = o.near = o.close = 0, o.looked = 0, o.ways = {};
    if (cs.cell.empty()) return;
    struct { int i; float mix; } stack[256];
    int top = 0;
    stack[top++] = {0, 1};
    const float open = lo ? std::clamp(set.sharp * std::sqrt(lo->a2), .04f, set.open) : set.open;  // a narrow lobe wants narrower pieces
    const float white = std::max(grey(s.m.albedo) * (1 - s.m.metal), .02f);
    V way;
    float close = 0, total = 0;
    if (set.fair > 0) {  // about how much there is in all: by a coarse cut
        int st[256], n = 0;
        st[n++] = 0;
        while (n) {
            const Cell& k = cs.cell[st[--n]];
            const V d = k.of.mid - s.at;
            const float d2 = std::max(dot(d, d), 1e-8f);
            if (!k.leaf && k.of.size * k.of.size > .16f * d2) { st[n++] = k.child[0], st[n++] = k.child[1]; continue; }
            total += k.of.w / (d2 + k.of.size * k.of.size);
        }
    }
    while (top) {
        const auto e = stack[--top];
        const Cell& k = cs.cell[e.i];
        const Node& q = k.of;
        if (q.w <= 0) continue;
        ++o.looked;
        float ratio = q.size / std::max(len(q.mid - s.at), 1e-9f);
        float mix = e.mix;
        if (set.astride > 1) {  // a cell that the horizon cuts is taken finer
            const V half = (q.high - q.low) * .5f;
            const float h = dot((q.high + q.low) * .5f - s.at, s.n), reach = std::abs(s.n.x) * half.x + std::abs(s.n.y) * half.y + std::abs(s.n.z) * half.z;
            if (std::abs(h) < reach) ratio *= set.astride;
        }
        if (set.fair > 0) {  // a cell of little weight may be taken larger, one of much is taken finer
            const V d = q.mid - s.at;
            ratio *= std::clamp(std::sqrt(q.w / (dot(d, d) + q.size * q.size) / (total * set.fair)), 1 / set.fairMost, set.fairLeast);
        }
        if (!k.leaf) {
            const float part = std::clamp(set.soft > 0 ? (ratio / open - (1 - set.soft)) / set.soft : ratio > open ? 1.f : 0.f, 0.f, 1.f), t = part * part * (3 - 2 * part);
            if (t > 0) stack[top++] = {k.child[0], e.mix * t}, stack[top++] = {k.child[1], e.mix * t};
            mix = e.mix * (1 - t);
            if (mix <= 0) continue;
        }
        if (o.n >= 1024) continue;
        Part& p = o.p[o.n];
        p.cell = e.i, p.mix = mix;
        V to;
        float far;
        auto once = [&](const Node& q) {
        const V d0 = q.mid - s.at;
        float by = 1;
        V sends = letsOut(cs, k.map, unit(d0) * -1, len(d0), q.even);
        if (!k.mapped) {  // a part of the map's cell: what this part turns towards the place, times how much of the whole gets out
            const Node& u = cs.cell[cs.mapOf[k.map]].of;
            by = std::clamp(grey(sends) / std::max(u.w * facesOf(u, unit(d0)), 1e-20f), 0.f, 1.f);
        }
        if (set.held && k.mapped) {  // beside a flat face the map, read between its directions, sends light where none goes: no more than what faces that way
            const float most = q.w * facesOf(q, unit(d0)), has = grey(sends);
            if (has > most) sends = sends * (most / has);
        }
        p.close = k.map < cs.own ? std::clamp(2 - 2 * len(d0) / std::max(set.close, 1e-6f), 0.f, 1.f) : 0;
        if (k.mapped && p.close > 0) {  // the map as a part of what all of it would send, as for a cell below a map
            const V full = q.light * facesOf(q, unit(d0));
            by = std::clamp(grey(sends) / std::max(grey(full), 1e-20f), 0.f, 1.f);
            const float has = std::max(grey(sends), 1e-20f);
            sends = (sends * (grey(full) / has)) * (1 - p.close) + full * p.close;
        }
        bringNode(q, s, lo, p.m, p.l, to, far, k.mapped ? &sends : nullptr);
        const float ratio0 = q.size / std::max(len(d0), 1e-9f);
        if (set.corners > 0 && k.leaf && ratio0 > set.corners) {
            V sum;
            for (uint32_t t = k.first; t < k.first + k.count; ++t) sum += b.tri[t].e * cornersLight(b.tri[t], s.at - (q.mid - k.of.mid), s.n), ++o.looked;
            const float z = std::min((ratio0 / set.corners - 1) * 2, 1.f);
            p.m = p.m * (1 - z) + sum * z;
        }
        // Close by, where a map of a whole cell says too little, the rays look at the body too.
        p.out = by;
        const float out = mix * (by + (1 - by) * p.close);
        p.m = p.m * out, p.l = p.l * out;
        };
        const V goes = carried && !cs.move.empty() ? cs.move[e.i] - *carried : V{};
        if (dot(goes, goes) <= 1e-10f) once(q);
        else {  // the mean over the shutter, from two of its moments
            Part both = p;
            both.m = both.l = {}, both.close = both.out = 0;
            for (float t : {-.28868f, .28868f}) {
                Node there = q;
                there.mid += goes * t, there.low += goes * t, there.high += goes * t;
                once(there);
                both.m += p.m * .5f, both.l += p.l * .5f, both.close += p.close * .5f, both.out += p.out * .5f;
            }
            p.m = both.m, p.l = both.l, p.close = both.close, p.out = both.out;
        }
        p.c = grey(p.m) * white + grey(p.l);
        if (p.c <= 0) continue;
        o.m += p.m, o.l += p.l, o.c += p.c;
        o.close += p.close * p.c, close += p.c / std::max(far - .5f * q.size, .1f * far), way += to * p.c, o.ways = o.ways + outer(to, p.c) + q.cov * (p.c / std::max(far * far, 1e-9f));
        ++o.n;
    }
    if (o.c > 0) o.near = o.c / close, way = way * (1 / o.c), o.ways = o.ways * (1 / o.c) + outer(way, -1), o.way = way;
}
extern "C" void cells_unshadowed(World* w, const Spot* s, int W, int H, const Set* set, float* matte_, float* looked) {
    rows(H, [&](int y) {
        thread_local Parts p;
        for (int x = 0; x < W; ++x) {
            const int i = y * W + x;
            p.m = {}, p.looked = p.n = 0;
            if (s[i].id >= 0) sumCells(w->body, s[i], nullptr, *set, p);
            ((V*)matte_)[i] = p.m, looked[2 * i] = p.looked, looked[2 * i + 1] = p.n;
        }
    });
}
// The place in a cell that a ray goes to: down to a finest cell by what each half brings to `x`, by a number that belongs to pixel and cell.
static float bringsTo(const Cells& c, int i, V x, V n) {
    const Cell& k = c.cell[i];
    const V d = k.of.mid - x;
    const float d2 = std::max(dot(d, d), 1e-8f), far = std::sqrt(d2);
    const V to = d * (1 / far);
    const float sends = k.mapped ? grey(letsOut(c, k.map, to * -1, far)) : k.of.w * facesOf(k.of, to);
    return sends * (std::max(dot(to, n), 0.f) + .3f * k.of.size / far) / d2;
}
static int set_weigh = 1, straight_ = 1;
extern "C" void straight(int n) { straight_ = n; }
extern "C" void weigh(int n) { set_weigh = n; }
// About the same for a cell with a map, by one look at it: enough for the walk.
static float bringsAbout(const Cells& c, int i, V x, V n) {
    const Cell& k = c.cell[i];
    const V d = k.of.mid - x;
    const float d2 = std::max(dot(d, d), 1e-8f), far = std::sqrt(d2);
    float u, v;
    octaOf(d * (-1 / far), u, v);
    return (grey(c.sends[size_t(k.map) * kWays * kWays + std::min(int(v * kWays), kWays - 1) * kWays + std::min(int(u * kWays), kWays - 1)]) + 1e-9f) * (std::max(dot(d, n) / far, 0.f) + .3f * k.of.size / far) / d2;
}
static V placeIn(const Body& b, const Cells& c, int i, float u, V x, V n, bool close, V& tint) {
    auto below = [&](int i) { return c.cell[i].map < c.own; };
    if (straight_ && !close) {  // a map of the cell's run by what each sends this way, then one of its places
        float p, q;
        octaOf(unit(x - c.cell[i].of.mid), p, q);
        const int d = std::min(int(q * kWays), kWays - 1) * kWays + std::min(int(p * kWays), kWays - 1);
        const float* run = &c.run[size_t(d) * (c.own + 1)];
        int lo = c.from[i], hi = c.to[i];
        const float base = run[lo], all = run[hi] - base;
        if (all <= 0) return c.cell[i].of.mid;
        const float want = base + u * all;
        while (hi - lo > 1) { const int m = (lo + hi) / 2; if (run[m] <= want) lo = m; else hi = m; }
        const size_t at = size_t(lo) * kWays * kWays + d;
        if (!c.npoints[at]) return c.cell[i].of.mid;
        u = std::clamp((want - run[lo]) / std::max(run[lo + 1] - run[lo], 1e-20f), 0.f, .999999f);
        const size_t k = at * kKept + std::min(int(u * c.npoints[at]), int(c.npoints[at]) - 1);
        tint = c.tints[k];
        return c.points[k];
    }
    if (below(i) && !close) i = c.mapOf[c.cell[i].map];
    while (!c.cell[i].leaf && !(c.cell[i].mapped && below(i))) {
        const int l = c.cell[i].child[0], r = c.cell[i].child[1];
        const bool about = c.cell[l].mapped && c.cell[r].mapped;
        const float a = about ? bringsAbout(c, l, x, n) : bringsTo(c, l, x, n), e = about ? bringsAbout(c, r, x, n) : bringsTo(c, r, x, n), f = a + e > 0 ? a / (a + e) : .5f;
        if (u < f) u = u / f, i = c.cell[i].child[0]; else u = (u - f) / std::max(1 - f, 1e-9f), i = c.cell[i].child[1];
        u = std::min(u, .999999f);
    }
    if (c.cell[i].mapped && below(i) && !close) {
        float p, q;
        octaOf(unit(x - c.cell[i].of.mid), p, q);
        const size_t at = size_t(c.cell[i].map) * kWays * kWays + std::min(int(q * kWays), kWays - 1) * kWays + std::min(int(p * kWays), kWays - 1);
        if (!c.npoints[at]) return c.cell[i].of.mid;
        // Of the kept places, by what each brings: the nearer part of a cell brings more, and it is also the part that an edge before it hides first.
        const int n8 = c.npoints[at];
        float by[64], sum = 0;
        for (int j = 0; j < n8; ++j) { const V d = c.points[at * kKept + j] - x; const float d2 = std::max(dot(d, d), 1e-8f); by[j] = set_weigh ? std::max(dot(d, n), 0.f) / (d2 * std::sqrt(d2)) : 1.f, sum += by[j]; }
        int j = std::min(int(u * n8), n8 - 1);
        if (sum > 0) { u *= sum; for (j = 0; j + 1 < n8 && u >= by[j]; ++j) u -= by[j]; }
        tint = c.tints[at * kKept + j];
        return c.points[at * kKept + j];
    }
    // On the finest cell's own faces that look this way.
    const Cell& k = c.cell[i];
    float all = 0;
    auto part = [&](uint32_t t) { const Tri& q = b.tri[t]; const V d = q.a - x; const float d2 = std::max(dot(d, d), 1e-8f), far = std::sqrt(d2); return (q.cell ? far : grey(q.e) * std::max(-dot(q.n, d), 0.f) * q.area) * (set_weigh ? (std::max(dot(d, n), 0.f) + .1f * k.of.size) / (d2 * d2) : 1.f); };
    for (uint32_t t = k.first; t < k.first + k.count; ++t) all += part(t);
    if (all <= 0) return k.of.mid;
    u *= all;
    for (uint32_t t = k.first; t < k.first + k.count; ++t) { const float p = part(t); if (u < p || t + 1 == k.first + k.count) { tint = b.tri[t].e * (1 / std::max(grey(b.tri[t].e), 1e-20f)); return b.node[(size_t(1) << b.deep) + t].mid; } u -= p; }
    return k.of.mid;
}
// An open shutter: the world, the body and the lit places at some moments of it, evenly spread about its middle.
struct Shutter { int n = 0; World* world[16]; const Spot* spots = nullptr; const V* moves = nullptr; };
static Shutter shutter_;
extern "C" void shutter(int n, World** worlds, const Spot* spots, const float* moves) { shutter_ = {}; shutter_.n = n; for (int i = 0; i < n; ++i) shutter_.world[i] = worlds[i]; shutter_.spots = spots, shutter_.moves = (const V*)moves; }
static const int kGroups = 8;
struct Heard {  // by group of cells: what was asked, and of that what arrives; in units of the place's whole light
    V asked[kGroups] = {}, seen[kGroups] = {}, whole[kGroups] = {};
    V lasked, lseen;  // of the lobe's light, by what each cell brings to it
    V narrow;
    float n = 0;
    bool open = false, stopped = false;
};
static std::vector<uint8_t> ownMask_;
extern "C" void own_mask(uint8_t* o) { memcpy(o, ownMask_.data(), ownMask_.size()); }
extern "C" void lit_cells(World* w, const Spot* s, int W, int H, const Set* set_, float* matte_, float* lobe_, float* share_, double* stats) {
    const Set set = *set_;
    const Body& b = w->body;
    const Cells& cs = cells_;
    const int N = W * H;
    struct Whole { V m, l; Sym ways; float near = 0, c = 0, close = 0; };
    std::vector<Whole> whole(N);
    std::vector<Heard> heard(N);
    std::vector<uint8_t> state(N, 0);
    std::atomic<long long> cast{0}, looked{0}, lit{0}, owned{0}, needed{0}, taken{0};
    // Groups: the body cut into a few, the same for the whole picture.
    std::vector<int> group(cs.cell.size(), 0);
    if (set.groups > 1 && !cs.cell.empty()) {
        std::vector<int> at{0};
        while (int(at.size()) < std::min(set.groups, kGroups)) {
            int best = -1; float most = 0;
            for (size_t k = 0; k < at.size(); ++k) { const Cell& q = cs.cell[at[k]]; const float v = q.leaf ? 0 : q.of.w * q.of.size * q.of.size; if (v > most) most = v, best = int(k); }
            if (best < 0) break;
            const int i = at[best];
            at[best] = cs.cell[i].child[0], at.push_back(cs.cell[i].child[1]);
        }
        for (size_t k = 0; k < at.size(); ++k) group[at[k]] = int(k);
        std::vector<uint8_t> set_(cs.cell.size(), 0);
        for (int i : at) set_[i] = 1;
        for (size_t i = 0; i < cs.cell.size(); ++i) if (!cs.cell[i].leaf && set_[i]) for (int h : cs.cell[i].child) group[h] = group[i], set_[h] = 1;
    }
    // Asks about `many` cells of the place's sum. A cell is asked where a number of the pixel's and the cell's own lies under its part: so asking more adds to what was asked.
    auto ask = [&](int i, uint32_t share, const Parts& p, float many, float after, Heard& o, bool own, long long& rays) {
        const Spot& q = s[i];
        const V from = q.at + q.g * 1e-4f;
        for (int k = 0; k < p.n; ++k) {
            const Part& a = p.p[k];
            const float want = many * a.c / p.c, had = after * a.c / p.c;
            const uint32_t id = cs.cell[a.cell].id ^ (own ? 0x9e37u : 0u);
            const float t = std::fmod(radical(share) + turned(id), 1.f);
            const int g = group[a.cell];
            const float mc = grey(a.m) / std::max(grey(p.m), 1e-20f), lc = grey(a.l) / std::max(grey(p.l), 1e-20f);
            const V whole = set.colour ? (a.m + a.l) * (1 / std::max(grey(a.m + a.l), 1e-20f)) : V{1, 1, 1};
            for (int r = 0; r < 4096 && r + t < want; ++r) {
                if (r + t < had) continue;
                const float u = std::fmod(second(share) + turned(id + 7) + r * .618034f, 1.f);
                V tint = whole;
                const V to = placeIn(b, cs, a.cell, u, q.at, q.n, a.close > 0, tint) - from;
                if (!set.colour) tint = {1, 1, 1};
                const float far = len(to), rare = 1 / std::min(want, 1.f) / (want > 1 ? std::ceil(want - t) : 1.f), weight = mc * rare;
                const V d = to * (1 / far), e = bent(d, q.g);
                if (dot(d, q.n) <= 0) continue;  // under the place's horizon: the sum has left it out, so it says nothing of the rest
                ++rays;
                float hit = meets(w->rtc, from, e, 1e-4f, std::max(far - (a.close > 0 ? .0002f * far : cs.near), 2e-4f)), open = hit < 1e29f ? 0 : 1;
                if (open > 0 && a.close > 0) {
                    ++rays;
                    const float self = meets(b.rtc, from, e, 0, far * .9998f - 1e-5f);
                    if (self < 1e29f) hit = self, open = a.out * (1 - a.close) / (a.out + (1 - a.out) * a.close);
                }
                o.asked[g] += tint * weight, o.lasked += tint * (lc * rare), o.n += 1;
                if (hit < 1e29f) o.stopped = true, o.narrow += V{1 / std::max(hit, 1e-4f) - 1 / far, 1, 0};
                if (open > 0) o.open = true, o.seen[g] += tint * (weight * open), o.lseen += tint * (lc * rare * open);
            }
            if (!after) o.whole[g] += whole * mc;
        }
    };
    const float first = set.settle ? 1.f : float(set.rays);
    rows(H, [&](int y) {
        thread_local Parts p;
        long long r = 0;
        for (int x = 0; x < W; ++x) {
            const int i = y * W + x;
            if (s[i].id < 0) continue;
            const Lobe lo = lobeOf(s[i]);
            sumCells(b, s[i], lobe_ ? &lo : nullptr, set, p);
            whole[i] = {p.m, p.l, p.ways, p.near, p.c, p.c > 0 ? p.close / p.c : 0}, looked += p.looked, taken += p.n, ++lit;
            if (p.c > 0) ask(i, longShare(x, y), p, first, 0, heard[i], false, r);
        }
        cast += r;
    });
    const int BW = (W + 3) / 4, BH = (H + 3) / 4;
    if (set.settle) {
        std::vector<uint8_t> say(BW * BH, 0);
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const Heard& t = heard[y * W + x]; say[y / 4 * BW + x / 4] |= (t.open ? 1 : 0) | (t.stopped ? 2 : 0); }
        rows(H, [&](int y) {
            thread_local Parts p;
            long long r = 0;
            for (int x = 0; x < W; ++x) {
                const int i = y * W + x;
                int all = 0;
                for (int v = -2; v <= 2; ++v) for (int u = -2; u <= 2; ++u) { const int X = x / 4 + u, Y = y / 4 + v; if (X >= 0 && Y >= 0 && X < BW && Y < BH) all |= say[Y * BW + X]; }
                state[i] = all == 1 ? 1 : all == 2 ? 2 : 0;
                if (all != 3 || s[i].id < 0 || whole[i].c <= 0) continue;
                const Lobe lo = lobeOf(s[i]);
                sumCells(b, s[i], lobe_ ? &lo : nullptr, set, p);
                Heard all_;
                ask(i, longShare(x, y), p, float(set.rays), 0, all_, false, r);  // the first ray's among them
                heard[i] = all_, ++needed;
            }
            cast += r;
        });
    }
    std::vector<V> edge(BW * BH);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) edge[y / 4 * BW + x / 4] += heard[y * W + x].narrow;
    // How far the share may be told by neighbours, as the rays themselves say: the mean of a window goes wrong by how much the share bends in it, and one-sided by how much it climbs. By blocks of 4 x 4 pixels, along rows and columns.
    struct Block { V at, g; float asked = 0, seen = 0, n = 0; bool is = false; };
    std::vector<Block> block(set.bend > 0 ? BW * BH : 0);
    std::vector<float> bendX(BW * BH, 1e9f), bendY(BW * BH, 1e9f);
    if (set.bend > 0) {
        rows(BH, [&](int Y) {
            for (int X = 0; X < BW; ++X) {
                Block& o = block[Y * BW + X];
                static const int from[16] = {5, 6, 9, 10, 1, 2, 4, 7, 8, 11, 13, 14, 0, 3, 12, 15};
                float step = 0;
                for (int k : from) {
                    const int x = X * 4 + k % 4, y = Y * 4 + k / 4;
                    if (x >= W || y >= H) continue;
                    const int i = y * W + x;
                    if (s[i].id < 0 || whole[i].c <= 0) continue;
                    if (!o.is) { o.is = true, o.at = s[i].at, o.g = s[i].n; const int j = i + (x % 4 < 2 ? 1 : -1), l = i + (y % 4 < 2 ? W : -W); step = 1e-3f; for (int q : {j, l}) if (q >= 0 && q < N && s[q].id >= 0) { const V d = s[q].at - o.at; if (std::abs(dot(d, s[i].g)) < .35f * len(d) + 1e-5f) step = std::max(step, len(d) * 1.5f); } }
                    if (std::abs(dot(s[i].at - o.at, o.g)) > step || dot(s[i].n, o.g) < .9f) continue;
                    V a, q;
                    for (int g = 0; g < kGroups; ++g) a += heard[i].asked[g], q += heard[i].seen[g];
                    o.asked += grey(a), o.seen += grey(q), o.n += heard[i].n;
                }
            }
        });
        std::vector<float> rawX(BW * BH, 1e9f), rawY(BW * BH, 1e9f);
        rows(BH, [&](int Y) {
            for (int X = 0; X < BW; ++X) {
                const Block& o = block[Y * BW + X];
                if (!o.is) continue;
                struct Band { float asked = 0, seen = 0, n = 0; };
                auto band = [&](bool alongX, int lo, int hi, int across) {
                    Band t;
                    for (int a = lo; a <= hi; ++a) for (int c = -across; c <= across; ++c) {
                        const int x = X + (alongX ? a : c), y = Y + (alongX ? c : a);
                        if (x < 0 || y < 0 || x >= BW || y >= BH) continue;
                        const Block& q = block[y * BW + x];
                        if (!q.is || dot(q.g, o.g) < .9f || std::abs(dot(q.at - o.at, o.g)) > .12f * len(q.at - o.at) + 1e-3f) continue;
                        t.asked += q.asked, t.seen += q.seen, t.n += q.n;
                    }
                    return t;
                };
                for (int k = 0; k < 2; ++k) {
                    float wide = 24;
                    static const int in[3] = {1, 0, 0}, lo[3] = {3, 2, 1}, hi[3] = {5, 3, 1}, across[3] = {3, 2, 1};
                    static const float size[4] = {24, 12, 6, 2};
                    for (int r = 0; r < 3; ++r) {
                        const Band c = band(!k, -in[r], in[r], across[r]), a = band(!k, -hi[r], -lo[r], across[r]), b = band(!k, lo[r], hi[r], across[r]);
                        if (c.asked <= 0) break;
                        const float C = c.seen / c.asked, A = a.asked > 0 ? a.seen / a.asked : C, B = b.asked > 0 ? b.seen / b.asked : C, m = (a.seen + b.seen + c.seen) / (a.asked + b.asked + c.asked);
                        const bool two = a.n >= .3f * b.n && b.n >= .3f * a.n;
                        const float D = two ? std::abs(.5f * (A + B) - C) : (a.n > b.n ? std::abs(A - C) : std::abs(B - C));
                        const float noise = std::sqrt(std::max(m * (1 - m), .003f) * (1 / std::max(a.n + b.n, 1.f) + 1 / std::max(c.n, 1.f)));
                        const float most = set.bend * m + .002f + set.sure * noise;
                        if (D <= most) break;
                        const float t = std::max(std::sqrt(most / D), size[r + 1] / size[r]);
                        wide = size[r] * t;
                        if (t > size[r + 1] / size[r]) break;
                    }
                    (k ? rawY : rawX)[Y * BW + X] = wide;
                }
            }
        });
        rows(BH, [&](int Y) {
            for (int X = 0; X < BW; ++X) for (int k = 0; k < 2; ++k) {
                float sum = 0, by = 0;
                for (int v = -1; v <= 1; ++v) for (int u = -1; u <= 1; ++u) { const int x = X + u, y = Y + v; if (x < 0 || y < 0 || x >= BW || y >= BH) continue; const float q = (k ? rawY : rawX)[y * BW + x]; if (q > 1e8f) continue; const float t = (2 - std::abs(u)) * (2 - std::abs(v)); sum += t / q, by += t; }
                (k ? bendY : bendX)[Y * BW + X] = sum > 0 ? by / sum : 1e9f;
            }
        });
    }
    struct Window { float x = 1, y = 1, tol = 0; };
    std::vector<Window> window(N);
    auto over = [&](int x, int y, auto&& take) {
        const int i = y * W + x, X = int(std::ceil(window[i].x)), Y = int(std::ceil(window[i].y));
        for (int v = -Y; v <= Y; ++v) for (int u = -X; u <= X; ++u) {
            const int j = (y + v) * W + x + u;
            if (x + u < 0 || y + v < 0 || x + u >= W || y + v >= H || s[j].id < 0) continue;
            const float k = std::max(1 - std::abs(u) / (window[i].x + 1), 0.f) * std::max(1 - std::abs(v) / (window[i].y + 1), 0.f);
            if (k <= 0 || std::abs(dot(s[j].at - s[i].at, s[i].g)) > window[i].tol || dot(s[j].n, s[i].n) < .9f || whole[j].c <= 0) continue;
            take(j, k);
        }
    };
    std::vector<Heard> mine(N);
    rows(H, [&](int y) {
        thread_local Parts p;
        long long r = 0;
        for (int x = 0; x < W; ++x) {
            const int i = y * W + x;
            if (s[i].id < 0 || whole[i].c <= 0 || state[i]) continue;
            V e;
            for (int v = -1; v <= 1; ++v) for (int u = -1; u <= 1; ++u) { const int X = x / 4 + u, Y = y / 4 + v; if (X >= 0 && Y >= 0 && X < BW && Y < BH) e += edge[Y * BW + X]; }
            const float fast = e.y > 0 ? e.x / e.y : 0;
            auto side = [&](int dx, int dy) {
                for (int k : {1, -1}) { const int X = x + k * dx, Y = y + k * dy; if (X < 0 || Y < 0 || X >= W || Y >= H) continue; const Spot& q = s[Y * W + X]; if (q.id < 0) continue; const V d = q.at - s[i].at; if (std::abs(dot(d, s[i].g)) < .35f * len(d) + 1e-5f) return d * float(k); }
                return V{};
            };
            const V ax = side(1, 0), ay = side(0, 1);
            auto wide = [&](V a) { const float l = len(a); if (l <= 0) return 0.f; return fast > 0 ? 3.46f * std::sqrt(std::max(form(whole[i].ways, a * (1 / l)), 1e-10f)) / fast / l : 1e9f; };
            const float wx = wide(ax), wy = wide(ay);
            Window& win = window[i];
            win.tol = 1.5f * std::max(len(ax), len(ay)) + 1e-4f;
            win.x = std::clamp(set.reach * wx, 1.f, float(set.widest)), win.y = std::clamp(set.reach * wy, 1.f, float(set.widest));
            const float bx = bendX[y / 4 * BW + x / 4], by = bendY[y / 4 * BW + x / 4];
            win.x = std::max(std::min(win.x, bx), 1.f), win.y = std::max(std::min(win.y, by), 1.f);
            const bool bends = std::min(bx, by) < set.dense;  // here its rays are asked more densely, and told by fewer
            if (bends) win.x = std::max(std::min(win.x, bx * .5f), 1.f), win.y = std::max(std::min(win.y, by * .5f), 1.f);
            float n = 0;
            over(x, y, [&](int j, float k) { n += k * heard[j].n; });
            if ((!bends && std::min(wx, wy) >= set.least && n >= set.few && whole[i].close < .15f) || set.own <= 0) continue;
            const Lobe lo = lobeOf(s[i]);
            sumCells(b, s[i], lobe_ ? &lo : nullptr, set, p);
            ask(i, longShare(x, y), p, float(set.own), 0, mine[i], true, r);
            ++owned;
        }
        cast += r;
    });
    ownMask_.assign(N, 0);
    for (int i = 0; i < N; ++i) if (mine[i].n > 0) heard[i] = mine[i], ownMask_[i] = 1;
    // Rows first, each pixel with its own width, then columns: what a card does.
    struct Sum { V a, q, la, ls; };
    std::vector<Sum> row(set.apart ? N : 0);
    auto along = [&](int i, int x, int y, int dx, int dy, float width, auto&& take) {
        const int R = int(std::ceil(width));
        for (int u = -R; u <= R; ++u) {
            const int X = x + u * dx, Y = y + u * dy;
            if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
            const int j = Y * W + X;
            const float k = 1 - std::abs(u) / (width + 1);
            if (k <= 0 || s[j].id < 0 || std::abs(dot(s[j].at - s[i].at, s[i].g)) > window[i].tol || dot(s[j].n, s[i].n) < .9f || whole[j].c <= 0) continue;
            take(j, k);
        }
    };
    if (set.apart) rows(H, [&](int y) {
        for (int x = 0; x < W; ++x) {
            const int i = y * W + x;
            if (s[i].id < 0 || whole[i].c <= 0) continue;
            Sum& o = row[i];
            along(i, x, y, 1, 0, window[i].x, [&](int j, float k) { o.a += heard[j].asked[0] * k, o.q += heard[j].seen[0] * k, o.la += heard[j].lasked * k, o.ls += heard[j].lseen * k; });
        }
    });
    rows(H, [&](int y) {
        for (int x = 0; x < W; ++x) {
            const int i = y * W + x;
            const Whole& u = whole[i];
            V part, lpart;
            if (s[i].id >= 0 && u.c > 0) {
                if (state[i]) part = lpart = state[i] == 1 ? V{1, 1, 1} : V{};
                else if (set.apart) {
                    Sum o;
                    along(i, x, y, 0, 1, window[i].y, [&](int j, float k) { o.a += row[j].a * k, o.q += row[j].q * k, o.la += row[j].la * k, o.ls += row[j].ls * k; });
                    part = ::over(o.q, o.a), lpart = grey(o.la) > 0 ? ::over(o.ls, o.la) : part;
                } else {
                    V asked[kGroups] = {}, seen[kGroups] = {}, a, q, sum, by, la, ls;
                    over(x, y, [&](int j, float k) { la += heard[j].lasked * k, ls += heard[j].lseen * k; for (int g = 0; g < kGroups; ++g) asked[g] += heard[j].asked[g] * k, seen[g] += heard[j].seen[g] * k; });
                    for (int g = 0; g < kGroups; ++g) a += asked[g], q += seen[g];
                    const V all = ::over(q, a);
                    for (int g = 0; g < kGroups; ++g) by += heard[i].whole[g], sum += heard[i].whole[g] * (grey(asked[g]) > 0 ? ::over(seen[g], asked[g]) : all);
                    part = grey(by) > 0 ? ::over(sum, by) : all;
                    lpart = grey(la) > 0 ? ::over(ls, la) : part;
                }
            }
            ((V*)matte_)[i] = u.m * part;
            if (lobe_) ((V*)lobe_)[i] = u.l * lpart;
            if (share_) share_[i] = grey(part);
        }
    });
    if (stats) { const double k = std::max<double>(lit, 1); stats[0] = cast / k, stats[1] = 0, stats[2] = looked / k, stats[3] = owned / k, stats[4] = needed / k, stats[5] = k, stats[6] = taken / k; }
}

// ---- The same light from fewer places. One pixel of each 2 x 2 takes the light and some rays; how far its rays may be shared is found as before. Where that is far, the pixels between read their neighbours' light; where it isn't, or where no neighbour lies on their surface, they go on a list and ask for themselves.
struct Coarse {
    int rays = 4;          // of a place
    int own = 16;          // of a pixel on the list, at most
    int early = 4;         // after so many a pixel stops whose rays all say the same as the places about it; 0: never
    float dense = 20;      // pixels: under this width a pixel is on the list
    float bend = .1f, sure = 1;
    float alike = .9f;     // of normals
    float reach = .2f;
    float widest = 24;
    float closer = .15f;   // a place of whose light more than this is close asks for itself; over 1: never
    int alone = 16;        // rays of a pixel with no place on its surface
    float turned = 0;
    float uneven = 1e9f;   // a pixel is on the list too where the light of the places about it differs by more than this part
};
extern "C" void lit_coarse(World* w, const Spot* s, int W, int H, const Set* set_, const Coarse* how_, float* matte_, uint8_t* kind, double* stats) {
    const Set set = *set_;
    const Coarse how = *how_;
    const Body& b = w->body;
    const Cells& cs = cells_;
    const int w2 = (W + 1) / 2, h2 = (H + 1) / 2, N2 = w2 * h2, N0 = W * H;
    struct Place { int px = -1; V m, way, asked, seen, share; float n = 0, narrow = 0, stopped = 0, close = 0, wx = 0, wy = 0, tol = 0, w[2] = {0, 0}; Sym ways; };
    std::vector<Place> at(N2);
    std::atomic<long long> cast{0}, lit{0}, listed{0}, sums{0}, castOwn{0};
    const V* moves = shutter_.n ? shutter_.moves : nullptr;
    auto ask = [&](int i, uint32_t share, const Parts& p, float many, float after, uint32_t salt, V& asked, V& seen, float& n, float& narrow, float& stopped, long long& rays) {
        int turn = int(share * 5 % 16);
        for (int k = 0; k < p.n; ++k) {
            const Part& a = p.p[k];
            const float want = many * a.c / p.c, had = after * a.c / p.c;
            const uint32_t id = cs.cell[a.cell].id ^ salt;
            const float t = std::fmod(radical(share) + turned(id), 1.f), mc = grey(a.m) / std::max(grey(p.m), 1e-20f);
            const V whole = a.m * (1 / std::max(grey(a.m), 1e-20f));
            for (int r = 0; r < 64 && r + t < want; ++r) {
                if (r + t < had) continue;
                V tint = whole;
                const int moment = shutter_.n ? turn++ % shutter_.n : 0;  // each ray looks at a moment of its own
                const World* world = shutter_.n ? shutter_.world[moment] : w;
                const Spot& q = shutter_.n ? shutter_.spots[size_t(moment) * N0 + i] : s[i];
                const V from = q.at + q.g * 1e-4f;
                V to = placeIn(b, cs, a.cell, std::fmod(second(share) + turned(id + 7) + r * .618034f, 1.f), s[i].at, s[i].n, a.close > 0, tint) - from;
                if (shutter_.n && !cs.move.empty()) to += cs.move[a.cell] * ((moment + .5f) / shutter_.n - .5f);
                const float far = len(to), weight = mc / std::min(want, 1.f) / (want > 1 ? std::ceil(want - t) : 1.f);
                const V d = to * (1 / far), e = bent(d, q.g);
                if (dot(d, q.n) <= 0) continue;
                ++rays;
                float hit = meets(world->rtc, from, e, 1e-4f, std::max(far - (a.close > 0 ? .0002f * far : cs.near), 2e-4f)), open = hit < 1e29f ? 0 : 1;
                if (open > 0 && a.close > 0) { ++rays; const float self = meets(world->body.rtc, from, e, 0, far * .9998f - 1e-5f); if (self < 1e29f) hit = self, open = a.out * (1 - a.close) / (a.out + (1 - a.out) * a.close); }
                asked += tint * weight, seen += tint * (weight * open), n += 1;
                if (hit < 1e29f) narrow += 1 / std::max(hit, 1e-4f) - 1 / far, stopped += 1;
            }
        }
    };
    auto stepOf = [&](int i, int dx, int dy) {  // to the nearer of the two pixels beside it that may lie on its surface: at an outline the other lies far behind
        const int x = i % W, y = i / W;
        V best;
        float least = 1e30f;
        for (int k : {1, -1}) { const int X = x + k * dx, Y = y + k * dy; if (X < 0 || Y < 0 || X >= W || Y >= H) continue; const Spot& q = s[Y * W + X]; if (q.id < 0) continue; const V d = q.at - s[i].at; const float l = len(d); if (std::abs(dot(d, s[i].g)) < .35f * l + 1e-5f && l < least) best = d * float(k), least = l; }
        return best;
    };
    // The places.
    rows(h2, [&](int y) {
        thread_local Parts p;
        long long r = 0;
        for (int x = 0; x < w2; ++x) {
            Place& o = at[y * w2 + x];
            const int first = ((x ^ y) & 1) + 2 * ((y & 1) ^ (x >> 1 & 1));
            for (int k = 0; k < 4 && o.px < 0; ++k) { const int c = first ^ k, X = 2 * x + (c & 1), Y = 2 * y + (c >> 1); if (X < W && Y < H && s[Y * W + X].id >= 0) o.px = Y * W + X; }
            if (o.px < 0) continue;
            ++lit;
            const Spot& q = s[o.px];
            sumCells(b, q, nullptr, set, p, moves ? moves + o.px : nullptr);
            ++sums;
            o.m = p.m, o.way = p.way, o.ways = p.ways, o.close = p.c > 0 ? p.close / p.c : 0;
            const V ax = stepOf(o.px, 1, 0), ay = stepOf(o.px, 0, 1);
            o.wx = len(ax), o.wy = len(ay), o.tol = 1.5f * std::max(o.wx, o.wy) + 1e-4f;
            o.w[0] = o.wx > 0 ? 3.46f * std::sqrt(std::max(form(p.ways, ax * (1 / o.wx)), 1e-10f)) / o.wx : 0;
            o.w[1] = o.wy > 0 ? 3.46f * std::sqrt(std::max(form(p.ways, ay * (1 / o.wy)), 1e-10f)) / o.wy : 0;
            if (p.c <= 0) continue;
            ask(o.px, longShare(x, y), p, float(how.rays), 0, 0, o.asked, o.seen, o.n, o.narrow, o.stopped, r);
        }
        cast += r;
    });
    auto same = [&](int i, int j, float tol, float alike) { return std::abs(dot(s[j].at - s[i].at, s[i].g)) <= tol && dot(s[j].n, s[i].n) >= alike; };
    // How far they may be shared: by blocks of 2 x 2 places.
    const int BW = (w2 + 1) / 2, BH = (h2 + 1) / 2;
    struct Block { V at, g; float asked = 0, seen = 0, n = 0, narrow = 0, stopped = 0; bool is = false; };
    std::vector<Block> block(BW * BH);
    std::vector<float> bx(BW * BH, 0), by(BW * BH, 0);
    for (int Y = 0; Y < BH; ++Y) for (int X = 0; X < BW; ++X) {
        Block& o = block[Y * BW + X];
        float tol = 0;
        for (int k = 0; k < 4; ++k) {
            const int x = 2 * X + (k & 1), y = 2 * Y + (k >> 1);
            if (x >= w2 || y >= h2) continue;
            const Place& q = at[y * w2 + x];
            if (q.px < 0 || q.n <= 0) continue;
            o.narrow += q.narrow, o.stopped += q.stopped;
            if (!o.is) o.is = true, o.at = s[q.px].at, o.g = s[q.px].n, tol = q.tol;
            if (std::abs(dot(s[q.px].at - o.at, o.g)) > tol || dot(s[q.px].n, o.g) < .9f) continue;
            o.asked += grey(q.asked), o.seen += grey(q.seen), o.n += q.n;
        }
    }
    rows(BH, [&](int Y) {
        for (int X = 0; X < BW; ++X) {
            const Block& o = block[Y * BW + X];
            if (!o.is) continue;
            struct Band { float asked = 0, seen = 0, n = 0; };
            auto band = [&](bool alongX, int lo, int hi, int across) {
                Band t;
                for (int a = lo; a <= hi; ++a) for (int c = -across; c <= across; ++c) {
                    const int x = X + (alongX ? a : c), y = Y + (alongX ? c : a);
                    if (x < 0 || y < 0 || x >= BW || y >= BH) continue;
                    const Block& q = block[y * BW + x];
                    if (!q.is || dot(q.g, o.g) < .9f || std::abs(dot(q.at - o.at, o.g)) > .12f * len(q.at - o.at) + 1e-3f) continue;
                    t.asked += q.asked, t.seen += q.seen, t.n += q.n;
                }
                return t;
            };
            for (int k = 0; k < 2; ++k) {
                float wide = 24;
                static const int in[3] = {1, 0, 0}, lo[3] = {3, 2, 1}, hi[3] = {5, 3, 1};
                static const float size[4] = {24, 12, 6, 2};
                for (int r = 0; r < 3; ++r) {
                    const Band c = band(!k, -in[r], in[r], 3 - r), a = band(!k, -hi[r], -lo[r], 3 - r), e = band(!k, lo[r], hi[r], 3 - r);
                    if (c.asked <= 0) break;
                    const float C = c.seen / c.asked, A = a.asked > 0 ? a.seen / a.asked : C, B = e.asked > 0 ? e.seen / e.asked : C, m = (a.seen + e.seen + c.seen) / (a.asked + e.asked + c.asked);
                    const bool two = a.n >= .3f * e.n && e.n >= .3f * a.n;
                    const float D = two ? std::abs(.5f * (A + B) - C) : (a.n > e.n ? std::abs(A - C) : std::abs(B - C));
                    const float most = how.bend * m + .002f + how.sure * std::sqrt(std::max(m * (1 - m), .003f) * (1 / std::max(a.n + e.n, 1.f) + 1 / std::max(c.n, 1.f)));
                    if (D <= most) break;
                    const float t = std::max(std::sqrt(most / D), size[r + 1] / size[r]);
                    wide = size[r] * t;
                    if (t > size[r + 1] / size[r]) break;
                }
                (k ? by : bx)[Y * BW + X] = 1 / wide;
            }
        }
    });
    // Each place's widths in pixels, and whether its pixels ask for themselves.
    std::vector<uint8_t> dense(N2, 0);
    rows(h2, [&](int y) {
        for (int x = 0; x < w2; ++x) {
            Place& o = at[y * w2 + x];
            if (o.px < 0 || o.n <= 0) continue;
            float sx = 0, sy = 0, sum = 0, narrow = 0, stopped = 0;
            for (int v = -1; v <= 1; ++v) for (int u = -1; u <= 1; ++u) {
                const int X = x / 2 + u, Y = y / 2 + v;
                if (X < 0 || Y < 0 || X >= BW || Y >= BH) continue;
                const Block& q = block[Y * BW + X];
                narrow += q.narrow, stopped += q.stopped;
                if (!q.is) continue;
                const float t = (2 - std::abs(u)) * (2 - std::abs(v));
                sx += t * bx[Y * BW + X], sy += t * by[Y * BW + X], sum += t;
            }
            const float fast = stopped > 0 ? narrow / stopped : 0, ux = sum > 0 ? sum / sx : 1e9f, uy = sum > 0 ? sum / sy : 1e9f;
            const float ex = fast > 0 ? o.w[0] / fast : 1e9f, ey = fast > 0 ? o.w[1] / fast : 1e9f;
            const bool bends = std::min(ux, uy) < how.dense;
            dense[y * w2 + x] = stopped > 0 && (bends || std::min(ex, ey) < 3 || o.close >= how.closer);
            if (o.close >= how.closer) dense[y * w2 + x] = 1;
            o.w[0] = std::max(std::min(std::clamp(how.reach * ex, 1.f, how.widest), ux * (bends ? .5f : 1)), 1.f);
            o.w[1] = std::max(std::min(std::clamp(how.reach * ey, 1.f, how.widest), uy * (bends ? .5f : 1)), 1.f);
        }
    });
    // Their shares, by rows and columns over places.
    struct Sum { V a, q; };
    std::vector<Sum> row(N2);
    auto along = [&](int x, int y, int k, auto&& take) {
        const Place& o = at[y * w2 + x];
        const float wide = std::max(o.w[k] * .5f, 1.f);
        const int R = int(std::ceil(wide));
        for (int u = -R; u <= R; ++u) {
            const int X = x + (k ? 0 : u), Y = y + (k ? u : 0);
            if (X < 0 || Y < 0 || X >= w2 || Y >= h2) continue;
            const Place& q = at[Y * w2 + X];
            const float f = 1 - std::abs(u) / (wide + 1);
            if (f <= 0 || q.px < 0 || !same(o.px, q.px, 2 * o.tol, .9f)) continue;
            take(Y * w2 + X, f);
        }
    };
    rows(h2, [&](int y) { for (int x = 0; x < w2; ++x) if (at[y * w2 + x].px >= 0) along(x, y, 0, [&](int j, float f) { Sum& o = row[y * w2 + x]; o.a += at[j].asked * f, o.q += at[j].seen * f; }); });
    rows(h2, [&](int y) { for (int x = 0; x < w2; ++x) if (at[y * w2 + x].px >= 0) { Sum o; along(x, y, 1, [&](int j, float f) { o.a += row[j].a * f, o.q += row[j].q * f; }); at[y * w2 + x].share = ::over(o.q, o.a); } });
    // The pixels: read from the places about them, or put on the list.
    struct Own { V m, asked, seen; float n = 0; };
    std::vector<int> mine(W * H, -1);
    std::vector<int> list;
    std::vector<V> read(W * H);
    std::vector<uint8_t> alone(W * H, 0);
    auto from = [&](int i, V& light, V& share, V& all, bool& edge) {
        const int x = i % W, y = i / W;
        float sum = 0;
        light = share = all = {};
        edge = false;
        float least = 1e30f, most = 0;
        for (int v = -1; v <= 1; ++v) for (int u = -1; u <= 1; ++u) {
            const int X = x / 2 + u, Y = y / 2 + v;
            if (X < 0 || Y < 0 || X >= w2 || Y >= h2) continue;
            const Place& q = at[Y * w2 + X];
            if (q.px < 0) continue;
            const float dx = std::abs(q.px % W - x), dy = std::abs(q.px / W - y), f = std::max(2.5f - dx, 0.f) * std::max(2.5f - dy, 0.f);
            if (f <= 0 || !same(i, q.px, q.tol, how.alike)) continue;
            if (dense[Y * w2 + X]) edge = true;
            const float h = dot(q.way, s[q.px].n), k = (std::max(dot(q.way, s[i].n), 0.f) + .1f) / (std::max(h, 0.f) + .1f);
            if (k < how.turned || k > 1 / how.turned) edge = true;  // turned so far that it has to look for itself
            const float g = grey(q.m) * k;
            if (dx <= 2 && dy <= 2) least = std::min(least, g), most = std::max(most, g);
            light += q.m * q.share * (f * k), all += q.m * (f * k), share += q.share * f, sum += f;
        }
        if (most > least * (1 + how.uneven)) edge = true;
        if (sum > 0) light = light * (1 / sum), share = share * (1 / sum), all = all * (1 / sum);
        return sum;
    };
    for (int i = 0; i < W * H; ++i) {
        if (s[i].id < 0) continue;
        V l, sh, all;
        bool edge;
        const float sum = from(i, l, sh, all, edge);
        read[i] = l;
        if (sum <= 0 || edge) mine[i] = int(list.size()), list.push_back(i);
        if (kind) kind[i] = sum <= 0 ? 2 : edge ? 1 : 0;
        alone[i] = sum <= 0;
    }
    listed = (long long)list.size();
    std::vector<Own> own(list.size());
    rows(int(list.size() / 256 + 1), [&](int r_) {
        thread_local Parts p;
        long long r = 0;
        for (size_t k = size_t(r_) * 256; k < std::min(list.size(), size_t(r_ + 1) * 256); ++k) {
            const int i = list[k], x = i % W, y = i / W;
            sumCells(b, s[i], nullptr, set, p, moves ? moves + i : nullptr);
            ++sums;
            Own& o = own[k];
            o.m = p.m;
            if (p.c <= 0) continue;
            float narrow = 0, stopped = 0;
            const uint32_t salt = 0x9e37u;
            const float first = how.early > 0 ? float(how.early) : float(how.own);
            ask(i, longShare(x, y), p, first, 0, salt, o.asked, o.seen, o.n, narrow, stopped, r);
            if (alone[i] && how.alone <= how.early) continue;
            if (how.early > 0 && how.early < how.own) {
                V l, sh, all;
                bool edge;
                const float about = from(i, l, sh, all, edge), mineS = grey(o.seen) / std::max(grey(o.asked), 1e-20f);
                if (about > 0 && o.n > 0 && (stopped == 0 || stopped == o.n) && std::abs(mineS - grey(sh)) < .02f) continue;
                Own again;  // more rays than before hold the first ones
                again.m = p.m;
                long long r2 = 0;
                ask(i, longShare(x, y), p, float(how.own), 0, salt, again.asked, again.seen, again.n, narrow, stopped, r2);
                r += std::max<long long>(r2 - (long long)o.n, 0);
                o = again;
            }
        }
        cast += r, castOwn += r;
    });
    // The listed pixels among themselves, by rows and columns, over half as wide as the narrowest width of the places about them.
    struct Wide { float x = 24, y = 24, tol = 1e-4f; };
    std::vector<Wide> wideOf(list.size());
    std::vector<Sum> rowOf(list.size());
    auto amid = [&](size_t k, int dx, int dy, float width, auto&& take) {
        const int i = list[k], x = i % W, y = i / W, R = int(std::ceil(width));
        for (int u = -R; u <= R; ++u) {
            const int X = x + u * dx, Y = y + u * dy;
            if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
            const int j = Y * W + X;
            const float f = 1 - std::abs(u) / (width + 1);
            if (f > 0 && mine[j] >= 0 && same(i, j, wideOf[k].tol, .9f)) take(mine[j], f);
        }
    };
    for (int pass = 0; pass < 2; ++pass) rows(int(list.size() / 256 + 1), [&](int r_) {
        for (size_t k = size_t(r_) * 256; k < std::min(list.size(), size_t(r_ + 1) * 256); ++k) {
            const int i = list[k], x = i % W, y = i / W;
            Wide& o = wideOf[k];
            Sum t;
            if (pass == 0) {
                bool some = false;
                o.tol = 1.5f * std::max(len(stepOf(i, 1, 0)), len(stepOf(i, 0, 1))) + 1e-4f;
                for (int v = -1; v <= 1; ++v) for (int u = -1; u <= 1; ++u) { const int X = x / 2 + u, Y = y / 2 + v; if (X < 0 || Y < 0 || X >= w2 || Y >= h2) continue; const Place& q = at[Y * w2 + X]; if (q.px < 0 || !same(i, q.px, 2 * q.tol, .9f)) continue; o.x = std::min(o.x, q.w[0]), o.y = std::min(o.y, q.w[1]), o.tol = std::max(o.tol, q.tol), some = true; }
                if (some) o.x = std::min(o.x, 12.f), o.y = std::min(o.y, 12.f); else o.x = o.y = 2;
                amid(k, 1, 0, o.x, [&](int j, float f) { t.a += own[j].asked * f, t.q += own[j].seen * f; });
                rowOf[k] = t;
            } else {
                amid(k, 0, 1, o.y, [&](int j, float f) { t.a += rowOf[j].a * f, t.q += rowOf[j].q * f; });
                read[i] = own[k].m * ::over(t.q, t.a);
            }
        }
    });
    memcpy(matte_, read.data(), sizeof(V) * read.size());
    if (stats) { double n = 0; for (int i = 0; i < W * H; ++i) n += s[i].id >= 0; n = std::max(n, 1.); stats[0] = cast / n, stats[3] = listed / n, stats[4] = castOwn / n, stats[5] = n, stats[6] = sums / n; }
}

// ---- A rival: some balls that follow the shape, each with its true shadow.
extern "C" void balls(World* w, const Spot* s, int W, int H, int count, int n, float* matte_) {
    const Body& b = w->body;
    std::vector<size_t> at{1};
    while (int(at.size()) < count) {
        int best = -1;
        float most = 0;
        for (size_t k = 0; k < at.size(); ++k) { const Node& q = b.node[at[k]]; const float v = at[k] < (size_t(1) << b.deep) ? q.w * q.size * q.size : 0; if (v > most) most = v, best = int(k); }
        if (best < 0) break;
        const size_t i = at[best];
        at[best] = 2 * i, at.push_back(2 * i + 1);
    }
    rows(H, [&](int y) {
        for (int x = 0; x < W; ++x) {
            const int i = y * W + x;
            V m;
            if (s[i].id >= 0) for (size_t k : at) {
                const Node& q = b.node[k];
                if (q.w <= 0) continue;
                const float r = std::min(q.size * .8f, std::sqrt(q.area / (4 * PI)) + .3f * q.size);
                const V d = q.mid - s[i].at;
                const float dist = len(d);
                V tx, ty;
                basis(d * (1 / dist), tx, ty);
                float open = 0, sum = 0;
                for (int j = 0; j < n; ++j) {
                    const float a = 2 * PI * std::fmod(j * .618034f, 1.f), c = std::sqrt((j + .5f) / n) * r;
                    const V to = d + tx * (std::cos(a) * c) + ty * (std::sin(a) * c), l = unit(to);
                    const float nl = dot(l, s[i].n);
                    if (nl <= 0) { continue; }
                    sum += nl;
                    if (!blocked(w->rtc, s[i].at + s[i].g * 1e-4f, bent(l, s[i].g), 1e-4f, std::max(len(to) * .999f, 2e-4f))) open += nl;
                }
                const float d2 = std::max(dist * dist, r * r);
                m += q.light * (open / n / (4 * d2) / PI);  // power pi * light over 4 pi d2, over pi
            }
            ((V*)matte_)[i] = m;
        }
    });
}
