// W-3d as FrameSnapshots (w3d.h). The geometry and motion are S3's gen/w3d_gen.cpp, ported: the
// shapes, their tessellation and materials, the camera orbit and the movers. The text and its
// placement are this port's: the typesetting library's outlines on in-world cards.
#include "palladion/perf/w3d.h"

#include <flatbuffers/flatbuffers.h>

#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <stdexcept>

#include "palladion/ir/schema.h"
#include "palladion_typeset.h"

namespace palladion::perf::w3d {
namespace S = palladion::schema;

namespace {

constexpr double kPi = 3.14159265358979323846;

struct V3 {
  double x, y, z;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 normalize(V3 a) { return a * (1.0 / std::sqrt(dot(a, a))); }

// Column-major 4x4 on column vectors: m[c * 4 + r].
struct M4 {
  double m[16] = {};
  static M4 identity() {
    M4 r;
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1;
    return r;
  }
  double& at(int r, int c) { return m[c * 4 + r]; }
  double at(int r, int c) const { return m[c * 4 + r]; }
};
M4 operator*(const M4& a, const M4& b) {
  M4 r;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) {
      double s = 0;
      for (int k = 0; k < 4; ++k) s += a.at(i, k) * b.at(k, j);
      r.at(i, j) = s;
    }
  return r;
}
M4 translate(V3 t) {
  M4 r = M4::identity();
  r.at(0, 3) = t.x, r.at(1, 3) = t.y, r.at(2, 3) = t.z;
  return r;
}
M4 rotate(V3 axis, double angle) {  // Rodrigues, right-handed
  const V3 a = normalize(axis);
  const double c = std::cos(angle), s = std::sin(angle), t = 1 - c;
  M4 r = M4::identity();
  r.at(0, 0) = t * a.x * a.x + c, r.at(0, 1) = t * a.x * a.y - s * a.z, r.at(0, 2) = t * a.x * a.z + s * a.y;
  r.at(1, 0) = t * a.x * a.y + s * a.z, r.at(1, 1) = t * a.y * a.y + c, r.at(1, 2) = t * a.y * a.z - s * a.x;
  r.at(2, 0) = t * a.x * a.z - s * a.y, r.at(2, 1) = t * a.y * a.z + s * a.x, r.at(2, 2) = t * a.z * a.z + c;
  return r;
}
M4 look_at(V3 eye, V3 target, V3 up) {  // the camera looks along -Z, +Y up
  const V3 f = normalize(target - eye), s = normalize(cross(f, up)), u = cross(s, f);
  M4 r = M4::identity();
  r.at(0, 0) = s.x, r.at(0, 1) = s.y, r.at(0, 2) = s.z, r.at(0, 3) = -dot(s, eye);
  r.at(1, 0) = u.x, r.at(1, 1) = u.y, r.at(1, 2) = u.z, r.at(1, 3) = -dot(u, eye);
  r.at(2, 0) = -f.x, r.at(2, 1) = -f.y, r.at(2, 2) = -f.z, r.at(2, 3) = dot(f, eye);
  return r;
}
S::Mat4f mat(const M4& m) {
  float f[16];
  for (int i = 0; i < 16; ++i) f[i] = float(m.m[i]);
  return S::Mat4f(flatbuffers::span<const float, 16>(f));
}

template <class T>
std::vector<std::uint8_t> pack(const T& t) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(T::TableType::Pack(fbb, &t));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

// ---- the scene's parameters (S3's) ----
const V3 kTarget{0, 0, 1.2};
constexpr double kCapHeight = 0.16;    // m, a label's capital height
constexpr double kTextCapEm = 0.683;   // Palladion Text's capital height in em (Latin Modern Roman 10)
double azimuth(double t) { return 35.0 * kPi / 180.0 + 2 * kPi * 0.25 * t; }
V3 camera_eye(double t) { return {7.5 * std::cos(azimuth(t)), 7.5 * std::sin(azimuth(t)), 3.2}; }
V3 sphere_centre(double t) {
  return {2.6 * std::cos(2 * kPi * 0.5 * t), 2.6 * std::sin(2 * kPi * 0.5 * t), 0.9 + 0.3 * std::sin(2 * kPi * t)};
}

// ---- meshes ----
struct Mesh {
  std::vector<double> positions, normals;
  std::vector<std::uint32_t> indices;
  void vertex(V3 p, V3 n) {
    const V3 u = normalize(n);
    positions.insert(positions.end(), {p.x, p.y, p.z});
    normals.insert(normals.end(), {u.x, u.y, u.z});
  }
};

// nu x nv quads; eval(i, j, u, v, p, n) at u = i / nu, v = j / nv. Triangles counter-clockwise about
// n unless `flip`; a triangle with two equal positions (a pole, a centre) is dropped.
using Eval = std::function<void(int, int, double, double, V3&, V3&)>;
Mesh grid(int nu, int nv, const Eval& eval, bool flip = false) {
  Mesh m;
  for (int j = 0; j <= nv; ++j)
    for (int i = 0; i <= nu; ++i) {
      V3 p, n;
      eval(i, j, double(i) / nu, double(j) / nv, p, n);
      m.vertex(p, n);
    }
  auto id = [&](int i, int j) { return std::uint32_t(j * (nu + 1) + i); };
  auto same = [&](std::uint32_t a, std::uint32_t b) {
    return float(m.positions[a * 3]) == float(m.positions[b * 3]) && float(m.positions[a * 3 + 1]) == float(m.positions[b * 3 + 1]) &&
           float(m.positions[a * 3 + 2]) == float(m.positions[b * 3 + 2]);
  };
  auto tri = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    if (same(a, b) || same(b, c) || same(a, c)) return;
    if (flip) std::swap(b, c);
    m.indices.insert(m.indices.end(), {a, b, c});
  };
  for (int j = 0; j < nv; ++j)
    for (int i = 0; i < nu; ++i) {
      tri(id(i, j), id(i + 1, j), id(i + 1, j + 1));
      tri(id(i, j), id(i + 1, j + 1), id(i, j + 1));
    }
  return m;
}

// An angle that is exactly 0 at both ends (bit-identical seams).
double periodic(int i, int n) { return (i == n ? 0.0 : double(i) / n) * 2 * kPi; }

Mesh sphere(V3 c, double r, int nu, int nv) {
  return grid(nu, nv, [=](int i, int j, double, double v, V3& p, V3& n) {
    const double a = periodic(i, nu), lat = -kPi / 2 + kPi * v;
    const double cl = (j == 0 || j == nv) ? 0.0 : std::cos(lat), sl = j == 0 ? -1.0 : j == nv ? 1.0 : std::sin(lat);
    n = {cl * std::cos(a), cl * std::sin(a), sl};
    p = c + n * r;
  });
}

Mesh height_field(double x0, double x1, double y0, double y1, int nu, int nv, std::function<double(double, double)> h,
                  std::function<V3(double, double)> grad) {
  return grid(nu, nv, [=](int, int, double u, double v, V3& p, V3& n) {
    const double x = x0 + (x1 - x0) * u, y = y0 + (y1 - y0) * v;
    p = {x, y, h(x, y)};
    const V3 g = grad(x, y);
    n = {-g.x, -g.y, 1};
  });
}

Mesh box(V3 lo, V3 hi) {
  Mesh m;
  auto face = [&](V3 o, V3 du, V3 dv, V3 n) {
    const std::uint32_t b = std::uint32_t(m.positions.size() / 3);
    m.vertex(o, n), m.vertex(o + du, n), m.vertex(o + du + dv, n), m.vertex(o + dv, n);
    m.indices.insert(m.indices.end(), {b, b + 1, b + 2, b, b + 2, b + 3});
  };
  const V3 s = hi - lo;
  face(lo, {0, s.y, 0}, {s.x, 0, 0}, {0, 0, -1});
  face({lo.x, lo.y, hi.z}, {s.x, 0, 0}, {0, s.y, 0}, {0, 0, 1});
  face(lo, {s.x, 0, 0}, {0, 0, s.z}, {0, -1, 0});
  face({lo.x, hi.y, lo.z}, {0, 0, s.z}, {s.x, 0, 0}, {0, 1, 0});
  face(lo, {0, 0, s.z}, {0, s.y, 0}, {-1, 0, 0});
  face({hi.x, lo.y, lo.z}, {0, s.y, 0}, {0, 0, s.z}, {1, 0, 0});
  return m;
}

enum class Motion { Static, Sphere, Torus, Saddle, Band, Billboard, BillboardOnSphere };

// Words this port chose for the labels and the title.
constexpr std::array<const char*, 9> kLabels = {"wave sheet", "ring", "saddle", "twisted band", "bowl", "x", "y", "z", "light"};
constexpr const char* kTitle = "W-3d through Tier 1";

}  // namespace

