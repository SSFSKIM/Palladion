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
    float bend = 1;  // sqrt(d nn d) counts too much where normals differ: 1 for a plane, .9 for a rod, .866 for a ball, and between by the squares' own square
};
struct Tri { V a, b, c, n, e; float area; };
static const int kSelf = 8;  // directions a side, for what a block's own body lets out

struct Body {
    std::vector<Tri> tri;
    std::vector<Node> node;       // a heap: node 1 is all, 2i and 2i+1 its halves; level `deep` are single triangles
    std::vector<double> cdf;
    int deep = 0, blockLevel = 0;
    size_t count = 0;             // triangles, before padding to a power of two
    std::vector<float> self;      // by node down to blockLevel: kSelf^2 parts let out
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
extern "C" void world_free(World* w) { rtcReleaseScene(w->rtc); if (w->body.rtc) rtcReleaseScene(w->body.rtc); delete w; }

static uint32_t spread10(uint32_t x) { x &= 1023; x = (x | x << 16) & 0x30000ff; x = (x | x << 8) & 0x300f00f; x = (x | x << 4) & 0x30c30c3; return (x | x << 2) & 0x9249249; }
static Node join(const Node& a, const Node& b) {
    Node o;
    o.light = a.light + b.light, o.w = a.w + b.w, o.area = a.area + b.area;
    if (o.w <= 0) { o.mid = a.mid; return o; }
    const float p = a.w / o.w, q = b.w / o.w;
    o.mid = a.mid * p + b.mid * q, o.n = a.n * p + b.n * q, o.nn = a.nn * p + b.nn * q;
    o.bend = .8f + .2f * (o.nn.xx * o.nn.xx + o.nn.yy * o.nn.yy + o.nn.zz * o.nn.zz + 2 * (o.nn.xy * o.nn.xy + o.nn.xz * o.nn.xz + o.nn.yz * o.nn.yz));
    const V d = b.mid - a.mid;
    o.cov = a.cov * p + b.cov * q + outer(d, p * q);
    o.size = std::sqrt(std::max(o.cov.xx + o.cov.yy + o.cov.zz, 0.f));
    o.bound = std::max(a.w > 0 ? a.bound + len(a.mid - o.mid) : 0.f, b.w > 0 ? b.bound + len(b.mid - o.mid) : 0.f);
    return o;
}
static Node leaf(const Tri& t) {
    Node o;
    o.area = t.area, o.light = t.e * t.area, o.w = grey(o.light);
    o.mid = (t.a + t.b + t.c) * (1 / 3.f);
    const V a = t.a - o.mid, b = t.b - o.mid, c = t.c - o.mid;
    o.cov = (outer(a, 1) + outer(b, 1) + outer(c, 1)) * (1 / 12.f);
    o.n = t.n, o.nn = outer(t.n, 1);
    o.size = std::sqrt(o.cov.xx + o.cov.yy + o.cov.zz), o.bound = std::sqrt(std::max({dot(a, a), dot(b, b), dot(c, c)}));
    return o;
}
static V octa(float u, float v) { u = 2 * u - 1, v = 2 * v - 1; V o{u, v, 1 - std::abs(u) - std::abs(v)}; if (o.z < 0) { const float x = (1 - std::abs(o.y)) * (o.x < 0 ? -1 : 1), y = (1 - std::abs(o.x)) * (o.y < 0 ? -1 : 1); o.x = x, o.y = y; } return unit(o); }
static void octaOf(V d, float& u, float& v) { const float s = 1 / (std::abs(d.x) + std::abs(d.y) + std::abs(d.z)); float x = d.x * s, y = d.y * s; if (d.z < 0) { const float a = (1 - std::abs(y)) * (x < 0 ? -1 : 1), b = (1 - std::abs(x)) * (y < 0 ? -1 : 1); x = a, y = b; } u = x * .5f + .5f, v = y * .5f + .5f; }

// corners: 9 a triangle; light: 3 a triangle. order 0: as given (an engine's blocks by index); 1: along a curve through space.
// rays: of each block, to see what of it its own body hides, over kSelf^2 directions; 0 for none.
extern "C" void body_set(World* w, const float* corners, const float* light, size_t nt, int order, int blockTris, int rays) {
    Body& b = w->body;
    if (b.rtc) rtcReleaseScene(b.rtc);
    b = Body{};
    std::vector<uint32_t> at(nt);
    for (size_t i = 0; i < nt; ++i) at[i] = i;
    const V* c = (const V*)corners;
    if (order == 1) {
        std::vector<uint32_t> key(nt);
        for (size_t i = 0; i < nt; ++i) {  // by a grid that stands still in the world, 2 cm wide over 20 m
            const V m = (c[3 * i] + c[3 * i + 1] + c[3 * i + 2]) * (1 / 3.f);
            auto q = [](float x) { return uint32_t(std::clamp(x / .02f + 512.f, 0.f, 1023.f)); };
            key[i] = spread10(q(m.x)) | spread10(q(m.y)) << 1 | spread10(q(m.z)) << 2;
        }
        std::stable_sort(at.begin(), at.end(), [&](uint32_t x, uint32_t y) { return key[x] < key[y]; });
    }
    for (uint32_t i : at) {
        Tri t{c[3 * i], c[3 * i + 1], c[3 * i + 2], {}, ((const V*)light)[i], 0};
        const V n = cross(t.b - t.a, t.c - t.a);
        t.area = .5f * len(n);
        if (t.area < 1e-12f) continue;
        t.n = unit(n);
        b.tri.push_back(t);
    }
    b.count = b.tri.size();
    std::vector<V> v;
    std::vector<uint32_t> ix;
    for (auto& t : b.tri) v.push_back(t.a), v.push_back(t.b), v.push_back(t.c);
    for (size_t i = 0; i < v.size(); ++i) ix.push_back(i);
    b.rtc = mesh((float*)v.data(), v.size(), ix.data(), b.count, false);
    while ((size_t(1) << b.deep) < std::max<size_t>(b.count, 1)) ++b.deep;
    const size_t n = size_t(1) << b.deep;
    b.node.resize(2 * n);
    for (size_t i = 0; i < b.count; ++i) b.node[n + i] = leaf(b.tri[i]);
    for (size_t i = n - 1; i >= 1; --i) b.node[i] = join(b.node[2 * i], b.node[2 * i + 1]);
    int bl = 0;
    while ((1 << bl) < blockTris) ++bl;
    b.blockLevel = std::max(b.deep - bl, 0);
    b.cdf.resize(b.count);
    for (size_t i = 0; i < b.count; ++i) b.total += b.node[n + i].w, b.cdf[i] = b.total;
    if (rays) {
        const size_t blocks = size_t(1) << b.blockLevel, per = n >> b.blockLevel;
        const int dirs = kSelf * kSelf;
        b.self.assign(2 * blocks * dirs, 1.f);
        std::vector<float> asked(2 * blocks * dirs, 0.f), open(2 * blocks * dirs, 0.f);
        rows(int(blocks), [&](int k) {
            const size_t first = k * per, last = std::min(first + per, b.count);
            if (first >= last) return;
            const Node& no = b.node[blocks + k];
            for (int d = 0; d < dirs; ++d) {
                float a = 0, s = 0;
                for (int r = 0; r < rays; ++r) {
                    const uint32_t h = hash(d * 64 + r);
                    const V to = octa((d % kSelf + ((r * .7549f + .5f) - std::floor(r * .7549f + .5f))) / kSelf, (d / kSelf + ((r * .5698f + .5f) - std::floor(r * .5698f + .5f))) / kSelf);
                    // a triangle by its emission, a fixed one for each direction and ray
                    float u = (h >> 8) * (1.f / 16777216.f);
                    size_t i = blocks + k;
                    while (i < n) { const float p = b.node[2 * i].w / std::max(b.node[i].w, 1e-30f); if (u < p) u /= p, i = 2 * i; else u = (u - p) / std::max(1 - p, 1e-9f), i = 2 * i + 1; }
                    if (i - n >= b.count) continue;
                    const Tri& t = b.tri[i - n];
                    const float c = dot(t.n, to);
                    if (c <= 0) continue;
                    a += c;
                    if (!blocked(b.rtc, (t.a + t.b + t.c) * (1 / 3.f) + t.n * 1e-4f, to, 1e-4f, 1e30f)) s += c;
                }
                asked[(blocks + k) * dirs + d] = a * no.w / rays, open[(blocks + k) * dirs + d] = s * no.w / rays;
            }
        });
        for (size_t i = 2 * blocks - 1; i >= 1; --i)
            for (int d = 0; d < dirs; ++d) {
                const size_t j = i * dirs + d;
                if (i < blocks) asked[j] = asked[2 * i * dirs + d] + asked[(2 * i + 1) * dirs + d], open[j] = open[2 * i * dirs + d] + open[(2 * i + 1) * dirs + d];
                b.self[j] = asked[j] > 0 ? open[j] / asked[j] : 1.f;
            }
    }
}
extern "C" size_t body_info(World* w, double* o) { o[0] = w->body.total, o[1] = w->body.count, o[2] = 1 << w->body.blockLevel; return w->body.count; }

// ---- What the camera sees.
struct Spot { V at, g, n, v; Mat m; int id; };  // id: -1 nothing, -2 the body, else a surface's triangle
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
            s = {}, e = {}, s.id = -1;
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
                const float na = n / 2, nc = shiny ? n / 4 : n / 2, nl = shiny ? n / 4 : 0;
                auto add = [&](V d, const Tri& t, float far) {
                    const float c = -dot(t.n, d), nd = dot(p.n, d);
                    if (c <= 0 || nd <= 0) return;
                    const float byArea = grey(t.e) / b.total * far * far / c;
                    float byLobe = 0;
                    if (nl) { const V h = unit(d + p.v); const float nh = std::max(dot(p.n, h), 0.f), q = nh * nh * (lo.a2 - 1) + 1; byLobe = lo.a2 / (PI * q * q) * nh / std::max(4 * dot(p.v, h), 1e-9f); }
                    const float k = 1 / (na * byArea + nc * nd / PI + nl * byLobe);
                    m += t.e * (nd / PI * k);
                    if (shiny) l += lobe(lo, p, d) * t.e * k;
                };
                for (int j = 0; j < int(na); ++j) {
                    const double u = (j + r.f()) / na * b.total;
                    const size_t k = std::min<size_t>(std::upper_bound(b.cdf.begin(), b.cdf.end(), u) - b.cdf.begin(), b.count - 1);
                    const Tri& t = b.tri[k];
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
                    add(d, b.tri[t], far);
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
    int self = 0;          // use what the body itself hides
    int rays = 4, own = 32;
    int ratio = 1;         // 1: closed form, put right by its rays, times the share; 2: not put right; 0: the rays' light alone, filtered the same (a light tree)
    float reach = .5f;     // the filter's half width, in widths of the edge
    float least = 3;       // pixels: an edge narrower than this gets rays of its own
    int widest = 8;        // pixels
    int still = 1;         // 0: every frame other points
    uint32_t frame = 0;
    int filter = 1;
    int groups = 1;
    int settle = 1;
    float few = 24;
    float even = .1f;      // what the closed form misses is even over this part of the distance to the body
};
struct Piece { uint32_t node; float mix, c; V m, l; };
struct Pieces { Piece p[1024]; int n = 0; V m, l; float c = 0; int looked = 0; Sym ways; V way; float near = 0; };

// The light of a triangle on a white surface, exactly, what is under the horizon cut off (Lambert's sum over its sides).
static float cornersLight(const Tri& t, V at, V n) {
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
static float selfOf(const Body& b, size_t i, V to) {
    float u, v;
    octaOf(to, u, v);
    u = u * kSelf - .5f, v = v * kSelf - .5f;
    const int x = int(std::floor(u)), y = int(std::floor(v));
    const float fx = u - x, fy = v - y;
    auto at = [&](int a, int c) {  // over the map's edge: turned about, as the map folds
        if (a < 0) a = 0, c = kSelf - 1 - c; else if (a >= kSelf) a = kSelf - 1, c = kSelf - 1 - c;
        if (c < 0) c = 0, a = kSelf - 1 - a; else if (c >= kSelf) c = kSelf - 1, a = kSelf - 1 - a;
        return b.self[i * kSelf * kSelf + c * kSelf + a];
    };
    return (at(x, y) * (1 - fx) + at(x + 1, y) * fx) * (1 - fy) + (at(x, y + 1) * (1 - fx) + at(x + 1, y + 1) * fx) * fy;
}
// What a piece brings to a place, as if it were a spread of small faces about its middle: brightness times the solid angle of what faces the place, times the cosine of what stands over the horizon.
static void bring(const Body& b, size_t i, const Spot& s, const Lobe* lo, const Set& set, V& m, V& l, V& to, float& far) {
    const Node& q = b.node[i];
    const V d = q.mid - s.at;
    const float d2 = dot(d, d), dist = std::sqrt(std::max(d2, 1e-12f));
    to = d * (1 / dist), far = dist;
    const float all = q.bend * std::sqrt(std::max(form(q.nn, to), 0.f)), faces = std::max(.5f * (all - dot(q.n, to)), q.bend < .9999f ? .01f * all : 0.f);
    if (faces <= 0) { m = l = {}; return; }
    // The height over the horizon, of a spread of height `sg`: its mean where cut at 0.
    const float h = dot(d, s.n), sg = std::sqrt(std::max(form(q.cov, s.n), 0.f)) + 1e-9f, z = h / sg;
    float up;
    if (z > 3) up = h; else if (z < -3) up = 0; else up = h * .5f * std::erfc(-z * .70710678f) + sg * .39894228f * std::exp(-.5f * z * z);
    float part = faces;
    if (set.self && i < b.self.size() / (kSelf * kSelf)) part *= std::max(selfOf(b, i, to * -1), .02f);
    // A disc of the same area seen face on: exact on its axis, and never more than half of all directions.
    const float solid = part / (d2 + std::max(q.area * faces / PI, q.size * q.size));
    m = q.light * (solid * up / dist / PI);
    if (lo) l = lobe(*lo, s, to, .5f * q.size * q.size / d2) * q.light * solid;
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
    if (a + c > 1) a = 1 - a, c = 1 - c;
    at = t.a + (t.b - t.a) * a + (t.c - t.a) * c;
    return dens / t.area / std::max(q.mix, 1e-6f);  // where a piece is mixed with its halves, each brings its part
}
// Of the 1024 points of a pattern. A pixel's place in a block of 4 x 4, its quarters first, turned from block to block.
static float radical(uint32_t i) { i = (i << 16) | (i >> 16); i = ((i & 0x00ff00ffu) << 8) | ((i & 0xff00ff00u) >> 8); i = ((i & 0x0f0f0f0fu) << 4) | ((i & 0xf0f0f0f0u) >> 4); i = ((i & 0x33333333u) << 2) | ((i & 0xccccccccu) >> 2); i = ((i & 0x55555555u) << 1) | ((i & 0xaaaaaaaau) >> 1); return i * (1.f / 4294967296.f); }
static uint32_t shareOf(int x, int y) { return (x & 1) | (y & 1) << 1 | (x >> 1 & 1) << 2 | (y >> 1 & 1) << 3 | (x >> 2 & 1) << 4 | (y >> 2 & 1) << 5; }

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
    const float cb = -dot(t.n, d), nl = dot(s.n, d);
    if (cb <= 0 || nl <= 0) return;
    const float k = cb / d2 / dens;
    const V m = t.e * (nl / PI * k), l = lo ? lobe(*lo, s, d) * t.e * k : V{};
    const V e = bent(d, s.g);
    ++cast;
    const float hit = meets(w->rtc, o2, e, 1e-4f, far * .9999f);
    const bool stopped = hit < 1e29f;
    if (stopped) ++cast;
    if (blocked(w->body.rtc, o2, e, 0, far * .9998f - 1e-5f)) return;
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
