// How few 3D views, each blurred along its own motion, look like a long exposure? See README.md.
//
// A frame's truth is the mean of 128 sharp instants over the shutter, in scene light, tone-mapped once, as the engine
// composites shutter steps. Everything is drawn here, on the CPU, from the scene's own matrices: flat-shaded meshes,
// the engine's shading and 4 sample positions, transparent surfaces in order, the AgX view.
#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "palladion/scene/frame_program.h"
#include "palladion/schema/palladion_generated.h"

namespace {
using namespace palladion;
constexpr int kSteps = 512;  // instants a frame is described at
constexpr float kFar = -1e30f;

int g_threads = 16;
void parallel(int n, const std::function<void(int)>& f) {
  std::atomic<int> next{0};
  std::vector<std::thread> pool;
  for (int t = 0; t < std::min(g_threads, n); ++t)
    pool.emplace_back([&] { for (int i; (i = next++) < n;) f(i); });
  for (auto& t : pool) t.join();
}

struct V3 {
  double x = 0, y = 0, z = 0;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 unit(V3 a) { const double l = std::sqrt(dot(a, a)); return l > 0 ? a * (1 / l) : a; }

struct M4 {  // affine: r[row][column]
  double r[3][4]{};
  V3 point(V3 p) const {
    return {r[0][0] * p.x + r[0][1] * p.y + r[0][2] * p.z + r[0][3], r[1][0] * p.x + r[1][1] * p.y + r[1][2] * p.z + r[1][3],
            r[2][0] * p.x + r[2][1] * p.y + r[2][2] * p.z + r[2][3]};
  }
  V3 vector(V3 p) const {
    return {r[0][0] * p.x + r[0][1] * p.y + r[0][2] * p.z, r[1][0] * p.x + r[1][1] * p.y + r[1][2] * p.z,
            r[2][0] * p.x + r[2][1] * p.y + r[2][2] * p.z};
  }
  V3 transposed(V3 p) const {
    return {r[0][0] * p.x + r[1][0] * p.y + r[2][0] * p.z, r[0][1] * p.x + r[1][1] * p.y + r[2][1] * p.z,
            r[0][2] * p.x + r[1][2] * p.y + r[2][2] * p.z};
  }
};
M4 of(const scene::Mat4& m) {
  M4 o;
  for (int i = 0; i < 3; ++i) for (int j = 0; j < 4; ++j) o.r[i][j] = m[size_t(j * 4 + i)];
  return o;
}
M4 operator*(const M4& a, const M4& b) {
  M4 o;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 4; ++j) {
      o.r[i][j] = j == 3 ? a.r[i][3] : 0;
      for (int k = 0; k < 3; ++k) o.r[i][j] += a.r[i][k] * b.r[k][j];
    }
  return o;
}
M4 inverse(const M4& a) {
  const V3 c0{a.r[0][0], a.r[1][0], a.r[2][0]}, c1{a.r[0][1], a.r[1][1], a.r[2][1]}, c2{a.r[0][2], a.r[1][2], a.r[2][2]};
  const double det = dot(c0, cross(c1, c2));
  const V3 rows[3] = {cross(c1, c2) * (1 / det), cross(c2, c0) * (1 / det), cross(c0, c1) * (1 / det)};
  const V3 t{a.r[0][3], a.r[1][3], a.r[2][3]};
  M4 o;
  for (int i = 0; i < 3; ++i) o.r[i][0] = rows[i].x, o.r[i][1] = rows[i].y, o.r[i][2] = rows[i].z, o.r[i][3] = -dot(rows[i], t);
  return o;
}

// ------------------------------------------------------------------ the view transform (cpp/render/frame/colour)
std::vector<float> g_agx;
void load_agx() {
  std::ifstream in(AGX_TABLE);
  for (std::string line; std::getline(in, line) && line.find('{') == line.npos;) {}
  for (float v; in >> v;) g_agx.push_back(v);
  if (g_agx.size() != 4096) throw std::runtime_error("the contrast table has other entries than 4096");
}
V3 mul(const double (&m)[3][3], V3 v) {
  return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
          m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
}
struct Inverse3 {
  double m[3][3];
  explicit Inverse3(const double (&a)[3][3]) {
    M4 t;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) t.r[i][j] = a[i][j];
    t = inverse(t);
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) m[i][j] = t.r[i][j];
  }
};
V3 agx(V3 x) {  // display-linear
  static const double wide[3][3] = {{0.627403895934699, 0.3292830383778838, 0.043313065687417183},
                                    {0.069097289358232, 0.9195403950754588, 0.011362315566309173},
                                    {0.016391438875150224, 0.08801330787722578, 0.8955952532476239}};
  static const double inset[3][3] = {{0.856627153315983, 0.0951212405381588, 0.0482516061458583},
                                     {0.137318972929847, 0.761241990602591, 0.101439036467562},
                                     {0.11189821299995, 0.0767994186031903, 0.811302368396859}};
  static const double outset[3][3] = {{0.899796955911611, 0.0871996192028351, 0.013003424885555},
                                      {0.11142098895748, 0.875575586156966, 0.0130034248855548},
                                      {0.11142098895748, 0.0871996192028349, 0.801379391839686}};
  static const Inverse3 narrow(wide), out(outset);
  const auto positive = [](V3 v) { return V3{std::max(v.x, 0.), std::max(v.y, 0.), std::max(v.z, 0.)}; };
  const auto curve = [](double v) {
    const double t = std::clamp((std::log2(std::max(v, 1e-10)) + 12.47393) / 16.499999, 0., 1.) * 4095;
    const int i = std::min(int(t), 4094);
    return g_agx[size_t(i)] + (g_agx[size_t(i) + 1] - g_agx[size_t(i)]) * (t - i);
  };
  V3 v = mul(inset, positive(mul(wide, x)));
  v = positive(mul(out.m, {curve(v.x), curve(v.y), curve(v.z)}));
  v = mul(narrow.m, {std::pow(v.x, 2.2), std::pow(v.y, 2.2), std::pow(v.z, 2.2)});
  return {std::clamp(v.x, 0., 1.), std::clamp(v.y, 0., 1.), std::clamp(v.z, 0., 1.)};
}
double encode(double x) { return x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1 / 2.4) - 0.055; }
double decode(double x) { return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); }