struct Workload::Scene {
  struct Draw {
    ir::Hash mesh;
    std::uint64_t triangles = 0;
    bool translucent = false, double_sided = false;
    std::array<float, 4> base{};
    std::array<float, 3> emission{};
    float roughness = 0.5f;
    Motion motion = Motion::Static;
    V3 anchor{0, 0, 0};
  };
  struct Glyph {  // a Draw2D: its path and its map into the card's plane (or the overlay's frame units)
    ir::Hash path;
    std::array<float, 6> affine{};
  };
  struct Card {
    std::vector<Glyph> glyphs;
    bool display = false;
    std::array<float, 4> colour{};
    Motion motion = Motion::Billboard;
    V3 anchor{0, 0, 0};
  };
  std::vector<Draw> draws;
  std::vector<Card> cards;
  std::vector<Glyph> title;
};

Workload::Workload(Options o) : opt_(o), scene_(std::make_unique<Scene>()) {
  if (!opt_.frames || !opt_.fps || !opt_.steps || !(opt_.shutter > 0 && opt_.shutter <= 1)) throw std::invalid_argument("w3d: options");
  Scene& sc = *scene_;
  auto keep = [&](std::vector<std::uint8_t> bytes) {
    const ir::Hash h = ir::blake3(bytes);
    summary_.resource_bytes += resources_.count(h) ? 0 : bytes.size();
    resources_.emplace(h, std::move(bytes));
    return h;
  };
  auto add = [&](const Mesh& m, bool translucent, std::array<float, 4> base, std::array<float, 3> emission, float rough,
                 Motion motion = Motion::Static, V3 anchor = {0, 0, 0}) {
    S::MeshDataT d;
    d.positions = m.positions;
    d.normals = m.normals;
    d.indices = m.indices;
    Scene::Draw dr;
    dr.mesh = keep(pack(d));
    dr.triangles = m.indices.size() / 3;
    dr.translucent = translucent;
    dr.double_sided = translucent;  // the translucent surfaces are open: both faces show
    dr.base = base, dr.emission = emission, dr.roughness = rough, dr.motion = motion, dr.anchor = anchor;
    (translucent ? summary_.triangles_translucent : summary_.triangles_opaque) += dr.triangles;
    sc.draws.push_back(dr);
  };
  using std::cos, std::sin;

  // Opaque.
  add(grid(32, 32,
           [](int, int, double u, double v, V3& p, V3& n) {
             p = {-6 + 12 * u, -6 + 12 * v, 0};
             n = {0, 0, 1};
           }),
      false, {0.18f, 0.18f, 0.18f, 1}, {0, 0, 0}, 0.9f);
  add(box({0, -0.02, 0}, {3, 0.02, 0.04}), false, {0.8f, 0.1f, 0.1f, 1}, {0, 0, 0}, 0.5f);
  add(box({-0.02, 0, 0}, {0.02, 3, 0.04}), false, {0.1f, 0.6f, 0.1f, 1}, {0, 0, 0}, 0.5f);
  add(box({-0.02, -0.02, 0}, {0.02, 0.02, 3}), false, {0.1f, 0.2f, 0.9f, 1}, {0, 0, 0}, 0.5f);
  add(sphere({0, 0, 0}, 0.3, 96, 48), false, {0.9f, 0.4f, 0.1f, 1}, {6, 2.4f, 0.4f}, 0.5f, Motion::Sphere);

  // Translucent, lit.
  add(height_field(
          -3, 3, -3, 3, 512, 512, [](double x, double y) { return 1.2 + 0.35 * sin(1.5 * x) * cos(1.5 * y); },
          [](double x, double y) { return V3{0.525 * cos(1.5 * x) * cos(1.5 * y), -0.525 * sin(1.5 * x) * sin(1.5 * y), 0}; }),
      true, {0.15f, 0.35f, 0.9f, 0.45f}, {0, 0, 0}, 0.35f);
  add(grid(384, 192,
           [](int i, int j, double, double, V3& p, V3& n) {
             const double a = periodic(i, 384), c = periodic(j, 192);
             n = {cos(c) * cos(a), cos(c) * sin(a), sin(c)};
             const double rr = 1.4 + 0.45 * cos(c);
             p = {rr * cos(a), rr * sin(a), 0.45 * sin(c)};
           }),
      true, {0.1f, 0.7f, 0.6f, 0.5f}, {0, 0, 0}, 0.35f, Motion::Torus);
  add(height_field(
          -1.6, 1.6, -1.6, 1.6, 256, 256, [](double x, double y) { return 1.6 + 0.25 * (x * x - y * y); },
          [](double x, double y) { return V3{0.5 * x, -0.5 * y, 0}; }),
      true, {0.85f, 0.2f, 0.7f, 0.4f}, {0, 0, 0}, 0.35f, Motion::Saddle);
  add(sphere({-1.8, 1.2, 1.4}, 0.9, 256, 128), true, {0.95f, 0.8f, 0.2f, 0.35f}, {0, 0, 0}, 0.35f);
  add(grid(512, 48,
           [](int i, int, double u, double v, V3& p, V3& n) {
             const double R = 1.0, s = 2 * kPi * u, w = -0.35 + 0.7 * v, ch = cos(s / 2), sh = sin(s / 2);
             const V3 ds{-(R + w * ch) * sin(s) - 0.5 * w * sh * cos(s), (R + w * ch) * cos(s) - 0.5 * w * sh * sin(s), 0.5 * w * ch};
             const V3 dw{ch * cos(s), ch * sin(s), sh};
             n = cross(ds, dw);
             p = i == 512 ? V3{R - w, 0, 0} : V3{(R + w * ch) * cos(s), (R + w * ch) * sin(s), w * sh};  // the seam meets bit for bit
           }),
      true, {0.2f, 0.8f, 0.25f, 0.55f}, {0, 0, 0}, 0.35f, Motion::Band, {1.9, -1.3, 1.6});
  add(grid(
          256, 128,
          [](int i, int, double, double v, V3& p, V3& n) {
            const double a = periodic(i, 256), r = 2.2 * v;
            p = {r * cos(a), r * sin(a), 0.3 + 0.2 * r * r};
            n = {-0.4 * r * cos(a), -0.4 * r * sin(a), 1};
          },
          true),
      true, {0.95f, 0.5f, 0.15f, 0.3f}, {0, 0, 0}, 0.35f);
  const Mesh pane = grid(4, 4, [](int, int, double u, double v, V3& p, V3& n) {
    p = {2.6, 1.0 + 1.2 * u, 0.8 + 1.2 * v};
    n = {1, 0, 0};
  });
  add(pane, true, {0.9f, 0.1f, 0.1f, 0.5f}, {0, 0, 0}, 0.35f);  // two coplanar draws of one mesh
  add(pane, true, {0.1f, 0.1f, 0.9f, 0.5f}, {0, 0, 0}, 0.35f);
  summary_.draws = std::uint32_t(sc.draws.size());
  for (const Scene::Draw& d : sc.draws) summary_.translucent_draws += d.translucent;

  // Text: the labels and the title in one batch.
  std::vector<PldTsRequest> rq(kLabels.size() + 1);
  for (size_t i = 0; i < rq.size(); ++i) {
    const char* s = i < kLabels.size() ? kLabels[i] : kTitle;
    rq[i].kind = PLD_TS_TEXT;
    rq[i].source = {s, std::strlen(s)};
  }
  PldTsResults* res = nullptr;
  if (pld_typeset(rq.data(), rq.size(), &res) != PLD_TS_OK) throw std::runtime_error("w3d: the typesetting library refused the batch");
  std::unique_ptr<PldTsResults, void (*)(PldTsResults*)> hold(res, pld_typeset_free);
  std::map<std::uint32_t, ir::Hash> outline_paths;
  auto glyphs_of = [&](size_t r, double scale, double dx, double dy) {
    const PldTsResult& rr = res->results[r];
    if (rr.status != PLD_TS_OK) throw std::runtime_error("w3d: the typesetting library refused a string: " + std::string(rr.message.ptr, rr.message.len));
    std::vector<Scene::Glyph> out;
    for (size_t j = 0; j < rr.content.item_count; ++j) {
      const PldTsItem& it = rr.content.items[j];
      auto [p, fresh] = outline_paths.try_emplace(it.outline);
      if (fresh) {
        const PldTsOutline& o = res->outlines[it.outline];
        S::PathDataT pd;
        pd.verbs.assign(res->verbs + o.first_verb, res->verbs + o.first_verb + o.verb_count);
        for (std::uint32_t q = 0; q < o.point_count * 2; ++q) pd.points.push_back(double(res->points[size_t(o.first_point) * 2 + q]));
        p->second = keep(pack(pd));
      }
      const float* t = it.transform;
      out.push_back({p->second,
                     {float(scale * t[0]), float(scale * t[1]), float(scale * t[2]), float(scale * t[3]), float(scale * t[4] + dx),
                      float(scale * t[5] + dy)}});
    }
    return out;
  };
  const V3 anchors[8] = {{-2.6, -2.6, 2.0}, {0, 0, 2.3}, {0, 0, 2.75}, {1.9, -1.3, 2.15}, {0, 2.4, 1.7}, {3.2, 0, 0.06}, {0, 3.2, 0.06}, {0, 0, 3.1}};
  const double s = kCapHeight / kTextCapEm;  // metres an em
  for (size_t i = 0; i < kLabels.size(); ++i) {
    Scene::Card c;
    c.glyphs = glyphs_of(i, s, -s * res->results[i].content.width / 2, 0);  // centred, baseline on the anchor
    if (i < 8) {
      c.colour = {1, 1, 1, 1};
      c.motion = Motion::Billboard;
      c.anchor = anchors[i];
    } else {
      c.display = true;  // follows the emissive sphere, display-referred
      c.colour = {1, 0.9f, 0.2f, 1};
      c.motion = Motion::BillboardOnSphere;
      c.anchor = {0, 0, 0.45};
    }
    summary_.glyphs += std::uint32_t(c.glyphs.size());
    sc.cards.push_back(std::move(c));
  }
  summary_.cards = std::uint32_t(sc.cards.size());
  // The title at 44 px an em, pen at (60, 100) of a 1920 x 1080 raster, y down: frame units are
  // that raster's pixels about its centre, y up.
  sc.title = glyphs_of(kLabels.size(), 44, 60 - 960, 540 - 100);
  summary_.overlay_draws = std::uint32_t(sc.title.size()) + 2;
}

