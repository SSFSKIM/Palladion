// w3d_gen — writes the W-3d workload display list (W3D1), reloads and validates it, prints a summary.
// Usage: w3d_gen --font <ttf> --out <path>
#include "scene_text.h"
#include "slug_build.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;

struct V3 { double x, y, z; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 normalize(V3 a) { return a * (1.0 / std::sqrt(dot(a, a))); }

// Column-major 4x4 acting on column vectors: m[c*4 + r].
struct M4 {
    double m[16];
    static M4 identity() { M4 r{}; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1; return r; }
    double& at(int r, int c) { return m[c * 4 + r]; }
    double at(int r, int c) const { return m[c * 4 + r]; }
};
M4 operator*(const M4& a, const M4& b) {
    M4 r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            double s = 0;
            for (int k = 0; k < 4; ++k) s += a.at(i, k) * b.at(k, j);
            r.at(i, j) = s;
        }
    return r;
}
M4 translate(V3 t) { M4 r = M4::identity(); r.at(0, 3) = t.x; r.at(1, 3) = t.y; r.at(2, 3) = t.z; return r; }
M4 rotate(V3 axis, double angle) {  // Rodrigues, right-handed
    V3 a = normalize(axis);
    double c = std::cos(angle), s = std::sin(angle), t = 1 - c;
    M4 r = M4::identity();
    r.at(0, 0) = t * a.x * a.x + c;       r.at(0, 1) = t * a.x * a.y - s * a.z; r.at(0, 2) = t * a.x * a.z + s * a.y;
    r.at(1, 0) = t * a.x * a.y + s * a.z; r.at(1, 1) = t * a.y * a.y + c;       r.at(1, 2) = t * a.y * a.z - s * a.x;
    r.at(2, 0) = t * a.x * a.z - s * a.y; r.at(2, 1) = t * a.y * a.z + s * a.x; r.at(2, 2) = t * a.z * a.z + c;
    return r;
}
M4 lookAt(V3 eye, V3 target, V3 up) {  // right-handed: camera looks along -Z in view space
    V3 f = normalize(target - eye), s = normalize(cross(f, up)), u = cross(s, f);
    M4 r = M4::identity();
    r.at(0, 0) = s.x;  r.at(0, 1) = s.y;  r.at(0, 2) = s.z;  r.at(0, 3) = -dot(s, eye);
    r.at(1, 0) = u.x;  r.at(1, 1) = u.y;  r.at(1, 2) = u.z;  r.at(1, 3) = -dot(u, eye);
    r.at(2, 0) = -f.x; r.at(2, 1) = -f.y; r.at(2, 2) = -f.z; r.at(2, 3) = dot(f, eye);
    return r;
}
M4 perspectiveReversedInfinite(double fovY, double aspect, double zNear) {
    double f = 1.0 / std::tan(fovY / 2);
    M4 r{};
    r.at(0, 0) = f / aspect;
    r.at(1, 1) = f;
    r.at(2, 3) = zNear;
    r.at(3, 2) = -1;
    return r;
}
void store(float* dst, const M4& m) { for (int i = 0; i < 16; ++i) dst[i] = float(m.m[i]); }

// ---- scene parameters ----
constexpr uint32_t kFps = 60, kFrames = 120, kSteps = 8;
constexpr float kShutter = 0.5f;
const V3 kTarget{0, 0, 1.2};
constexpr double kCapHeight = 0.16;  // m

V3 cameraEye(double t) {
    double az = 35.0 * kPi / 180.0 + 2 * kPi * 0.25 * t;
    return {7.5 * std::cos(az), 7.5 * std::sin(az), 3.2};
}
double cameraAzimuth(double t) { return 35.0 * kPi / 180.0 + 2 * kPi * 0.25 * t; }
V3 emissiveSphereCentre(double t) {
    return {2.6 * std::cos(2 * kPi * 0.5 * t), 2.6 * std::sin(2 * kPi * 0.5 * t), 0.9 + 0.3 * std::sin(2 * kPi * 1.0 * t)};
}