// ------------------------------------------------------------------ pictures
// Colour planes: a view's display-linear part (3), its scene weight (1) and its scene light times that weight (3); a
// layer of transparent surfaces has light (3) and coverage (1).
struct Image {
  int w = 0, h = 0, n = 0;
  std::vector<float> v;
  void reset(int W, int H, int N) { w = W, h = H, n = N, v.assign(size_t(W) * H * N, 0); }
  float* at(int x, int y) { return &v[(size_t(y) * w + x) * n]; }
  const float* at(int x, int y) const { return &v[(size_t(y) * w + x) * n]; }
};
struct Motion {  // the surface at each pixel: px over the view's interval, and nearness (1/distance, or -distance)
  float vx = 0, vy = 0, near = kFar;
};
struct View {
  Image all, solid, glass;       // everything; without the transparent surfaces; those alone
  std::vector<Motion> front;     // the nearest solid surface
  std::vector<Motion> glassy;    // the nearest transparent one, kFar where there is none
  bool has_glass = false;
};

// ------------------------------------------------------------------ the scene
struct Mesh {
  std::vector<V3> points, normals;  // a normal per triangle
  std::vector<uint32_t> index;
};
struct World {
  std::shared_ptr<const scene::OpenedScene> opened;
  std::map<ir::Hash, std::shared_ptr<Mesh>> meshes;
  std::shared_ptr<const scene::FrameDescription> f;
  std::vector<std::shared_ptr<Mesh>> of_draw;
  int w = 0, h = 0;

  void frame(int64_t i) {
    ir::Diagnostics diag;
    scene::Worker worker(opened);
    f = worker.describe(i, kSteps, diag);
    if (!f || diag.has_errors()) throw std::runtime_error("cannot describe the frame");
    of_draw.clear();
    for (const auto& d : f->scene3->draws) {
      if (d.kind != scene::Draw3::Kind::Mesh) throw std::runtime_error("only meshes");
      auto& m = meshes[d.mesh];
      if (!m) {
        m = std::make_shared<Mesh>();
        const auto bytes = opened->evaluator().resource(d.mesh).value();
        const auto* md = flatbuffers::GetRoot<schema::MeshData>(bytes.data());
        if (md->normals() && md->normals()->size()) throw std::runtime_error("only meshes without normals");
        for (uint32_t k = 0; k + 2 < md->positions()->size(); k += 3)
          m->points.push_back({float(md->positions()->Get(k)), float(md->positions()->Get(k + 1)), float(md->positions()->Get(k + 2))});
        m->index.assign(md->indices()->begin(), md->indices()->end());
        for (size_t t = 0; t < m->index.size(); t += 3) {
          const V3 a = m->points[m->index[t]], b = m->points[m->index[t + 1]], c = m->points[m->index[t + 2]];
          m->normals.push_back(unit(cross(b - a, c - a)));
        }
      }
      of_draw.push_back(m);
    }
  }
  const scene::CameraStep& camera(int i) const {
    const auto& s = f->view->steps;
    return s[std::min(size_t(i), s.size() - 1)];
  }
  M4 model(size_t draw, int i) const {
    const auto& m = f->scene3->draws[draw].model;
    return of(m[std::min(size_t(i), m.size() - 1)]);
  }
};

struct Lens {  // view space to pixels, nearness included
  bool perspective;
  double sx, sy, cx, cy;
  Lens(const scene::CameraStep& c, int w, int h) : perspective(c.projection == schema::Projection::Perspective), cx(w * .5), cy(h * .5) {
    const double half = perspective ? std::tan(double(c.vertical_fov) / 2) : c.ortho_height * .5;
    sx = sy = h * .5 / half;
  }
  // x, y in px; z the nearness, which is linear over a flat surface in the picture
  V3 px(V3 v) const {
    if (!perspective) return {cx + v.x * sx, cy - v.y * sy, v.z};
    const double q = 1 / -v.z;
    return {cx + v.x * q * sx, cy - v.y * q * sy, q};
  }
  V3 back(double x, double y, double near) const {
    const double a = (x - cx) / sx, b = (cy - y) / sy;
    if (!perspective) return {a, b, near};
    return {a / near, b / near, -1 / near};
  }
};

struct Triangle {
  double x[3], y[3], n[3];
  double nx, ny, nc;  // nearness = nx * x + ny * y + nc
  uint32_t draw;
  V3 normal;  // in the world
  float lo, hi;  // rows
};
constexpr double kAt[4][2] = {{.375, .125}, {.875, .375}, {.125, .625}, {.625, .875}};

struct Shade {
  float light[3];  // scene light, or the display-linear colour
  bool display;
  float alpha;
};

class Renderer {
 public:
  explicit Renderer(const World& w) : W(w) {}