Workload::~Workload() = default;

std::vector<std::uint8_t> Workload::snapshot(std::uint32_t frame) const {
  if (frame >= opt_.frames) throw std::out_of_range("w3d: no such frame");
  const Scene& sc = *scene_;
  const std::uint32_t n = opt_.steps;
  std::vector<double> t(n);
  for (std::uint32_t k = 0; k < n; ++k) t[k] = (double(frame) + opt_.shutter * double(k) / n) / opt_.fps;
  if (opt_.freeze) std::fill(t.begin(), t.end(), 37.0 / opt_.fps);
  const V3 origin = camera_eye(t[0]);
  const M4 to_view_relative = translate(V3{0, 0, 0} - origin);
  // A per-step vector of Mat4f, collapsed to one entry when every step's is bit-identical.
  auto per_step = [&](const std::function<M4(double)>& at) {
    std::vector<S::Mat4f> v;
    for (std::uint32_t k = 0; k < n; ++k) v.push_back(mat(at(t[k])));
    bool same = true;
    for (const S::Mat4f& m : v) same = same && std::memcmp(&m, &v[0], sizeof m) == 0;
    if (same) v.resize(1);
    return v;
  };
  auto motion = [&](Motion m, V3 anchor, double tk) {
    const M4 billboard = rotate({0, 0, 1}, azimuth(tk) + kPi / 2);  // the card's -Y towards the camera
    switch (m) {
      case Motion::Static: return M4::identity();
      case Motion::Sphere: return translate(sphere_centre(tk));
      case Motion::Torus: return translate({0, 0, 1.3}) * rotate({0.3, 0.2, 1}, 2 * kPi * 1.5 * tk);
      case Motion::Saddle: return rotate({0, 0, 1}, 2 * kPi * 0.1 * tk);
      case Motion::Band: return translate(anchor) * rotate({0, 0, 1}, 2 * kPi * 0.3 * tk);
      case Motion::Billboard: return translate(anchor) * billboard;
      case Motion::BillboardOnSphere: return translate(sphere_centre(tk) + anchor) * billboard;
    }
    return M4::identity();
  };

  S::FrameSnapshotT snap;
  snap.view = std::make_unique<S::ViewSectionT>();
  snap.view->background = std::make_unique<S::Vec3f>(0.05f, 0.05f, 0.06f);
  snap.view->frame_size = std::make_unique<S::Vec2f>(1920.0f, 1080.0f);
  snap.view->exposure_ev100 = float(-std::log2(1.2));  // radiance reaches the view transform unscaled
  {
    std::vector<M4> views;
    for (std::uint32_t k = 0; k < n; ++k) views.push_back(look_at(camera_eye(t[k]) - origin, kTarget - origin, {0, 0, 1}));
    if (opt_.freeze) views.resize(1);
    for (const M4& v : views) {
      auto cam = std::make_unique<S::CameraStepT>();
      cam->view_from_world = std::make_unique<S::Mat4f>(mat(v));
      cam->projection = S::Projection::Perspective;
      cam->vertical_fov = float(40.0 * kPi / 180.0);
      cam->near = 0.1f;
      cam->far = 100.0f;
      snap.view->steps.push_back(std::move(cam));
    }
  }

  snap.tier1 = std::make_unique<S::Tier1SectionT>();
  snap.tier1->environment = std::make_unique<S::Vec3f>(0.08f, 0.09f, 0.11f);
  {
    auto light = std::make_unique<S::DirectionalLightT>();
    const V3 l = normalize({0.4, -0.3, 0.85});
    light->direction = std::make_unique<S::Vec3f>(float(l.x), float(l.y), float(l.z));
    light->color = std::make_unique<S::Vec3f>(1.0f, 0.97f, 0.92f);
    light->illuminance = 3.0f;
    snap.tier1->lights.push_back(std::move(light));
  }
  for (size_t i = 0; i < sc.draws.size(); ++i) {
    const Scene::Draw& d = sc.draws[i];
    auto td = std::make_unique<S::Tier1DrawT>();
    td->entity = std::uint32_t(i + 1);
    S::MeshGeometryT g;
    g.mesh = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(d.mesh.bytes.data(), 32));
    td->geometry.Set(std::move(g));
    td->model = per_step([&](double tk) { return to_view_relative * motion(d.motion, d.anchor, tk); });
    td->material = std::make_unique<S::MaterialT>();
    td->material->base_color = std::make_unique<S::Vec4f>(d.base[0], d.base[1], d.base[2], d.base[3]);
    td->material->metalness = 0.0f;
    td->material->roughness = d.roughness;
    td->material->emission = std::make_unique<S::Vec3f>(d.emission[0], d.emission[1], d.emission[2]);
    td->translucent = d.translucent;
    td->domain = S::RadiometricDomain::SceneReferred;
    td->double_sided = d.double_sided;
    snap.tier1->draws.push_back(std::move(td));
  }
  auto draw2d = [](const Scene::Glyph& g, std::array<float, 4> colour, std::uint32_t entity) {
    auto d = std::make_unique<S::Draw2DT>();
    d->entity = entity;
    S::PathGeometryT pg;
    pg.path = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(g.path.bytes.data(), 32));
    d->geometry.Set(std::move(pg));
    d->transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(g.affine.data(), 6));
    d->fill_rule = S::FillRule::NonZero;
    S::SolidPaintT paint;
    paint.color = std::make_unique<S::Vec4f>(colour[0], colour[1], colour[2], colour[3]);
    d->paint.Set(std::move(paint));
    d->opacity = 1.0f;
    return d;
  };
  // A card's plane: x along the label, y up, +Z (the face) towards the camera: local (x, y) -> (x, 0, y).
  M4 face = M4::identity();
  face.at(1, 1) = 0, face.at(2, 1) = 1, face.at(1, 2) = -1, face.at(2, 2) = 0;
  const std::uint32_t first_card_entity = std::uint32_t(sc.draws.size()) + 1;
  for (size_t c = 0; c < sc.cards.size(); ++c) {
    const Scene::Card& card = sc.cards[c];
    auto ic = std::make_unique<S::InWorldCardT>();
    ic->entity = first_card_entity + std::uint32_t(c);
    ic->plane = per_step([&](double tk) { return to_view_relative * motion(card.motion, card.anchor, tk) * face; });
    ic->domain = card.display ? S::RadiometricDomain::DisplayReferred : S::RadiometricDomain::SceneReferred;
    for (const Scene::Glyph& g : card.glyphs) ic->draws.push_back(draw2d(g, card.colour, 0));
    snap.tier1->cards.push_back(std::move(ic));
  }

  // The overlay: a panel, the title, and a progress bar that grows every step.
  snap.overlay = std::make_unique<S::OverlaySectionT>();
  const std::uint32_t first_overlay_entity = first_card_entity + std::uint32_t(sc.cards.size());
  auto rect = [&](float x0, float y0, float x1, float y1, std::array<float, 4> colour, std::uint32_t entity) {
    auto d = std::make_unique<S::Draw2DT>();
    d->entity = entity;
    S::InlinePathT p;  // corners on the 1920 x 1080 raster, y down, as frame units
    const float X0 = x0 - 960, X1 = x1 - 960, Y0 = 540 - y1, Y1 = 540 - y0;
    p.verbs = {std::uint8_t(S::PathVerb::MoveTo), std::uint8_t(S::PathVerb::LineTo), std::uint8_t(S::PathVerb::LineTo),
               std::uint8_t(S::PathVerb::LineTo), std::uint8_t(S::PathVerb::Close)};
    p.points = {S::Vec2f(X0, Y0), S::Vec2f(X1, Y0), S::Vec2f(X1, Y1), S::Vec2f(X0, Y1)};
    d->geometry.Set(std::move(p));
    const float id[6] = {1, 0, 0, 1, 0, 0};
    d->transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(id));
    S::SolidPaintT paint;
    paint.color = std::make_unique<S::Vec4f>(colour[0], colour[1], colour[2], colour[3]);
    d->paint.Set(std::move(paint));
    d->opacity = 1.0f;
    return d;
  };
  for (std::uint32_t k = 0; k < n; ++k) {
    auto step = std::make_unique<S::OverlayStepT>();
    step->draws.push_back(rect(40, 40, 760, 128, {0.02f, 0.02f, 0.03f, 0.6f}, first_overlay_entity));
    for (size_t g = 0; g < sc.title.size(); ++g) step->draws.push_back(draw2d(sc.title[g], {1, 1, 1, 1}, first_overlay_entity + 1));
    const double progress = (double(frame) + (double(k) + 0.5) / n) / opt_.frames;
    step->draws.push_back(rect(40, 1040, float(40 + 1840 * progress), 1048, {1, 0.8f, 0.1f, 1}, first_overlay_entity + 2));
    // Cross the geometry with the actual title and its translucent panel.
    for (size_t g = 0; g <= sc.title.size(); ++g) {
      auto& d = step->draws[g];
      auto a = *d->transform;
      float m[6];
      std::memcpy(m, &a, sizeof m);
      m[4] += float(34.625 * (double(frame) - 26.0 + opt_.shutter * k / n));
      m[5] -= 442.375f;
      d->transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(m));
    }
    snap.overlay->steps.push_back(std::move(step));
  }
  if (opt_.renumber) {
    for (auto& d:snap.tier1->draws) d->entity += 1000*frame;
    for (auto& c:snap.tier1->cards) c->entity += 1000*frame;
  }
  return pack(snap);
}

std::vector<std::uint8_t> Workload::preset(std::uint32_t width, std::uint32_t height, std::string_view view_transform) const {
  S::PresetT p;
  p.name = "w3d";
  p.settings = std::make_unique<S::PresetSettingsT>();
  p.settings->output_width = width;
  p.settings->output_height = height;
  p.settings->samples_3d = 4;
  p.settings->shutter_steps = opt_.steps;
  p.settings->view_transform = std::string(view_transform);
  p.settings->output_transform = "sRGB";
  p.tuning = std::make_unique<S::TuningT>();
  return pack(p);
}

}  // namespace palladion::perf::w3d