// ---- mesh building ----
struct Builder {
    w3d::DisplayList& d;
    uint32_t addMesh(const std::vector<w3d::Vertex>& v, const std::vector<uint32_t>& idx) {
        w3d::Mesh m{uint32_t(d.indices.size()), uint32_t(idx.size()), int32_t(d.vertices.size()), uint32_t(v.size())};
        d.vertices.insert(d.vertices.end(), v.begin(), v.end());
        d.indices.insert(d.indices.end(), idx.begin(), idx.end());
        d.meshes.push_back(m);
        return uint32_t(d.meshes.size() - 1);
    }
};

w3d::Vertex vtx(V3 p, V3 n, double u, double v, uint32_t aux = 0) {
    w3d::Vertex x{};
    x.pos[0] = float(p.x); x.pos[1] = float(p.y); x.pos[2] = float(p.z);
    V3 nn = normalize(n);
    x.nrm[0] = float(nn.x); x.nrm[1] = float(nn.y); x.nrm[2] = float(nn.z);
    x.uv[0] = float(u); x.uv[1] = float(v);
    x.aux = aux;
    return x;
}

// Parametric grid of nu x nv quads; eval(i, j, u, v, P, N) with u = i/nu, v = j/nv in [0,1].
// Triangles are CCW about N unless `flip`; triangles with two bit-identical positions are dropped (poles, polar centre).
using Eval = std::function<void(int i, int j, double u, double v, V3& p, V3& n)>;
uint32_t gridMesh(Builder& b, int nu, int nv, const Eval& eval, bool flip = false) {
    std::vector<w3d::Vertex> verts;
    verts.reserve(size_t(nu + 1) * size_t(nv + 1));
    for (int j = 0; j <= nv; ++j)
        for (int i = 0; i <= nu; ++i) {
            double u = double(i) / nu, v = double(j) / nv;
            V3 p, n;
            eval(i, j, u, v, p, n);
            verts.push_back(vtx(p, n, u, v));
        }
    auto id = [&](int i, int j) { return uint32_t(j * (nu + 1) + i); };
    auto samePos = [&](uint32_t a, uint32_t c) { return memcmp(verts[a].pos, verts[c].pos, 12) == 0; };
    std::vector<uint32_t> idx;
    idx.reserve(size_t(nu) * size_t(nv) * 6);
    auto tri = [&](uint32_t a, uint32_t c, uint32_t e) {
        if (samePos(a, c) || samePos(c, e) || samePos(a, e)) return;
        if (flip) std::swap(c, e);
        idx.insert(idx.end(), {a, c, e});
    };
    for (int j = 0; j < nv; ++j)
        for (int i = 0; i < nu; ++i) {
            tri(id(i, j), id(i + 1, j), id(i + 1, j + 1));
            tri(id(i, j), id(i + 1, j + 1), id(i, j + 1));
        }
    return b.addMesh(verts, idx);
}

// Periodic angle that is exactly 0 at both ends of the parameter range (bit-identical seams).
double periodic(int i, int n) { return (i == n ? 0.0 : double(i) / n) * 2 * kPi; }

uint32_t sphereMesh(Builder& b, V3 c, double r, int nu, int nv) {
    return gridMesh(b, nu, nv, [=](int i, int j, double, double v, V3& p, V3& n) {
        double a = periodic(i, nu);
        double lat = -kPi / 2 + kPi * v;
        double cl = (j == 0 || j == nv) ? 0.0 : std::cos(lat), sl = j == 0 ? -1.0 : j == nv ? 1.0 : std::sin(lat);
        n = {cl * std::cos(a), cl * std::sin(a), sl};
        p = c + n * r;
    });
}

uint32_t heightField(Builder& b, double x0, double x1, double y0, double y1, int nu, int nv, std::function<double(double, double)> h,
                     std::function<V3(double, double)> grad) {
    return gridMesh(b, nu, nv, [=](int, int, double u, double v, V3& p, V3& n) {
        double x = x0 + (x1 - x0) * u, y = y0 + (y1 - y0) * v;
        p = {x, y, h(x, y)};
        V3 g = grad(x, y);  // (dh/dx, dh/dy)
        n = {-g.x, -g.y, 1};
    });
}