  // The view at instant `i`, its motion that of the interval [a, b].
  void draw(int i, int a, int b, View& out) const {
    const auto& cam = W.camera(i);
    const Lens lens(cam, W.w, W.h);
    const M4 view = of(cam.view_from_world), world = inverse(view);
    const V3 back_axis = unit({world.r[0][2], world.r[1][2], world.r[2][2]});
    const auto& draws = W.f->scene3->draws;
    const int bands = (W.h + 15) / 16;
    std::vector<Triangle> tris;
    std::vector<std::vector<uint32_t>> solid(static_cast<size_t>(bands)), glass(static_cast<size_t>(bands));
    std::vector<std::vector<Triangle>> made(draws.size());
    std::vector<std::array<M4, 2>> to_ends(draws.size());
    const Lens ends[2] = {Lens(W.camera(a), W.w, W.h), Lens(W.camera(b), W.w, W.h)};
    parallel(int(draws.size()), [&](int k) { setup(size_t(k), i, a, b, lens, view, world, back_axis, cam.near, made[size_t(k)], to_ends[size_t(k)]); });
    out.has_glass = false;
    for (size_t k = 0; k < draws.size(); ++k)
      for (const auto& t : made[k]) {
        const int lo = std::max(0, int(t.lo) / 16), hi = std::min(bands - 1, int(t.hi) / 16);
        if (t.hi < 0 || lo > hi) continue;
        const bool see = draws[k].translucent;
        out.has_glass |= see;
        for (int r = lo; r <= hi; ++r) (see ? glass : solid)[size_t(r)].push_back(uint32_t(tris.size()));
        tris.push_back(t);
      }
    out.all.reset(W.w, W.h, 7), out.solid.reset(W.w, W.h, 7), out.glass.reset(W.w, W.h, 4);
    out.front.assign(size_t(W.w) * W.h, {}), out.glassy.assign(size_t(W.w) * W.h, {});
    const auto& bg = W.f->view->background;
    const float ground[3] = {float(decode(bg[0])), float(decode(bg[1])), float(decode(bg[2]))};
    parallel(bands, [&](int r) {
      const int y0 = r * 16, rows = std::min(16, W.h - y0);
      std::vector<std::array<float, 4>> z(size_t(W.w) * rows, {kFar, kFar, kFar, kFar});
      std::vector<std::array<int32_t, 4>> id(size_t(W.w) * rows, {-1, -1, -1, -1});
      struct Bit { uint32_t px, tri; std::array<float, 4> z; uint32_t mask; };
      std::vector<Bit> bits;
      for (uint32_t t : solid[size_t(r)])
        cover(tris[t], y0, rows, [&](int x, int y, int s, float n) {
          const size_t p = size_t(y - y0) * W.w + x;
          if (n > z[p][size_t(s)]) z[p][size_t(s)] = n, id[p][size_t(s)] = int32_t(t);
        });
      for (uint32_t t : glass[size_t(r)]) {
        const size_t first = bits.size();
        cover(tris[t], y0, rows, [&](int x, int y, int s, float n) {
          const uint32_t p = uint32_t(y - y0) * uint32_t(W.w) + uint32_t(x);
          if (n <= z[p][size_t(s)]) return;
          if (bits.size() == first || bits.back().px != p) bits.push_back({p, t, {kFar, kFar, kFar, kFar}, 0});
          bits.back().z[size_t(s)] = n, bits.back().mask |= 1u << s;
        });
      }
      std::stable_sort(bits.begin(), bits.end(), [](const Bit& p, const Bit& q) { return p.px < q.px; });
      size_t next = 0;
      for (int y = y0; y < y0 + rows; ++y)
        for (int x = 0; x < W.w; ++x) {
          const size_t p = size_t(y - y0) * W.w + x;
          const auto eye = [&] {  // towards the camera
            if (!lens.perspective) return back_axis;
            return unit(world.vector(lens.back(x + .5, y + .5, 1)) * -1);
          }();
          float sample[4][7]{};
          int32_t last = -2;
          Shade c{};
          for (size_t s = 0; s < 4; ++s) {
            const int32_t t = id[p][s];
            if (t < 0) { std::copy_n(ground, 3, sample[s]); continue; }
            if (t != last) c = shade(tris[size_t(t)], eye), last = t;
            put(sample[s], c, 1);
          }
          mean(sample, out.solid.at(x, y));
          const size_t at = size_t(y) * W.w + x;
          const size_t nearest = size_t(std::max_element(z[p].begin(), z[p].end()) - z[p].begin());
          if (id[p][nearest] >= 0) out.front[at] = motion(tris[size_t(id[p][nearest])], x, y, z[p][nearest], lens, ends, to_ends);
          const size_t from = next;
          while (next < bits.size() && bits[next].px == p) ++next;
          if (from < next) {
            const Bit* near = nullptr;
            float near_z = kFar, sum[4]{};
            for (size_t s = 0; s < 4; ++s) {
              std::vector<const Bit*> here;
              for (size_t q = from; q < next; ++q) if (bits[q].mask >> s & 1) here.push_back(&bits[q]);
              std::ranges::sort(here, [&](const Bit* u, const Bit* v) { return u->z[s] < v->z[s]; });
              float layer[7]{};
              for (const Bit* q : here) {
                const Shade g = shade(tris[q->tri], eye);
                over(sample[s], g), over(layer, g);
                if (q->z[s] > near_z) near_z = q->z[s], near = q;
              }
              for (int k = 0; k < 3; ++k) sum[k] += layer[4 + k] * .25f;
              sum[3] += layer[3] * .25f;
            }
            std::copy_n(sum, 4, out.glass.at(x, y));
            if (near) out.glassy[at] = motion(tris[near->tri], x, y, near_z, lens, ends, to_ends);
          }
          mean(sample, out.all.at(x, y));
        }
    });
  }

 private:
  static void put(float* s, const Shade& c, float a) {
    for (int k = 0; k < 3; ++k) s[c.display ? k : 4 + k] = c.light[k] * a;
    s[3] = c.display ? 0 : a;
  }
  static void over(float* s, const Shade& c) {
    for (int k = 0; k < 7; ++k) s[k] *= 1 - c.alpha;
    for (int k = 0; k < 3; ++k) s[c.display ? k : 4 + k] += c.light[k] * c.alpha;
    if (!c.display) s[3] += c.alpha;
  }
  static void mean(const float (&s)[4][7], float* out) {
    for (int k = 0; k < 7; ++k) out[k] = (s[0][k] + s[1][k] + s[2][k] + s[3][k]) * .25f;
  }

  void setup(size_t k, int i, int a, int b, const Lens& lens, const M4& view, const M4& world, V3 back_axis, double near,
             std::vector<Triangle>& out, std::array<M4, 2>& to_ends) const {
    const auto& d = W.f->scene3->draws[k];
    const Mesh& m = *W.of_draw[k];
    const M4 model = W.model(k, i), back = inverse(model), to_view = view * model;
    const M4 local = back * world;
    to_ends = {of(W.camera(a).view_from_world) * W.model(k, a) * local, of(W.camera(b).view_from_world) * W.model(k, b) * local};
    const V3 eye{world.r[0][3], world.r[1][3], world.r[2][3]};
    std::vector<V3> p(m.points.size());
    for (size_t q = 0; q < p.size(); ++q) p[q] = to_view.point(m.points[q]);
    for (size_t t = 0; t < m.normals.size(); ++t) {
      V3 v[4] = {p[m.index[t * 3]], p[m.index[t * 3 + 1]], p[m.index[t * 3 + 2]], {}};
      int n = 3;
      if (lens.perspective) {
        const double edge = -std::max(near, 1e-6);
        const int behind = (v[0].z > edge) + (v[1].z > edge) + (v[2].z > edge);
        if (behind == 3) continue;
        if (behind) {
          V3 cut[4];
          int c = 0;
          for (int q = 0; q < 3; ++q) {
            const V3 u = v[q], w = v[(q + 1) % 3];
            if (u.z <= edge) cut[c++] = u;
            if ((u.z <= edge) != (w.z <= edge)) cut[c++] = u + (w - u) * ((edge - u.z) / (w.z - u.z));
          }
          std::copy_n(cut, c, v), n = c;
        }
      }
      V3 normal = unit(back.transposed(m.normals[t]));
      const V3 towards = lens.perspective ? eye - model.point(m.points[m.index[t * 3]]) : back_axis;
      if (dot(normal, towards) < 0) {
        if (!d.double_sided) continue;
        normal = normal * -1;
      }
      for (int q = 1; q + 1 < n; ++q) {
        const V3 s[3] = {lens.px(v[0]), lens.px(v[q]), lens.px(v[q + 1])};
        Triangle g;
        for (int c = 0; c < 3; ++c) g.x[c] = s[c].x, g.y[c] = s[c].y, g.n[c] = s[c].z;
        double area = (g.x[1] - g.x[0]) * (g.y[2] - g.y[0]) - (g.x[2] - g.x[0]) * (g.y[1] - g.y[0]);
        if (area == 0) continue;
        if (area < 0) std::swap(g.x[1], g.x[2]), std::swap(g.y[1], g.y[2]), std::swap(g.n[1], g.n[2]), area = -area;
        const double ax = g.x[1] - g.x[0], ay = g.y[1] - g.y[0], an = g.n[1] - g.n[0];
        const double bx = g.x[2] - g.x[0], by = g.y[2] - g.y[0], bn = g.n[2] - g.n[0];
        g.nx = (an * by - bn * ay) / area, g.ny = (bn * ax - an * bx) / area, g.nc = g.n[0] - g.nx * g.x[0] - g.ny * g.y[0];
        g.draw = uint32_t(k), g.normal = normal;
        const auto [lo, hi] = std::minmax({g.y[0], g.y[1], g.y[2]});
        const auto [left, right] = std::minmax({g.x[0], g.x[1], g.x[2]});
        if (hi < 0 || lo > W.h || right < 0 || left > W.w) continue;
        g.lo = float(std::max(lo, -16.)), g.hi = float(std::min(hi, W.h + 16.));
        out.push_back(g);
      }
    }
  }

  template <class Take>
  void cover(const Triangle& t, int y0, int rows, Take&& take) const {
    const int top = std::max(y0, int(std::floor(t.lo))), bottom = std::min(y0 + rows - 1, int(std::floor(t.hi)));
    double ex[3], ey[3], ec[3];
    for (int e = 0; e < 3; ++e) {
      const int f = (e + 1) % 3;
      ex[e] = -(t.y[f] - t.y[e]), ey[e] = t.x[f] - t.x[e], ec[e] = -(ex[e] * t.x[e] + ey[e] * t.y[e]);
    }
    for (int y = top; y <= bottom; ++y) {
      // the row's span, from the edges, a pixel wider at each end
      double from = 0, to = W.w - 1;
      for (int e = 0; e < 3; ++e) {
        const double most = std::max(ey[e] * y, ey[e] * (y + 1)) + ec[e];
        if (ex[e] > 0) from = std::max(from, -most / ex[e] - 1);
        else if (ex[e] < 0) to = std::min(to, -most / ex[e]);
        else if (most < 0) to = -1;
      }
      for (int x = int(from); x <= int(to); ++x)
        for (int s = 0; s < 4; ++s) {
          const double px = x + kAt[s][0], py = y + kAt[s][1];
          bool in = true;
          for (int e = 0; e < 3; ++e) {
            const double v = ex[e] * px + ey[e] * py + ec[e];
            in = in && (v > 0 || (v == 0 && (ex[e] > 0 || (ex[e] == 0 && ey[e] > 0))));
          }
          if (in) take(x, y, s, float(t.nx * px + t.ny * py + t.nc));
        }
    }
  }