uint32_t boxMesh(Builder& b, V3 lo, V3 hi) {
    std::vector<w3d::Vertex> v;
    std::vector<uint32_t> idx;
    auto face = [&](V3 o, V3 du, V3 dv, V3 n) {  // CCW about n: o, o+du, o+du+dv, o+dv
        uint32_t base = uint32_t(v.size());
        v.push_back(vtx(o, n, 0, 0));
        v.push_back(vtx(o + du, n, 1, 0));
        v.push_back(vtx(o + du + dv, n, 1, 1));
        v.push_back(vtx(o + dv, n, 0, 1));
        idx.insert(idx.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    };
    V3 s = hi - lo;
    face(lo, {0, s.y, 0}, {s.x, 0, 0}, {0, 0, -1});                    // bottom
    face({lo.x, lo.y, hi.z}, {s.x, 0, 0}, {0, s.y, 0}, {0, 0, 1});     // top
    face(lo, {s.x, 0, 0}, {0, 0, s.z}, {0, -1, 0});                    // -y
    face({lo.x, hi.y, lo.z}, {0, 0, s.z}, {s.x, 0, 0}, {0, 1, 0});     // +y
    face(lo, {0, 0, s.z}, {0, s.y, 0}, {-1, 0, 0});                    // -x
    face({hi.x, lo.y, lo.z}, {0, s.y, 0}, {0, 0, s.z}, {1, 0, 0});     // +x
    return b.addMesh(v, idx);
}

// Text card: glyph quads in the local XZ plane, readable from -Y (normal (0,-1,0)), horizontally centred
// on the local origin, baseline at z = 0, scaled so the font's cap height is `capHeight` metres.
uint32_t textMesh(Builder& b, slug::SlugFont& font, const std::string& s, double capHeight) {
    slug::TextLayout lay = slug::layoutText(font, s);
    double scale = capHeight / font.capHeight(), off = -lay.advance / 2;
    std::vector<w3d::Vertex> v;
    std::vector<uint32_t> idx;
    for (const auto& q : lay.quads) {
        uint32_t base = uint32_t(v.size());
        for (int k = 0; k < 4; ++k) {
            w3d::Vertex x{};
            x.pos[0] = float((q.pos[k][0] + off) * scale);
            x.pos[1] = 0;
            x.pos[2] = float(q.pos[k][1] * scale);
            x.nrm[1] = -1;
            x.uv[0] = q.em[k][0];
            x.uv[1] = q.em[k][1];
            x.aux = q.glyph | (uint32_t(&q - lay.quads.data()) << 16);   // record index | glyph position in the run
            v.push_back(x);
        }
        idx.insert(idx.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    return b.addMesh(v, idx);
}

w3d::Draw draw(uint32_t mesh, uint32_t kind, uint32_t flags, std::array<float, 4> base, std::array<float, 3> emis, float rough) {
    w3d::Draw d{};
    d.mesh = mesh; d.kind = kind; d.flags = flags;
    memcpy(d.baseColor, base.data(), 16);
    memcpy(d.emissive, emis.data(), 12);
    d.roughness = rough;
    return d;
}

enum class Motion { Static, EmissiveSphere, Torus, Saddle, Mobius, Billboard, BillboardSphere };
struct DrawMotion { Motion m; V3 anchor; };

int fail(const char* what) { fprintf(stderr, "VALIDATION FAILED: %s\n", what); return 1; }

}  // namespace

int main(int argc, char** argv) {
    std::string fontPath, outPath;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--font") && i + 1 < argc) fontPath = argv[++i];
        else if (!strcmp(argv[i], "--out") && i + 1 < argc) outPath = argv[++i];
        else { fprintf(stderr, "usage: w3d_gen --font <ttf> --out <path>\n"); return 2; }
    }
    if (fontPath.empty() || outPath.empty()) { fprintf(stderr, "usage: w3d_gen --font <ttf> --out <path>\n"); return 2; }
    slug::SlugFont font;
    std::string err;
    if (!font.load(fontPath, &err)) { fprintf(stderr, "%s\n", err.c_str()); return 2; }

    w3d::DisplayList d;
    Builder b{d};
    std::vector<DrawMotion> motion;
    auto add = [&](const w3d::Draw& dr, Motion m, V3 anchor = {0, 0, 0}) {
        d.draws.push_back(dr);
        d.draws.back().entityId = uint32_t(d.draws.size());  // draw index + 1
        motion.push_back({m, anchor});
    };
    using std::sin, std::cos;

    // ---- opaque ----
    uint32_t ground = gridMesh(b, 32, 32, [](int, int, double u, double v, V3& p, V3& n) {
        p = {-6 + 12 * u, -6 + 12 * v, 0};
        n = {0, 0, 1};
    });
    add(draw(ground, w3d::kLitSurface, 0, {0.18f, 0.18f, 0.18f, 1}, {0, 0, 0}, 0.9f), Motion::Static);
    add(draw(boxMesh(b, {0, -0.02, 0}, {3, 0.02, 0.04}), w3d::kLitSurface, 0, {0.8f, 0.1f, 0.1f, 1}, {0, 0, 0}, 0.5f), Motion::Static);
    add(draw(boxMesh(b, {-0.02, 0, 0}, {0.02, 3, 0.04}), w3d::kLitSurface, 0, {0.1f, 0.6f, 0.1f, 1}, {0, 0, 0}, 0.5f), Motion::Static);
    add(draw(boxMesh(b, {-0.02, -0.02, 0}, {0.02, 0.02, 3}), w3d::kLitSurface, 0, {0.1f, 0.2f, 0.9f, 1}, {0, 0, 0}, 0.5f), Motion::Static);
    add(draw(sphereMesh(b, {0, 0, 0}, 0.3, 96, 48), w3d::kLitSurface, 0, {0.9f, 0.4f, 0.1f, 1}, {6, 2.4f, 0.4f}, 0.5f),
        Motion::EmissiveSphere);

    // ---- translucent lit surfaces ----
    const uint32_t T = w3d::kTranslucent;
    uint32_t sheet = heightField(
        b, -3, 3, -3, 3, 512, 512, [](double x, double y) { return 1.2 + 0.35 * sin(1.5 * x) * cos(1.5 * y); },
        [](double x, double y) { return V3{0.525 * cos(1.5 * x) * cos(1.5 * y), -0.525 * sin(1.5 * x) * sin(1.5 * y), 0}; });
    add(draw(sheet, w3d::kLitSurface, T, {0.15f, 0.35f, 0.9f, 0.45f}, {0, 0, 0}, 0.35f), Motion::Static);

    uint32_t torus = gridMesh(b, 384, 192, [](int i, int j, double, double, V3& p, V3& n) {
        double a = periodic(i, 384), c = periodic(j, 192);
        n = {cos(c) * cos(a), cos(c) * sin(a), sin(c)};
        double rr = 1.4 + 0.45 * cos(c);
        p = {rr * cos(a), rr * sin(a), 0.45 * sin(c)};
    });
    add(draw(torus, w3d::kLitSurface, T, {0.1f, 0.7f, 0.6f, 0.5f}, {0, 0, 0}, 0.35f), Motion::Torus);

    uint32_t saddle = heightField(
        b, -1.6, 1.6, -1.6, 1.6, 256, 256, [](double x, double y) { return 1.6 + 0.25 * (x * x - y * y); },
        [](double x, double y) { return V3{0.5 * x, -0.5 * y, 0}; });
    add(draw(saddle, w3d::kLitSurface, T, {0.85f, 0.2f, 0.7f, 0.4f}, {0, 0, 0}, 0.35f), Motion::Saddle);

    add(draw(sphereMesh(b, {-1.8, 1.2, 1.4}, 0.9, 256, 128), w3d::kLitSurface, T, {0.95f, 0.8f, 0.2f, 0.35f}, {0, 0, 0}, 0.35f),
        Motion::Static);

    // Möbius band about the local origin: P(s,w) = ((R + w cos(s/2)) cos s, (R + w cos(s/2)) sin s, w sin(s/2)).
    uint32_t mobius = gridMesh(b, 512, 48, [](int i, int, double u, double v, V3& p, V3& n) {
        const double R = 1.0;
        double s = 2 * kPi * u, w = -0.35 + 0.7 * v;
        double ch = cos(s / 2), sh = sin(s / 2);
        V3 ds{-(R + w * ch) * sin(s) - 0.5 * w * sh * cos(s), (R + w * ch) * cos(s) - 0.5 * w * sh * sin(s), 0.5 * w * ch};
        V3 dw{ch * cos(s), ch * sin(s), sh};
        n = cross(ds, dw);
        if (i == 512) p = {R - w, 0, 0};  // P(2pi, w) == P(0, -w): bit-identical seam
        else p = {(R + w * ch) * cos(s), (R + w * ch) * sin(s), w * sh};
    });
    add(draw(mobius, w3d::kLitSurface, T, {0.2f, 0.8f, 0.25f, 0.55f}, {0, 0, 0}, 0.35f), Motion::Mobius, {1.9, -1.3, 1.6});

    uint32_t parab = gridMesh(
        b, 256, 128,
        [](int i, int, double, double v, V3& p, V3& n) {
            double a = periodic(i, 256), r = 2.2 * v;
            p = {r * cos(a), r * sin(a), 0.3 + 0.2 * r * r};
            n = {-0.4 * r * cos(a), -0.4 * r * sin(a), 1};
        },
        true);  // d/d(angle) x d/dr points down; flip so CCW is about the upward normal
    add(draw(parab, w3d::kLitSurface, T, {0.95f, 0.5f, 0.15f, 0.3f}, {0, 0, 0}, 0.35f), Motion::Static);

    uint32_t pane = gridMesh(b, 4, 4, [](int, int, double u, double v, V3& p, V3& n) {
        p = {2.6, 1.0 + 1.2 * u, 0.8 + 1.2 * v};
        n = {1, 0, 0};
    });
    add(draw(pane, w3d::kLitSurface, T, {0.9f, 0.1f, 0.1f, 0.5f}, {0, 0, 0}, 0.35f), Motion::Static);
    add(draw(pane, w3d::kLitSurface, T, {0.1f, 0.1f, 0.9f, 0.5f}, {0, 0, 0}, 0.35f), Motion::Static);

    // ---- text ----
    const uint32_t TU = w3d::kTranslucent | w3d::kUnlit;
    const V3 labelAnchors[8] = {{-2.6, -2.6, 2.0}, {0, 0, 2.3}, {0, 0, 2.75}, {1.9, -1.3, 2.15},
                                {0, 2.4, 1.7},     {3.2, 0, 0.06}, {0, 3.2, 0.06}, {0, 0, 3.1}};
    for (int i = 0; i < 8; ++i)
        add(draw(textMesh(b, font, std::string(scene::kLabels[size_t(i)]), kCapHeight), w3d::kSlugText, TU, {1, 1, 1, 1},
                 {1.5f, 1.5f, 1.5f}, 1.0f),
            Motion::Billboard, labelAnchors[i]);
    add(draw(textMesh(b, font, std::string(scene::kLabels[8]), kCapHeight), w3d::kSlugText, TU | w3d::kDisplayReferred,
             {1, 0.9f, 0.2f, 1}, {0, 0, 0}, 1.0f),
        Motion::BillboardSphere, {0, 0, 0.45});

    // ---- overlay template: panel, title glyphs, progress bar (x1 filled per step) ----
    const uint32_t drawCount = uint32_t(d.draws.size());
    std::vector<w3d::Overlay> overlay;
    auto rect = [&](float x0, float y0, float x1, float y1, std::array<float, 4> c) {
        w3d::Overlay o{};
        o.x0 = x0; o.y0 = y0; o.x1 = x1; o.y1 = y1;
        memcpy(o.color, c.data(), 16);
        o.glyph = 0xFFFFFFFFu;
        overlay.push_back(o);
    };
    rect(40, 40, 760, 128, {0.02f, 0.02f, 0.03f, 0.6f});
    {
        const float ppem = 44, penX = 60, baseY = 100;
        slug::TextLayout lay = slug::layoutText(font, std::string(scene::kTitle));
        for (const auto& q : lay.quads) {
            w3d::Overlay o{};
            o.x0 = penX + q.pos[0][0] * ppem;  // bottom-left corner
            o.y1 = baseY - q.pos[0][1] * ppem;
            o.x1 = penX + q.pos[2][0] * ppem;  // top-right corner
            o.y0 = baseY - q.pos[2][1] * ppem;
            o.color[0] = o.color[1] = o.color[2] = o.color[3] = 1;
            o.uv0[0] = q.em[0][0]; o.uv0[1] = q.em[0][1];
            o.uv1[0] = q.em[2][0]; o.uv1[1] = q.em[2][1];
            o.glyph = q.glyph;
            overlay.push_back(o);
        }
    }
    rect(40, 1040, 40, 1048, {1, 0.8f, 0.1f, 1});
    for (size_t i = 0; i < overlay.size(); ++i) overlay[i].entityId = drawCount + 1 + uint32_t(i);

    // ---- header + frames ----
    d.header.fps = kFps;
    d.header.frameCount = kFrames;
    d.header.stepsPerFrame = kSteps;
    d.header.drawCount = drawCount;
    d.header.overlayCount = uint32_t(overlay.size());
    d.header.shutterFraction = kShutter;
    d.glyphs = font.glyphs;
    d.curveTexels = font.curveTexels;
    d.bandTexels = font.bandTexels;
    d.curveInfo = {slug::kTexWidth, font.curveHeight()};
    d.bandInfo = {slug::kTexWidth, font.bandHeight()};

    const M4 proj = perspectiveReversedInfinite(40.0 * kPi / 180.0, 16.0 / 9.0, 0.1);
    const V3 light = normalize({0.4, -0.3, 0.85});
    d.frames.resize(size_t(kFrames) * kSteps * d.stepStride());
    for (uint32_t f = 0; f < kFrames; ++f)
        for (uint32_t k = 0; k < kSteps; ++k) {
            double t = (double(f) + double(kShutter) * (double(k) + 0.5) / kSteps) / kFps;
            uint8_t* p = const_cast<uint8_t*>(d.stepPtr(f, k));
            w3d::StepHeader sh{};
            V3 eye = cameraEye(t);
            store(sh.viewProj, proj * lookAt(eye, kTarget, {0, 0, 1}));
            sh.cameraPos[0] = float(eye.x); sh.cameraPos[1] = float(eye.y); sh.cameraPos[2] = float(eye.z);
            sh.timeSeconds = float(t);
            sh.lightDir[0] = float(light.x); sh.lightDir[1] = float(light.y); sh.lightDir[2] = float(light.z);
            sh.exposure = 1.0f;
            memcpy(p, &sh, sizeof sh);
            float* models = reinterpret_cast<float*>(p + sizeof sh);
            const M4 billboard = rotate({0, 0, 1}, cameraAzimuth(t) + kPi / 2);  // local -Y -> camera azimuth
            for (uint32_t i = 0; i < drawCount; ++i) {
                M4 m = M4::identity();
                const DrawMotion& dm = motion[i];
                switch (dm.m) {
                    case Motion::Static: break;
                    case Motion::EmissiveSphere: m = translate(emissiveSphereCentre(t)); break;
                    case Motion::Torus: m = translate({0, 0, 1.3}) * rotate({0.3, 0.2, 1}, 2 * kPi * 1.5 * t); break;
                    case Motion::Saddle: m = rotate({0, 0, 1}, 2 * kPi * 0.1 * t); break;
                    case Motion::Mobius: m = translate(dm.anchor) * rotate({0, 0, 1}, 2 * kPi * 0.3 * t); break;
                    case Motion::Billboard: m = translate(dm.anchor) * billboard; break;
                    case Motion::BillboardSphere: m = translate(emissiveSphereCentre(t) + dm.anchor) * billboard; break;
                }
                store(models + size_t(i) * 16, m);
            }
            std::vector<w3d::Overlay> ov = overlay;
            ov.back().x1 = float(40.0 + 1840.0 * (double(f) + (double(k) + 0.5) / kSteps) / kFrames);
            memcpy(p + sizeof sh + size_t(drawCount) * 64, ov.data(), ov.size() * sizeof(w3d::Overlay));
        }

    if (!w3d::save(d, outPath)) { fprintf(stderr, "cannot write %s\n", outPath.c_str()); return 1; }

    // ---- reload + validate ----
    w3d::DisplayList r;
    if (!w3d::load(r, outPath, &err)) { fprintf(stderr, "reload failed: %s\n", err.c_str()); return 1; }
    const w3d::Header& h = r.header;
    if (h.fps != kFps || h.frameCount != kFrames || h.stepsPerFrame != kSteps || h.shutterFraction != kShutter ||
        h.drawCount != drawCount || h.overlayCount != overlay.size())
        return fail("header fields");
    if (r.vertices.size() != d.vertices.size() || r.indices.size() != d.indices.size() || r.meshes.size() != d.meshes.size() ||
        r.glyphs.size() != d.glyphs.size() || r.curveTexels != d.curveTexels || r.bandTexels != d.bandTexels || r.frames != d.frames)
        return fail("round trip mismatch");
    if (r.curveTexels.size() != size_t(r.curveInfo.width) * r.curveInfo.height * 4 ||
        r.bandTexels.size() != size_t(r.bandInfo.width) * r.bandInfo.height * 2 || r.curveInfo.width != 4096 || r.bandInfo.width != 4096)
        return fail("texture sizes");
    for (const auto& m : r.meshes) {
        if (size_t(m.firstIndex) + m.indexCount > r.indices.size() || m.indexCount % 3) return fail("mesh index range");
        if (m.baseVertex < 0 || size_t(m.baseVertex) + m.vertexCount > r.vertices.size()) return fail("mesh vertex range");
        for (uint32_t i = 0; i < m.indexCount; ++i)
            if (r.indices[m.firstIndex + i] >= m.vertexCount) return fail("index out of range");
    }
    for (const auto& v : r.vertices) {
        double l = std::sqrt(double(v.nrm[0]) * v.nrm[0] + double(v.nrm[1]) * v.nrm[1] + double(v.nrm[2]) * v.nrm[2]);
        if (std::fabs(l - 1.0) > 1e-5) return fail("non-unit normal");
    }
    std::set<uint32_t> usedGlyphs;
    for (uint32_t i = 0; i < h.drawCount; ++i) {
        const w3d::Draw& dr = r.draws[i];
        if (dr.mesh >= r.meshes.size() || dr.entityId != i + 1) return fail("draw record");
        const w3d::Mesh& m = r.meshes[dr.mesh];
        for (uint32_t k = 0; k < m.vertexCount; ++k) {
            uint32_t aux = r.vertices[size_t(m.baseVertex) + k].aux;
            if (dr.kind == w3d::kSlugText) { if ((aux & 0xFFFFu) >= r.glyphs.size()) return fail("text glyph index"); usedGlyphs.insert(aux & 0xFFFFu); }
            else if (aux != 0) return fail("lit surface aux != 0");
        }
    }
    for (uint32_t f = 0; f < h.frameCount; ++f)
        for (uint32_t k = 0; k < h.stepsPerFrame; ++k) {
            const w3d::Overlay* ov = r.overlays(f, k);
            for (uint32_t i = 0; i < h.overlayCount; ++i) {
                if (ov[i].glyph != 0xFFFFFFFFu) { if (ov[i].glyph >= r.glyphs.size()) return fail("overlay glyph index"); usedGlyphs.insert(ov[i].glyph); }
                if (ov[i].entityId != h.drawCount + 1 + i) return fail("overlay entity id");
            }
            const float* m = r.models(f, k);
            for (size_t i = 0; i < size_t(h.drawCount) * 16; ++i) if (!std::isfinite(m[i])) return fail("non-finite model matrix");
        }
    // Glyph records: headers inside one row of the band texture, every list entry addresses a curve whose two
    // texels lie inside one row of the curve texture, lists do not straddle a row end.
    for (const auto& g : r.glyphs) {
        uint32_t nh = g.bandMaxY + 1, nvb = g.bandMaxX + 1;
        if (g.bandMaxY > 255 || g.bandLocX + nh + nvb > 4096 || g.bandLocY >= r.bandInfo.height) return fail("glyph band headers");
        for (uint32_t j = 0; j < nh + nvb; ++j) {
            const uint16_t* hd = &r.bandTexels[(size_t(g.bandLocY) * 4096 + g.bandLocX + j) * 2];
            uint32_t lx = g.bandLocX + hd[1], ly = g.bandLocY + (lx >> 12);
            lx &= 4095;
            if (hd[0] && (lx + hd[0] > 4096 || ly >= r.bandInfo.height)) return fail("band list range");
            for (uint32_t c = 0; c < hd[0]; ++c) {
                const uint16_t* e = &r.bandTexels[(size_t(ly) * 4096 + lx + c) * 2];
                if (e[0] + 1u >= 4096u || e[1] >= r.curveInfo.height) return fail("curve location");
            }
        }
    }

    // ---- summary ----
    uint64_t triOpaque = 0, triTrans = 0;
    for (const auto& dr : r.draws) (dr.flags & w3d::kTranslucent ? triTrans : triOpaque) += r.meshes[dr.mesh].indexCount / 3;
    FILE* fs = fopen(outPath.c_str(), "rb");
    fseek(fs, 0, SEEK_END);
    long fileSize = ftell(fs);
    fclose(fs);
    printf("W3D1 %s: %u fps, %u frames x %u steps, shutter %.2f, %u draws, %u overlays/step\n", outPath.c_str(), h.fps, h.frameCount,
           h.stepsPerFrame, h.shutterFraction, h.drawCount, h.overlayCount);
    printf("vertices %zu, indices %zu, meshes %zu\n", r.vertices.size(), r.indices.size(), r.meshes.size());
    printf("triangles: opaque %llu, translucent %llu (of which text %llu), total %llu\n", (unsigned long long)triOpaque,
           (unsigned long long)triTrans,
           (unsigned long long)[&] { uint64_t n = 0; for (auto& dr : r.draws) if (dr.kind == w3d::kSlugText) n += r.meshes[dr.mesh].indexCount / 3; return n; }(),
           (unsigned long long)(triOpaque + triTrans));
    const char* names[] = {"ground", "axis X", "axis Y", "axis Z", "emissive sphere", "sheet", "torus", "saddle", "sphere",
                           "Moebius band", "paraboloid", "pane A", "pane B"};
    printf("%4s %-6s %-14s %6s %5s %10s  %s\n", "draw", "kind", "flags", "entity", "mesh", "triangles", "what");
    for (uint32_t i = 0; i < h.drawCount; ++i) {
        const w3d::Draw& dr = r.draws[i];
        std::string fl = dr.flags ? "" : "opaque";
        if (dr.flags & w3d::kTranslucent) fl += "T";
        if (dr.flags & w3d::kUnlit) fl += fl.empty() ? "U" : "|U";
        if (dr.flags & w3d::kDisplayReferred) fl += "|DR";
        std::string what = i < 13 ? names[i] : "\"" + std::string(scene::kLabels[i - 13]) + "\"";
        printf("%4u %-6s %-14s %6u %5u %10u  %s\n", i, dr.kind == w3d::kSlugText ? "slug" : "lit", fl.c_str(), dr.entityId, dr.mesh,
               r.meshes[dr.mesh].indexCount / 3, what.c_str());
    }
    printf("glyph records %zu (%zu referenced), curve texture 4096x%u, band texture 4096x%u\n", r.glyphs.size(), usedGlyphs.size(),
           r.curveInfo.height, r.bandInfo.height);
    printf("step stride %zu bytes, frame payload %zu bytes\n", r.stepStride(), r.frames.size());
    printf("file size %ld bytes\n", fileSize);
    printf("validation OK\n");
    return 0;
}