  Shade shade(const Triangle& t, V3 v) const {
    const auto& d = W.f->scene3->draws[t.draw];
    const auto& m = d.material;
    Shade out{{m.base_color[0], m.base_color[1], m.base_color[2]}, d.domain == schema::RadiometricDomain::DisplayReferred, m.base_color[3]};
    if (out.display) return out;
    const double exposure = 1 / (1.2 * std::exp2(double(W.f->view->exposure_ev100)));
    const double a = std::max(double(m.roughness) * m.roughness, .002), a2 = a * a, nv = std::max(dot(t.normal, v), 1e-4);
    double diffuse[3], f0[3], light[3];
    for (int k = 0; k < 3; ++k) {
      const double base = m.base_color[size_t(k)];
      diffuse[k] = base * (1 - m.metalness), f0[k] = .04 + (base - .04) * m.metalness;
      light[k] = (m.emission[size_t(k)] + W.f->scene3->environment[size_t(k)] * (diffuse[k] * (1 - f0[k]) + f0[k])) * exposure;
    }
    for (const auto& L : W.f->scene3->lights) {
      const V3 l = unit({L.direction[0], L.direction[1], L.direction[2]});
      const double nl = dot(t.normal, l);
      if (!(nl > 0)) continue;
      const V3 h = unit(v + l);
      const double nh = std::clamp(dot(t.normal, h), 0., 1.), vh = std::clamp(dot(v, h), 0., 1.);
      const double q = nh * nh * (a2 - 1) + 1, D = a2 / (M_PI * q * q);
      const double V = .5 / std::max(nl * std::sqrt(nv * nv * (1 - a2) + a2) + nv * std::sqrt(nl * nl * (1 - a2) + a2), 1e-7);
      const double w = std::pow(1 - vh, 5);
      for (int k = 0; k < 3; ++k) {
        const double F = f0[k] + (1 - f0[k]) * w;
        light[k] += ((1 - F) * diffuse[k] / M_PI + F * D * V) * L.color[size_t(k)] * L.illuminance * exposure * nl;
      }
    }
    for (int k = 0; k < 3; ++k) out.light[k] = float(light[k]);
    return out;
  }

  Motion motion(const Triangle& t, int x, int y, float near, const Lens& lens, const Lens (&ends)[2],
                const std::vector<std::array<M4, 2>>& to_ends) const {
    const V3 p = lens.back(x + .5, y + .5, near);
    const V3 a = ends[0].px(to_ends[t.draw][0].point(p)), b = ends[1].px(to_ends[t.draw][1].point(p));
    return {float(b.x - a.x), float(b.y - a.y), near};
  }

  const World& W;
};

// ------------------------------------------------------------------ the two ways to blur a view along its motion
float g_soft = .02f;  // two surfaces nearer to each other than this part of their distance count as one
struct Blur {
  const Image& c;
  const std::vector<Motion>& m;
  int tile, tw, th;
  std::vector<std::array<float, 2>> most;  // the longest motion of each tile and its neighbours
  Blur(const Image& c, const std::vector<Motion>& m, int longest) : c(c), m(m), tile(std::max(8, longest)), tw((c.w + tile - 1) / tile), th((c.h + tile - 1) / tile) {
    std::vector<std::array<float, 2>> own(size_t(tw) * th, {0, 0});
    const auto size = [](std::array<float, 2> v) { return v[0] * v[0] + v[1] * v[1]; };
    for (int y = 0; y < c.h; ++y)
      for (int x = 0; x < c.w; ++x) {
        auto& t = own[size_t(y / tile) * tw + x / tile];
        const auto& q = m[size_t(y) * c.w + x];
        if (const std::array<float, 2> v{q.vx, q.vy}; size(v) > size(t)) t = v;
      }
    most = own;
    for (int y = 0; y < th; ++y)
      for (int x = 0; x < tw; ++x)
        for (int dy = -1; dy <= 1; ++dy)
          for (int dx = -1; dx <= 1; ++dx) {
            if (x + dx < 0 || y + dy < 0 || x + dx >= tw || y + dy >= th) continue;
            const auto v = own[size_t(y + dy) * tw + x + dx];
            if (dx && dy && (v[0] * -dx < 0) != (v[1] * -dy < 0) && (v[0] * -dx < 0 || v[1] * -dy < 0)) continue;  // it leads away on both sides
            if (size(v) > size(most[size_t(y) * tw + x])) most[size_t(y) * tw + x] = v;
          }
  }
  static float noise(int x, int y, int salt) {  // interleaved gradient noise
    const double v = 52.9829189 * std::fmod(.06711056 * (x + 5.588238 * salt) + .00583715 * (y + 5.588238 * salt), 1.);
    return float(v - std::floor(v));
  }
  const Motion& motion(float x, float y) const {
    return m[size_t(std::clamp(int(std::floor(y)), 0, c.h - 1)) * c.w + size_t(std::clamp(int(std::floor(x)), 0, c.w - 1))];
  }
  void colour(float x, float y, float w, float* out) const {  // bilinear; x, y with pixel centres at .5
    x = std::clamp(x - .5f, 0.f, float(c.w - 1)), y = std::clamp(y - .5f, 0.f, float(c.h - 1));
    const int x0 = int(x), y0 = int(y), x1 = std::min(x0 + 1, c.w - 1), y1 = std::min(y0 + 1, c.h - 1);
    const float fx = x - x0, fy = y - y0;
    const float *a = c.at(x0, y0), *b = c.at(x1, y0), *d = c.at(x0, y1), *e = c.at(x1, y1);
    for (int k = 0; k < c.n; ++k) out[k] += w * ((a[k] * (1 - fx) + b[k] * fx) * (1 - fy) + (d[k] * (1 - fx) + e[k] * fx) * fy);
  }
  // How far `far` lies behind `near`, 0 to 1 over g_soft of the distance.
  static float behind(float far, float near) {
    if (far == near) return 0;
    if (far == kFar) return 1;
    if (near == kFar) return 0;
    return std::clamp((near - far) / (g_soft * std::max(std::fabs(near), 1e-6f)), 0.f, 1.f);
  }

  // Guertin, McGuire and Nowrouzezahrai 2014, after McGuire and others 2012: a gather along the longest motion near
  // the pixel and along its own, weighted by depth and by whether each sample's motion reaches the pixel.
  void gather(int taps, int salt, Image& out) const {
    parallel(c.h, [&](int y) {
      for (int x = 0; x < c.w; ++x) {
        const auto [nx, ny] = most[size_t(y / tile) * tw + x / tile];
        const float wn = std::sqrt(nx * nx + ny * ny) * .5f;  // half the motion: the view lies in the middle of its interval
        float* o = out.at(x, y);
        if (wn < .5f) { for (int k = 0; k < c.n; ++k) o[k] += c.at(x, y)[k]; continue; }
        const Motion& own = m[size_t(y) * c.w + x];
        const float vc = std::max(.5f, std::sqrt(own.vx * own.vx + own.vy * own.vy) * .5f);
        const float ux = nx * .5f / wn, uy = ny * .5f / wn;
        // Its own direction, or across the dominant one where it hardly moves.
        float cx = own.vx * .5f / vc, cy = own.vy * .5f / vc;
        if (vc <= .5f) cx = ux, cy = uy;
        std::vector<float> sum(size_t(c.n), 0.f);
        float total = float(taps) / (40 * vc);
        for (int k = 0; k < c.n; ++k) sum[size_t(k)] = c.at(x, y)[k] * total;
        const float jitter = noise(x, y, salt) - .5f;
        for (int i = 0; i < taps; ++i) {
          const float t = -1 + 2 * (i + jitter + 1) / (taps + 1), T = std::fabs(t * wn);
          const float dx = i & 1 ? cx : ux, dy = i & 1 ? cy : uy;
          const float sx = x + .5f + t * wn * dx, sy = y + .5f + t * wn * dy;
          if (sx < 0 || sy < 0 || sx >= c.w || sy >= c.h) continue;
          const Motion& s = motion(sx, sy);
          const float vs = std::max(.5f, std::sqrt(s.vx * s.vx + s.vy * s.vy) * .5f);
          const float front = 1 - behind(s.near, own.near), rear = 1 - behind(own.near, s.near);
          const float wa = std::fabs(cx * dx + cy * dy), wb = vs <= .5f ? 1.f : std::fabs(s.vx * dx + s.vy * dy) * .5f / vs;
          const auto cone = [](float d, float r) { return std::max(1 - d / r, 0.f); };
          const auto cylinder = [](float d, float r) { return 1 - std::clamp((d - .95f * r) / (.1f * r), 0.f, 1.f); };
          float w = front * cone(T, vs) * wb + rear * cone(T, vc) * wa + cylinder(T, std::min(vs, vc)) * std::max(wa, wb) * 2;
          if (w <= 0) continue;
          total += w;
          colour(std::floor(sx) + .5f, std::floor(sy) + .5f, w, sum.data());
        }
        for (int k = 0; k < c.n; ++k) o[k] += sum[size_t(k)] / total;
      }
    });
  }

  // The surface that is at (x, y) when the interval has gone `f` (-1/2 to 1/2) past the view's instant: the nearest
  // one found by following the motion back from a few first guesses. False: the view hides it.
  bool look(float x, float y, float f, float nx, float ny, float& fx, float& fy, float& near) const {
    const Motion& own = motion(x, y);
    const float guess[3][2] = {{own.vx, own.vy}, {nx, ny}, {0, 0}};
    bool found = false;
    near = kFar;
    fx = x, fy = y;
    for (const auto& g : guess) {
      float qx = x - f * g[0], qy = y - f * g[1];
      for (int i = 0; i < 3; ++i) {
        const Motion& q = motion(qx, qy);
        const float rx = x - f * q.vx, ry = y - f * q.vy;
        const float e = std::max(std::fabs(rx - qx), std::fabs(ry - qy));
        if (e < .75f) {
          if (rx >= 0 && ry >= 0 && rx < c.w && ry < c.h && (!found || q.near > near)) found = true, near = q.near, fx = rx, fy = ry;
          break;
        }
        qx = rx, qy = ry;
      }
    }
    return found;
  }
};

// Each sub-instant's picture looked up in the view, in the middle of whose interval it falls, or in a neighbour where
// that one hides it.
void trace(const std::vector<View>& views, bool glass, bool all, int taps, int longest, Image& out, bool neighbours) {
  std::vector<Blur> b;
  for (const auto& v : views) b.emplace_back(glass ? v.glass : all ? v.all : v.solid, glass ? v.glassy : v.front, longest);
  const int w = out.w, h = out.h, n = out.n;
  parallel(h, [&](int y) {
    for (int x = 0; x < w; ++x)
      for (size_t k = 0; k < b.size(); ++k) {
        const auto [nx, ny] = b[k].most[size_t(y / b[k].tile) * b[k].tw + x / b[k].tile];
        float* o = out.at(x, y);
        if (nx * nx + ny * ny < .25f) { for (int q = 0; q < n; ++q) o[q] += b[k].c.at(x, y)[q]; continue; }
        const float jitter = Blur::noise(x, y, int(k));
        for (int i = 0; i < taps; ++i) {
          const float f = (i + jitter) / taps - .5f, X = x + .5f, Y = y + .5f;
          float fx, fy, near;
          size_t from = k;
          if (!b[k].look(X, Y, f, nx, ny, fx, fy, near)) {
            bool seen = false;
            if (neighbours)
              for (int d : {f < 0 ? -1 : 1, f < 0 ? 1 : -1}) {
                const size_t j = k + size_t(d);
                if (j >= b.size()) continue;
                const auto [jx, jy] = b[j].most[size_t(y / b[j].tile) * b[j].tw + x / b[j].tile];
                if (b[j].look(X, Y, f - d, jx, jy, fx, fy, near)) { from = j, seen = true; break; }
              }
            if (!seen) fx = X - f * nx, fy = Y - f * ny;  // beside what hides it
          }
          b[from].colour(fx, fy, 1.f / taps, o);
        }
      }
  });
}

// ------------------------------------------------------------------ from scene light to codes
struct Codes {
  int w, h;
  std::vector<float> v;  // 0 to 255, not rounded
};
Codes finish(const Image& sum, float n) {
  Codes out{sum.w, sum.h, std::vector<float>(size_t(sum.w) * sum.h * 3)};
  parallel(sum.h, [&](int y) {
    for (int x = 0; x < sum.w; ++x) {
      const float* s = sum.at(x, y);
      V3 c{s[0] / n, s[1] / n, s[2] / n};
      if (s[3] > 1e-6f) c = c + agx({s[4] / s[3], s[5] / s[3], s[6] / s[3]}) * (s[3] / n);
      float* o = &out.v[(size_t(y) * sum.w + x) * 3];
      o[0] = float(255 * encode(std::clamp(c.x, 0., 1.))), o[1] = float(255 * encode(std::clamp(c.y, 0., 1.))), o[2] = float(255 * encode(std::clamp(c.z, 0., 1.)));
    }
  });
  return out;
}
void write(const Codes& c, const std::string& path) {
  std::vector<uint8_t> b(c.v.size());
  for (size_t i = 0; i < b.size(); ++i) b[i] = uint8_t(std::floor(c.v[i] + .5f));
  std::ofstream out(path, std::ios::binary);
  out << "P6 " << c.w << ' ' << c.h << " 255\n";
  out.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
// Over the pixels in motion: the error's RMS, its 99th percentile, how many are off by more than 8 and 24, and the RMS
// of the error's fine part (less its mean over 9x9 px), which is what shows as ghosts, combs and grain.
void score(const std::string& name, const Codes& c, const Codes& truth, const std::vector<uint8_t>& moving, const std::string& row) {
  const int w = c.w, h = c.h;
  std::vector<float> e(c.v.size());
  for (size_t i = 0; i < e.size(); ++i) e[i] = c.v[i] - truth.v[i];
  std::vector<double> s((size_t(w) + 1) * (size_t(h) + 1) * 3, 0.);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      for (size_t k = 0; k < 3; ++k) {
        const size_t a = (size_t(y) + 1) * (size_t(w) + 1) + size_t(x) + 1, u = a - size_t(w) - 1;
        s[a * 3 + k] = e[(size_t(y) * w + x) * 3 + k] + s[(a - 1) * 3 + k] + s[u * 3 + k] - s[(u - 1) * 3 + k];
      }
  double sum = 0, fine = 0;
  size_t n = 0, over8 = 0, over24 = 0;
  std::vector<size_t> bins(256);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      if (!moving[size_t(y) * w + x]) continue;
      ++n;
      float most = 0;
      const int x0 = std::max(0, x - 4), x1 = std::min(w, x + 5), y0 = std::max(0, y - 4), y1 = std::min(h, y + 5);
      for (size_t k = 0; k < 3; ++k) {
        const float d = e[(size_t(y) * w + x) * 3 + k];
        most = std::max(most, std::fabs(d)), sum += double(d) * d;
        const auto at = [&](int px, int py) { return s[(size_t(py) * (size_t(w) + 1) + size_t(px)) * 3 + k]; };
        const double q = d - (at(x1, y1) - at(x0, y1) - at(x1, y0) + at(x0, y0)) / ((x1 - x0) * (y1 - y0));
        fine += q * q;
      }
      over8 += most > 8, over24 += most > 24, ++bins[size_t(std::min(most, 255.f))];
    }
  size_t left = n / 100, p99 = 255;
  while (p99 && left >= bins[p99]) left -= bins[p99--];
  std::cout << row << ",\"arm\":\"" << name << "\",\"moving\":" << n << ",\"rms\":" << std::sqrt(sum / (3. * double(std::max<size_t>(n, 1))))
            << ",\"fine\":" << std::sqrt(fine / (3. * double(std::max<size_t>(n, 1)))) << ",\"p99\":" << p99 << ",\"over8\":" << 100. * double(over8) / double(std::max<size_t>(n, 1))
            << ",\"over24\":" << 100. * double(over24) / double(std::max<size_t>(n, 1)) << "}" << std::endl;
}
void add(Image& sum, const Image& v) { for (size_t i = 0; i < sum.v.size(); ++i) sum.v[i] += v.v[i]; }
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 9) throw std::invalid_argument("usage: PACKAGE WIDTH HEIGHT THREADS TAPS SHUTTER(0.5|1) OUT_PREFIX FRAME...");
  load_agx();
  World world;
  ir::Diagnostics diag;
  world.opened = scene::OpenedScene::open_file(argv[1], diag);
  if (!world.opened) throw std::runtime_error("cannot open the package");
  world.w = std::atoi(argv[2]), world.h = std::atoi(argv[3]), g_threads = std::atoi(argv[4]);
  const int taps = std::atoi(argv[5]), span = std::atof(argv[6]) == 1 ? kSteps : kSteps / 2;
  const std::string prefix = argv[7];
  const Renderer renderer(world);
  for (int arg = 8; arg < argc; ++arg) {
    const int frame = std::atoi(argv[arg]);
    const auto began = std::chrono::steady_clock::now();
    world.frame(frame);
    const std::string path = prefix + std::to_string(frame) + "-", row = "{\"frame\":" + std::to_string(frame);
    const auto end = [&](int i) { return std::min(i, kSteps - 1); };
    View v;
    const auto plain = [&](int n, bool centred) {
      Image sum;
      sum.reset(world.w, world.h, 7);
      for (int j = 0; j < n; ++j) {
        const int i = centred ? (2 * j + 1) * span / (2 * n) : j * span / n;
        renderer.draw(i, i, i, v), add(sum, v.all);
      }
      return finish(sum, float(n));
    };
    write(plain(1, false), path + "step1.ppm");
    const Codes truth = plain(128, true), still = plain(1, true);
    write(truth, path + "truth.ppm");
    std::vector<uint8_t> moving(size_t(world.w) * world.h);
    for (size_t p = 0; p < moving.size(); ++p)
      for (size_t k = 0; k < 3; ++k) moving[p] |= std::fabs(truth.v[p * 3 + k] - still.v[p * 3 + k]) > 1;
    const auto arm = [&](const std::string& name, const Codes& c) { score(name, c, truth, moving, row), write(c, path + name + ".ppm"); };
    for (int n : {4, 8, 16, 32}) arm("steps" + std::to_string(n), plain(n, true));
    for (int K : {1, 2, 4}) {
      std::vector<View> views(static_cast<size_t>(K));
      float longest = 0;
      bool glass = false;
      for (int k = 0; k < K; ++k) {
        auto& q = views[size_t(k)];
        renderer.draw((2 * k + 1) * span / (2 * K), k * span / K, end((k + 1) * span / K), q);
        glass |= q.has_glass;
        for (const auto* m : {&q.front, &q.glassy}) for (const auto& s : *m) longest = std::max(longest, std::sqrt(s.vx * s.vx + s.vy * s.vy));
      }
      const int reach = int(std::ceil(longest * .5f));
      std::cout << row << ",\"views\":" << K << ",\"longest_px\":" << longest << "}" << std::endl;
      const std::string tag = std::to_string(K);
      const auto join = [&](Image& solid, const Image& layer) {  // the transparent layer over what lies behind it
        for (size_t p = 0; p < size_t(world.w) * world.h; ++p) {
          const float* g = &layer.v[p * 4];
          float* s = &solid.v[p * 7];
          for (int q = 0; q < 7; ++q) s[q] *= 1 - g[3] / float(K);
          for (int q = 0; q < 3; ++q) s[4 + q] += g[q];
          s[3] += g[3];
        }
      };
      Image a;
      const auto fresh = [&](int n) { a.reset(world.w, world.h, n); };
      // Everything as one picture, moving as the solid surface does; with glass also as the glass does.
      fresh(7);
      for (int k = 0; k < K; ++k) Blur(views[size_t(k)].all, views[size_t(k)].front, reach).gather(taps, k, a);
      arm("gather" + tag, finish(a, float(K)));
      fresh(7), trace(views, false, true, taps, reach, a, true);
      arm("trace" + tag, finish(a, float(K)));
      if (!glass) continue;
      std::vector<std::vector<Motion>> nearest(static_cast<size_t>(K));
      for (int k = 0; k < K; ++k) {
        nearest[size_t(k)] = views[size_t(k)].front;
        for (size_t p = 0; p < nearest[size_t(k)].size(); ++p)
          if (views[size_t(k)].glassy[p].near != kFar) nearest[size_t(k)][p] = views[size_t(k)].glassy[p];
      }
      fresh(7);
      for (int k = 0; k < K; ++k) Blur(views[size_t(k)].all, nearest[size_t(k)], reach).gather(taps, k, a);
      arm("gather" + tag + "-near", finish(a, float(K)));
      Image layer;
      fresh(7), layer.reset(world.w, world.h, 4);
      for (int k = 0; k < K; ++k)
        Blur(views[size_t(k)].solid, views[size_t(k)].front, reach).gather(taps, k, a), Blur(views[size_t(k)].glass, views[size_t(k)].glassy, reach).gather(taps, k, layer);
      join(a, layer), arm("gather" + tag + "-two", finish(a, float(K)));
      fresh(7), layer.reset(world.w, world.h, 4);
      trace(views, false, false, taps, reach, a, true), trace(views, true, false, taps, reach, layer, true);
      join(a, layer), arm("trace" + tag + "-two", finish(a, float(K)));
    }
    std::cerr << "frame " << frame << ": " << std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count() << " s\n";
  }
} catch (const std::exception& e) {
  std::cerr << "motion-blur: " << e.what() << '\n';
  return 1;
}
