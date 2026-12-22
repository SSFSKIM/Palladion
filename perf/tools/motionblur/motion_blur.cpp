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
  Image second;                  // the solid surfaces less each pixel's nearest object: only where asked for
  std::vector<Motion> behind;    // and their motion
  Image samples;                 // everything, each 3D sample apart: only where asked for
  std::vector<Motion> front;     // the nearest solid surface
  std::vector<Motion> glassy;    // the nearest transparent one, kFar where there is none
  bool has_glass = false;
  float at = 0, from = 0, to = 1;  // of the shutter: the view's instant, and the interval of its motion, which it stands for
  float past(float t) const { return (t - at) / (to - from); }  // in intervals, from the view's instant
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
  void draw(int i, int a, int b, View& out, bool samples = false, bool second = false) const {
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
    if (samples) out.samples.reset(W.w, W.h, 28);
    out.second.reset(second ? W.w : 0, W.h, 7), out.behind.assign(second ? size_t(W.w) * W.h : 0, {});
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
      if (second) {
        std::vector<int32_t> object(size_t(W.w) * rows, -1);
        for (size_t p = 0; p < object.size(); ++p)
          if (const int32_t t = id[p][size_t(std::max_element(z[p].begin(), z[p].end()) - z[p].begin())]; t >= 0) object[p] = int32_t(tris[size_t(t)].draw);
        std::vector<std::array<float, 4>> z2(object.size(), {kFar, kFar, kFar, kFar});
        std::vector<std::array<int32_t, 4>> id2(object.size(), {-1, -1, -1, -1});
        for (uint32_t t : solid[size_t(r)])
          cover(tris[t], y0, rows, [&](int x, int y, int s, float n) {
            const size_t p = size_t(y - y0) * W.w + x;
            if (int32_t(tris[t].draw) != object[p] && n > z2[p][size_t(s)]) z2[p][size_t(s)] = n, id2[p][size_t(s)] = int32_t(t);
          });
        for (int y = y0; y < y0 + rows; ++y)
          for (int x = 0; x < W.w; ++x) {
            const size_t p = size_t(y - y0) * W.w + x;
            const V3 eye = lens.perspective ? unit(world.vector(lens.back(x + .5, y + .5, 1)) * -1) : back_axis;
            float sample[4][7]{};
            for (size_t s = 0; s < 4; ++s) {
              if (id2[p][s] < 0) std::copy_n(ground, 3, sample[s]);
              else put(sample[s], shade(tris[size_t(id2[p][s])], eye), 1);
            }
            mean(sample, out.second.at(x, y));
            const size_t nearest = size_t(std::max_element(z2[p].begin(), z2[p].end()) - z2[p].begin());
            if (id2[p][nearest] >= 0) out.behind[size_t(y) * W.w + x] = motion(tris[size_t(id2[p][nearest])], x, y, z2[p][nearest], lens, ends, to_ends);
          }
      }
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
          if (samples) std::copy_n(&sample[0][0], 28, out.samples.at(x, y));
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

// ------------------------------------------------------------------ two ways to blur a view along its motion
float g_soft = .02f;  // two surfaces nearer to each other than this part of their distance count as one
void sample(const Image& c, float x, float y, float* out, float w = 1) {  // bilinear; x, y with pixel centres at .5
  x = std::clamp(x - .5f, 0.f, float(c.w - 1)), y = std::clamp(y - .5f, 0.f, float(c.h - 1));
  const int x0 = int(x), y0 = int(y), x1 = std::min(x0 + 1, c.w - 1), y1 = std::min(y0 + 1, c.h - 1);
  const float fx = x - x0, fy = y - y0;
  const float *a = c.at(x0, y0), *b = c.at(x1, y0), *d = c.at(x0, y1), *e = c.at(x1, y1);
  for (int k = 0; k < c.n; ++k) out[k] += w * ((a[k] * (1 - fx) + b[k] * fx) * (1 - fy) + (d[k] * (1 - fx) + e[k] * fx) * fy);
}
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
          sample(c, std::floor(sx) + .5f, std::floor(sy) + .5f, sum.data(), w);
        }
        for (int k = 0; k < c.n; ++k) o[k] += sum[size_t(k)] / total;
      }
    });
  }
};

// The lookup. A pixel's light at a sub-instant of the shutter is that of the surface which is there then: the pixel `q`
// of a view with q + f * v(q) = x, the nearest such surface first. The motions worth trying are listed per tile.
constexpr int kTile = 16;
struct Knobs {
  float apart = 2.5f;     // px of the longest motion between two sub-instants
  int most = 4;           // motions a tile lists
  float tolerance = 1;    // px: motions nearer than this to one another are one
  float jitter = 0;       // of a sub-instant, from pixel to pixel: 0 to 1 of the distance between two
  int least = 4;          // sub-instants, where a motion is as many px long
  int ends = 1;           // views at the shutter's ends and evenly between, or 0: in the middle of equal parts
} g_knobs;
std::vector<int> g_arms{1, 2, 4, 8, 16, 32};
struct List {
  int n = 0;
  float v[8][2]{};
  float longest = 0;
};
struct Reads {
  uint64_t motion = 0, colour = 0;
  uint64_t copied = 0, straight = 0, searched = 0;  // pixels, once per view, by what their tile needs
  uint64_t looks = 0, hidden = 0, guessed = 0;      // searches; those the view itself did not answer; those that no view did
};
struct Field {
  const Image* c = nullptr;
  std::vector<Motion> m;
  int tw = 0, th = 0;
  std::vector<List> near, far;  // the motions that reach a tile within the view's own interval, and within the shutter
  std::vector<uint8_t> alike;    // every surface a tile's lookups in the view's own interval can meet has one motion
  std::vector<uint8_t> reached;  // by a surface of this layer, within the shutter

  // `m`: the layer's surfaces, and `behind` where it has none.
  Field(const View& view, const Image& c, const std::vector<Motion>& layer, const std::vector<Motion>* behind) : c(&c), m(layer), tw((c.w + kTile - 1) / kTile), th((c.h + kTile - 1) / kTile) {
    const size_t tiles = size_t(tw) * th;
    std::vector<std::vector<std::array<float, 2>>> own(tiles), glass(tiles);
    parallel(int(tiles), [&](int t) {
      const int x0 = t % tw * kTile, y0 = t / tw * kTile;
      std::vector<std::array<float, 2>> all, here;
      for (int y = y0; y < std::min(y0 + kTile, c.h); ++y)
        for (int x = x0; x < std::min(x0 + kTile, c.w); ++x) {
          Motion& q = m[size_t(y) * c.w + x];
          if (q.near != kFar) here.push_back({q.vx, q.vy});
          else if (behind) q = (*behind)[size_t(y) * c.w + x];
          all.push_back({q.vx, q.vy});
        }
      own[size_t(t)] = distinct(all), glass[size_t(t)] = distinct(here);
    });
    near.resize(tiles), far.resize(tiles), alike.assign(tiles, 0), reached.assign(tiles, 0);
    for (const bool whole : {false, true}) {
      const float f0 = view.past(whole ? 0 : view.from), f1 = view.past(whole ? 1 : view.to);
      std::vector<std::vector<std::array<float, 2>>> in(tiles);
      for (int t = 0; t < int(tiles); ++t) {
        for (const auto& v : own[size_t(t)]) sweep(t, v, f0, f1, [&](int u) { in[size_t(u)].push_back(v); });
        if (whole) for (const auto& v : glass[size_t(t)]) sweep(t, v, f0, f1, [&](int u) { reached[size_t(u)] = 1; });
      }
      parallel(int(tiles), [&](int t) {
        List& l = (whole ? far : near)[size_t(t)];
        for (const auto& v : distinct(in[size_t(t)])) l.v[l.n][0] = v[0], l.v[l.n][1] = v[1], ++l.n;
        for (const auto& v : in[size_t(t)]) l.longest = std::max(l.longest, std::hypot(v[0], v[1]));
      });
    }
    parallel(int(tiles), [&](int t) {
      const List& l = near[size_t(t)];
      if (l.n != 1) return;
      bool same = true;
      const std::array<float, 2> back{-l.v[0][0], -l.v[0][1]};
      sweep(t, back, view.past(view.from), view.past(view.to), [&](int u) {
        for (const auto& v : own[size_t(u)]) same &= std::hypot(v[0] - l.v[0][0], v[1] - l.v[0][1]) <= g_knobs.tolerance;
      });
      alike[size_t(t)] = same;
    });
  }
  size_t tile(int x, int y) const { return size_t(y / kTile) * tw + x / kTile; }

  // The longest, then each time the one farthest from those taken.
  static std::vector<std::array<float, 2>> distinct(const std::vector<std::array<float, 2>>& in) {
    std::vector<std::array<float, 2>> out;
    if (in.empty()) return out;
    std::vector<float> d(in.size(), 1e30f);
    size_t best = 0;
    for (size_t i = 0; i < in.size(); ++i) if (std::hypot(in[i][0], in[i][1]) > std::hypot(in[best][0], in[best][1])) best = i;
    while (int(out.size()) < g_knobs.most) {
      out.push_back(in[best]);
      size_t next = 0;
      for (size_t i = 0; i < in.size(); ++i) {
        d[i] = std::min(d[i], std::hypot(in[i][0] - in[best][0], in[i][1] - in[best][1]));
        if (d[i] > d[next]) next = i;
      }
      if (d[next] <= g_knobs.tolerance) break;
      best = next;
    }
    return out;
  }
  template <class Take>
  void sweep(int t, std::array<float, 2> v, float f0, float f1, Take&& take) const {  // the tiles that tile t meets, moving from f0 * v to f1 * v
    const float x = float(t % tw), y = float(t / tw), dx = v[0] / kTile, dy = v[1] / kTile;
    const int steps = 1 + int((f1 - f0) * std::max(std::fabs(dx), std::fabs(dy)));
    int last = -1;
    for (int i = 0; i <= steps; ++i) {
      const float f = f0 + (f1 - f0) * i / steps, px = x + dx * f, py = y + dy * f;
      for (int v0 = int(std::floor(py + .01f)); v0 <= int(std::floor(py + .99f)); ++v0)
        for (int u0 = int(std::floor(px + .01f)); u0 <= int(std::floor(px + .99f)); ++u0) {
          const int u = v0 * tw + u0;
          if (u0 >= 0 && v0 >= 0 && u0 < tw && v0 < th && u != last) take(u), last = u;
        }
    }
  }
  const Motion& motion(float x, float y) const {
    return m[size_t(std::clamp(int(std::floor(y)), 0, c->h - 1)) * c->w + size_t(std::clamp(int(std::floor(x)), 0, c->w - 1))];
  }

  struct Hit {
    float x, y, near;
  };
  // What is at (x, y) when `f` intervals have gone since the view's instant. `v` holds
  // the motions to start from, and is left with those found. False: the view hides it, or has it outside the picture.
  bool look(float x, float y, float f, const List& listed, List& v, Hit& hit, Reads& reads) const {
    bool found = false;
    float seen[8][2];
    int n = 0;
    for (int g = 0; g < v.n; ++g) {
      float qx = x - f * v.v[g][0], qy = y - f * v.v[g][1];
      for (int i = 0; i < 4; ++i) {
        bool known = false;
        for (int j = 0; j < n; ++j) known |= std::max(std::fabs(seen[j][0] - qx), std::fabs(seen[j][1] - qy)) < .75f;
        if (known) break;
        const Motion& q = motion(qx, qy);
        ++reads.motion;
        const float rx = x - f * q.vx, ry = y - f * q.vy;
        if (std::max(std::fabs(rx - qx), std::fabs(ry - qy)) < .75f) {
          seen[n][0] = rx, seen[n][1] = ry, ++n;
          int nearest = g;  // of those listed, to the motion found: another one's surface is no start for this one
          const auto off = [&](int j) { return std::hypot(q.vx - listed.v[j][0], q.vy - listed.v[j][1]); };
          for (int j = 0; j < listed.n; ++j) if (off(j) < off(nearest)) nearest = j;
          v.v[nearest][0] = q.vx, v.v[nearest][1] = q.vy;
          if (rx >= 0 && ry >= 0 && rx < c->w && ry < c->h && (!found || q.near > hit.near)) found = true, hit = {rx, ry, q.near};
          break;
        }
        qx = rx, qy = ry;
      }
    }
    return found;
  }
};

struct Cost {  // of a tile, both kinds of read, per pixel; and the whole picture's counts
  std::vector<float> motion, colour;
  Reads sum;
};
// Gives `sink(x, y, view, t, share, light)` each pixel's light at each of its sub-instants, in time's order. `overlay`: how
// far, in px over the shutter, an overlay moves in a tile, which then needs its sub-instants as well.
template <class Sink>
void trace(const std::vector<View>& views, Cost& cost, bool neighbours, const std::vector<float>& overlay, Sink&& sink) {
  std::vector<Field> solid, glass;
  std::unique_ptr<Field> second;  // view 0's
  bool any = false;
  for (const auto& v : views) any |= v.has_glass;
  for (const auto& v : views) {
    solid.emplace_back(v, v.solid, v.front, nullptr);
    if (any) glass.emplace_back(v, v.glass, v.glassy, &v.front);
  }
  if (views[0].second.w) second = std::make_unique<Field>(views[0], views[0].second, views[0].behind, nullptr);
  const int w = views[0].solid.w, h = views[0].solid.h, tw = solid[0].tw, th = solid[0].th;
  std::vector<std::vector<size_t>> by_time(views.size());  // the other views, the nearest in time first
  for (size_t k = 0; k < views.size(); ++k) {
    for (size_t j = 0; j < views.size(); ++j) if (j != k) by_time[k].push_back(j);
    std::ranges::sort(by_time[k], [&](size_t i, size_t j) { return std::fabs(views[i].at - views[k].at) < std::fabs(views[j].at - views[k].at); });
  }
  std::vector<Reads> spent(size_t(tw) * th);
  parallel(th, [&](int row) {
    for (int y = row * kTile; y < std::min((row + 1) * kTile, h); ++y)
      for (int x = 0; x < w; ++x) {
        const size_t t = solid[0].tile(x, y);
        Reads& reads = spent[t];
        const float X = x + .5f, Y = y + .5f;
        // The layer's place at t of the shutter, in view k: where it is seen, else beside what hides it.
        const auto place = [&](const std::vector<Field>& a, size_t k, float t01, List& own, const Motion& here, const Field* last, const Image*& from) {
          const float f = views[k].past(t01);
          Field::Hit hit{X, Y, kFar};
          from = a[k].c;
          if (a[k].alike[t]) {
            hit.x = X - f * here.vx, hit.y = Y - f * here.vy, hit.near = here.near;
            if (hit.x >= 0 && hit.y >= 0 && hit.x < w && hit.y < h) return hit;
          } else {
            ++reads.looks;
            if (a[k].look(X, Y, f, a[k].near[t], own, hit, reads)) return hit;
            ++reads.hidden;
          }
          if (neighbours)
            for (size_t j : by_time[k]) {
              List l = a[j].far[t];
              if (a[j].look(X, Y, views[j].past(t01), a[j].far[t], l, hit, reads)) { from = a[j].c; return hit; }
            }
          // Hidden in every view. Beside the object that hides it here: more of that object, which is turning, or what lies
          // behind it, which the second layer then has at the place itself.
          const float bx = X - f * here.vx, by = Y - f * here.vy;
          const Motion& beside = a[k].motion(bx, by);
          ++reads.motion;
          if (last && Blur::behind(beside.near, here.near) > 0.999f) {
            List l = last->far[t];
            if (last->look(X, Y, views[0].past(t01), last->far[t], l, hit, reads)) { from = last->c; return hit; }
          }
          ++reads.guessed;
          hit = {bx, by, beside.near};
          return hit;
        };
        for (size_t k = 0; k < views.size(); ++k) {
          const bool see = any && [&] { for (const auto& g : glass) if (g.reached[t]) return true; return false; }();
          const float share = views[k].to - views[k].from;
          const float longest = std::max({solid[k].near[t].longest, see ? glass[k].near[t].longest : 0, overlay.empty() ? 0 : overlay[t] * share});
          if (longest < 1) {
            sink(x, y, k, (views[k].from + views[k].to) / 2, share, views[k].all.at(x, y));
            reads.colour += 1 + see, ++reads.copied;
            continue;
          }
          const int n = std::max(int(std::ceil(longest / g_knobs.apart)), std::min(int(std::ceil(longest)), g_knobs.least));
          const float jitter = .5f + g_knobs.jitter * (Blur::noise(x, y, int(k)) - .5f);
          List ls = solid[k].near[t], lg = see ? glass[k].near[t] : List{};
          const Motion &hs = solid[k].motion(X, Y), &hg = see ? glass[k].motion(X, Y) : hs;
          reads.motion += 1 + see;
          ++(solid[k].alike[t] && (!see || glass[k].alike[t]) ? reads.straight : reads.searched);
          for (int i = 0; i < n; ++i) {
            const float f = views[k].from + share * (i + jitter) / n;
            const Image* from;
            const auto at = place(solid, k, f, ls, hs, second.get(), from);
            float c[7]{}, g[4]{};
            sample(*from, at.x, at.y, c), ++reads.colour;
            if (see) {
              const auto on = place(glass, k, f, lg, hg, nullptr, from);
              if (on.near >= at.near) sample(*from, on.x, on.y, g), ++reads.colour;
            }
            for (int q = 0; q < 7; ++q) c[q] = c[q] * (1 - g[3]) + (q > 3 ? g[q - 4] : q == 3 ? g[3] : 0);
            sink(x, y, k, f, share / n, c);
          }
        }
      }
  });
  cost = {};
  for (int t = 0; t < tw * th; ++t) {
    const Reads& q = spent[size_t(t)];
    cost.sum.copied += q.copied, cost.sum.straight += q.straight, cost.sum.searched += q.searched, cost.sum.looks += q.looks, cost.sum.hidden += q.hidden, cost.sum.guessed += q.guessed;
    const int px = (std::min((t % tw + 1) * kTile, w) - t % tw * kTile) * (std::min((t / tw + 1) * kTile, h) - t / tw * kTile);
    cost.motion.push_back(float(spent[size_t(t)].motion) / px), cost.colour.push_back(float(spent[size_t(t)].colour) / px);
  }
}
Image trace(const std::vector<View>& views, Cost& cost, bool neighbours) {
  Image out;
  out.reset(views[0].solid.w, views[0].solid.h, 7);
  trace(views, cost, neighbours, {}, [&](int x, int y, size_t, float, float share, const float* c) {
    float* o = out.at(x, y);
    for (int q = 0; q < 7; ++q) o[q] += c[q] * share;
  });
  return out;
}
void report(const std::string& name, const Cost& c, const std::string& row) {
  std::vector<float> all;
  double motion = 0, colour = 0;
  for (size_t i = 0; i < c.motion.size(); ++i) all.push_back(c.motion[i] + c.colour[i]), motion += c.motion[i], colour += c.colour[i];
  std::ranges::sort(all);
  const auto at = [&](double q) { return all[size_t(q * double(all.size() - 1))]; };
  const Reads& s = c.sum;
  const double px = double(s.copied + s.straight + s.searched), looks = double(std::max<uint64_t>(s.looks, 1));
  std::cout << row << ",\"cost\":\"" << name << "\",\"kinds\":[" << double(s.copied) / px << ',' << double(s.straight) / px << ',' << double(s.searched) / px
            << "],\"hidden\":" << double(s.hidden) / looks << ",\"guessed\":" << double(s.guessed) / looks << ",\"motion\":" << motion / double(all.size()) << ",\"colour\":" << colour / double(all.size()) << ",\"tiles\":["
            << at(.1) << ',' << at(.25) << ',' << at(.5) << ',' << at(.75) << ',' << at(.9) << ',' << at(.99) << ',' << at(1) << "]}" << std::endl;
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
// ------------------------------------------------------------------ a label that travels with an object
struct State {  // of the overlay at a pixel: encoded premultiplied colour, alpha, and alpha at each 3D sample
  float o[3]{}, a = 0, b[4]{};
  bool operator==(const State&) const = default;
};
struct Label {  // flat boxes about a point: the upper part ends at that point, the lower one goes on past it
  std::vector<std::array<float, 2>> at;  // per instant, px
  struct Box { float x0, y0, x1, y1, tone; };
  static constexpr Box kBoxes[] = {{-70, -24, 0, 0, .95f}, {-70, 0, 40, 24, .95f}, {-62, -16, -12, -10, .1f}, {-62, -4, -20, 2, .1f}, {-62, 9, 30, 15, .1f}};
  State state(int x, int y, float t) const {
    const float i = std::clamp(t, 0.f, 1.f) * float(at.size() - 1), u = i - std::floor(i);
    const auto &p = at[size_t(i)], &q = at[std::min(size_t(i) + 1, at.size() - 1)];
    const float X = x - (p[0] + (q[0] - p[0]) * u), Y = y - (p[1] + (q[1] - p[1]) * u);
    State s;
    const auto span = [](float lo, float hi, float at) { return std::max(0.f, std::min(hi, at + 1) - std::max(lo, at)); };
    for (const Box& b : kBoxes) {
      const float c = span(b.x0, b.x1, X) * span(b.y0, b.y1, Y);
      if (b.tone > .5f) {
        s.a += c;
        for (float& o : s.o) o += b.tone * c;
        for (int k = 0; k < 4; ++k) if (const double u0 = X + kAt[k][0], v0 = Y + kAt[k][1]; u0 >= b.x0 && u0 < b.x1 && v0 >= b.y0 && v0 < b.y1) s.b[k] = 1;
      } else {
        for (float& o : s.o) o += (b.tone - .95f) * c;
      }
    }
    return s;
  }
};
// The engine's resolve: light adds up while the overlay's state holds, and is tone-mapped and composited when it changes.
struct Composer {
  int w, h;
  struct Pixel { float light[7]{}, weight = 0, out[3]{}; State s; };
  std::vector<Pixel> px;
  Composer(int w, int h) : w(w), h(h), px(size_t(w) * h) {}
  static void flush(Pixel& p) {
    if (p.weight <= 0) return;
    V3 b{p.light[0] / p.weight, p.light[1] / p.weight, p.light[2] / p.weight};
    if (p.light[3] > 1e-6f) b = b + agx({p.light[4] / p.light[3], p.light[5] / p.light[3], p.light[6] / p.light[3]}) * (p.light[3] / p.weight);
    const double in[3] = {b.x, b.y, b.z};
    for (int k = 0; k < 3; ++k) p.out[k] += p.weight * float(p.s.a <= 0 ? in[k] : decode(p.s.o[k] + (1 - p.s.a) * encode(std::clamp(in[k], 0., 1.))));
    p.weight = 0, std::fill_n(p.light, 7, 0.f);
  }
  // `samples`: the pixel's four, for the overlay's link to each of them; else `light`, their mean.
  void add(int x, int y, const State& s, float weight, const float* light, const float* samples = nullptr) {
    Pixel& p = px[size_t(y) * w + x];
    if (!(s == p.s)) flush(p), p.s = s;
    float own[7]{};
    if (const float open = 4 - s.b[0] - s.b[1] - s.b[2] - s.b[3]; samples && s.a > 0 && open > 0 && open < 4) {
      for (int k = 0; k < 4; ++k) for (int q = 0; q < 7; ++q) own[q] += samples[k * 7 + q] * (1 - s.b[k]) / open;
      light = own;
    }
    for (int q = 0; q < 7; ++q) p.light[q] += light[q] * weight;
    p.weight += weight;
  }
  Codes finish() {
    Codes c{w, h, std::vector<float>(px.size() * 3)};
    parallel(h, [&](int y) {
      for (size_t i = size_t(y) * w; i < (size_t(y) + 1) * w; ++i) {
        flush(px[i]);
        for (size_t k = 0; k < 3; ++k) c.v[i * 3 + k] = float(255 * encode(std::clamp(double(px[i].out[k]), 0., 1.)));
      }
    });
    return c;
  }
};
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
// A label pinned to the right edge of draw `draw`: what the lookup and the plain steps make of it.
void labels(const World& world, const Renderer& renderer, size_t draw, int span, const std::string& path, const std::string& row) {
  const int w = world.w, h = world.h;
  Label label;
  float travel = 0;
  for (int i = 0; i <= span; ++i) {
    const auto& cam = world.camera(std::min(i, kSteps - 1));
    const Lens lens(cam, w, h);
    const M4 m = of(cam.view_from_world) * world.model(draw, std::min(i, kSteps - 1));
    float right = -1e9f;
    for (const V3& p : world.of_draw[draw]->points) right = std::max(right, float(lens.px(m.point(p)).x));
    label.at.push_back({right, float(lens.px(m.point({0, 0, 0})).y)});
  }
  for (const auto& p : label.at) travel = std::max(travel, std::hypot(p[0] - label.at[0][0], p[1] - label.at[0][1]));
  const auto rows = [&](const auto& f) { parallel(h, [&](int y) { for (int x = 0; x < w; ++x) f(x, y); }); };
  View v;
  std::vector<uint8_t> under(size_t(w) * h);
  const auto plain = [&](int n, bool samples) {
    Composer c(w, h);
    for (int j = 0; j < n; ++j) {
      const float t = (j + .5f) / n;
      renderer.draw((2 * j + 1) * span / (2 * n), 0, 0, v, samples);
      rows([&](int x, int y) {
        const State s = label.state(x, y, t);
        if (n > 64 && s.a > 0) under[size_t(y) * w + x] = 1;
        c.add(x, y, s, 1.f / n, v.all.at(x, y), samples ? v.samples.at(x, y) : nullptr);
      });
    }
    return c.finish();
  };
  const Codes truth = plain(128, true);
  write(truth, path + "label-truth.ppm");
  const auto arm = [&](const std::string& name, const Codes& c) { score("label-" + name, c, truth, under, row), write(c, path + "label-" + name + ".ppm"); };
  arm("truth-by-pixel", plain(128, false));
  for (int n : {8, 32}) arm("steps" + std::to_string(n), plain(n, true));
  const int K = 2;
  std::vector<View> views(K);
  for (int k = 0; k < K; ++k) {
    auto& q = views[size_t(k)];
    renderer.draw((2 * k + 1) * span / (2 * K), k * span / K, std::min((k + 1) * span / K, kSteps - 1), q);
    q.at = (k + .5f) / K, q.from = float(k) / K, q.to = float(k + 1) / K;
  }
  std::vector<float> moves(size_t((w + kTile - 1) / kTile) * ((h + kTile - 1) / kTile), 0);
  for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (under[size_t(y) * w + x]) moves[size_t(y / kTile) * ((w + kTile - 1) / kTile) + x / kTile] = travel;
  Cost cost;
  const auto traced = [&](const auto& when) {
    Composer c(w, h);
    trace(views, cost, true, moves, [&](int x, int y, size_t k, float t, float share, const float* light) { c.add(x, y, label.state(x, y, when(k, t)), share, light); });
    return c.finish();
  };
  arm("trace2", traced([](size_t, float t) { return t; }));  // the label as it is at each sub-instant
  arm("trace2-8-states", traced([](size_t, float t) { return (std::floor(t * 8) + .5f) / 8; }));  // as it is at 8 steps
  arm("trace2-2-states", traced([&](size_t k, float) { return views[k].at; }));  // as it is in the views
  // The usual order: each view blurred first, then 32 states of the label over the two blurred pictures.
  std::vector<Image> blurred(K);
  for (auto& b : blurred) b.reset(w, h, 7);
  trace(views, cost, true, moves, [&](int x, int y, size_t k, float, float share, const float* light) { for (int q = 0; q < 7; ++q) blurred[k].at(x, y)[q] += light[q] * share * K; });
  Composer c(w, h);
  for (int j = 0; j < 32; ++j) rows([&](int x, int y) { c.add(x, y, label.state(x, y, (j + .5f) / 32), 1.f / 32, blurred[size_t(j * K / 32)].at(x, y)); });
  arm("blurred2-32-states", c.finish());
}
// A still white overlay (`mask`: per pixel its area's coverage, 0 to 255, then 0 or 1 at each 3D sample). What becomes of its
// edges where it is laid over the pixel's mean, as over a looked-up picture, and not over the samples that it leaves open.
void still_overlay(const Renderer& renderer, const World& world, const char* mask, int span, const std::string& path, const std::string& row) {
  const int w = world.w, h = world.h;
  std::vector<uint8_t> ink(size_t(w) * h * 5);
  if (!std::ifstream(mask, std::ios::binary).read(reinterpret_cast<char*>(ink.data()), std::streamsize(ink.size()))) throw std::runtime_error("the mask has another size");
  const auto state = [&](int x, int y) {
    const uint8_t* i = &ink[(size_t(y) * w + x) * 5];
    State s;
    s.a = float(i[0]) / 255;
    std::fill_n(s.o, 3, .95f * s.a);
    for (int k = 0; k < 4; ++k) s.b[k] = i[k + 1];
    return s;
  };
  const auto rows = [&](const auto& f) { parallel(h, [&](int y) { for (int x = 0; x < w; ++x) f(x, y); }); };
  View v;
  const auto plain = [&](int n, Composer& by_sample, Composer* by_pixel) {
    for (int j = 0; j < n; ++j) {
      renderer.draw((2 * j + 1) * span / (2 * n), 0, 0, v, true);
      rows([&](int x, int y) {
        by_sample.add(x, y, state(x, y), 1.f / n, v.all.at(x, y), v.samples.at(x, y));
        if (by_pixel) by_pixel->add(x, y, state(x, y), 1.f / n, v.all.at(x, y));
      });
    }
  };
  Composer reference(w, h), kept(w, h), meant(w, h), looked(w, h), mixed(w, h);
  plain(64, reference, nullptr), plain(8, kept, &meant);
  std::vector<View> views(2);
  for (int k = 0; k < 2; ++k) {
    auto& q = views[size_t(k)];
    renderer.draw((2 * k + 1) * span / 4, k * span / 2, std::min((k + 1) * span / 2, kSteps - 1), q, true);
    q.at = (k + .5f) / 2, q.from = float(k) / 2, q.to = float(k + 1) / 2;
  }
  Cost cost;
  trace(views, cost, true, {}, [&](int x, int y, size_t k, float, float share, const float* light) {
    looked.add(x, y, state(x, y), share, light);
    // A pixel that is copied still has its samples.
    mixed.add(x, y, state(x, y), share, light, light == views[k].all.at(x, y) ? views[k].samples.at(x, y) : nullptr);
  });
  const Codes truth = reference.finish(), today = kept.finish();
  std::vector<uint8_t> edge(size_t(w) * h);
  for (size_t p = 0; p < edge.size(); ++p) edge[p] = ink[p * 5] > 0 && ink[p * 5] < 255;
  write(truth, path + "ink-steps64.ppm"), write(today, path + "ink-steps8.ppm");
  score("steps8 from steps64", today, truth, edge, row);
  for (const auto& [name, c] : {std::pair{"steps8-mean", &meant}, {"lookup", &looked}, {"lookup-copies-kept", &mixed}}) {
    const Codes made = c->finish();
    write(made, path + "ink-" + name + ".ppm");
    if (c == &meant) score(std::string(name) + " from steps8", made, today, edge, row);
    score(std::string(name) + " from steps64", made, truth, edge, row);
  }
}
// What the GPU's pass is timed on (tests/shutter_lookup.cpp reads it, and says the layout): the views as an engine would
// store them, then this program's picture and its reads. In rows, nothing padded.
void dump(const std::vector<View>& views, const Codes& picture, const Cost& cost, const std::string& path) {
  std::ofstream out(path, std::ios::binary);
  const auto put = [&](const auto& v) { out.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * sizeof v[0])); };
  const size_t n = size_t(picture.w) * picture.h;
  bool glass = false;
  for (const auto& v : views) glass |= v.has_glass;
  put(std::array<uint32_t, 6>{0x4c425348u, uint32_t(picture.w), uint32_t(picture.h), uint32_t(views.size()), glass, uint32_t(cost.motion.size())});
  put(std::array<float, 4>{g_knobs.apart, float(g_knobs.most), g_knobs.tolerance, float(g_knobs.least)});
  std::vector<_Float16> half;
  std::vector<float> near(n);
  const auto image = [&](const Image& i, int first, int count, auto&& last) {
    half.resize(n * 4);
    for (size_t p = 0; p < n; ++p) {
      for (int k = 0; k < count; ++k) half[p * 4 + size_t(k)] = _Float16(i.v[p * size_t(i.n) + size_t(first + k)]);
      if (count < 4) half[p * 4 + 3] = _Float16(last);
    }
    put(half);
  };
  const auto motion = [&](const std::vector<Motion>& m) {
    half.resize(n * 2);
    for (size_t p = 0; p < n; ++p) half[p * 2] = _Float16(m[p].vx), half[p * 2 + 1] = _Float16(m[p].vy), near[p] = m[p].near;
    put(half), put(near);
  };
  for (const auto& v : views) {
    put(std::array<float, 3>{v.at, v.from, v.to});
    image(v.solid, 0, 4, 0), image(v.solid, 4, 3, 1), motion(v.front);
    if (glass) image(v.glass, 0, 4, 0), motion(v.glassy);
  }
  put(picture.v), put(cost.motion), put(cost.colour);
  if (!out.flush()) throw std::runtime_error("cannot write " + path);
}
void add(Image& sum, const Image& v) { for (size_t i = 0; i < sum.v.size(); ++i) sum.v[i] += v.v[i]; }
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 9) throw std::invalid_argument("usage: PACKAGE WIDTH HEIGHT THREADS APART,MOST,TOLERANCE,JITTER,LEAST,ENDS SHUTTER(0.5|1) OUT_PREFIX FRAME...");
  load_agx();
  World world;
  ir::Diagnostics diag;
  world.opened = scene::OpenedScene::open_file(argv[1], diag);
  if (!world.opened) throw std::runtime_error("cannot open the package");
  world.w = std::atoi(argv[2]), world.h = std::atoi(argv[3]), g_threads = std::atoi(argv[4]);
  if (std::sscanf(argv[5], "%f,%d,%f,%f,%d,%d", &g_knobs.apart, &g_knobs.most, &g_knobs.tolerance, &g_knobs.jitter, &g_knobs.least, &g_knobs.ends) != 6 || g_knobs.most > 8) throw std::invalid_argument("APART,MOST,TOLERANCE,JITTER,LEAST,ENDS");
  std::vector<int> counts{1, 2, 3, 4};
  if (std::getenv("DUMP") && g_knobs.ends) throw std::invalid_argument("DUMP takes the views in the middle of each half: ENDS 0");
  if (std::getenv("CLIP")) g_arms = {8}, counts = {2};  // only what a clip shows
  const int span = std::atof(argv[6]) == 1 ? kSteps : kSteps / 2;
  const std::string prefix = argv[7];
  const Renderer renderer(world);
  for (int arg = 8; arg < argc; ++arg) {
    const int frame = std::atoi(argv[arg]);
    const auto began = std::chrono::steady_clock::now();
    world.frame(frame);
    const std::string path = prefix + std::to_string(frame) + "-", row = "{\"frame\":" + std::to_string(frame);
    const auto end = [&](int i) { return std::min(i, kSteps - 1); };
    if (const char* draw = std::getenv("LABEL")) {
      labels(world, renderer, size_t(std::atoi(draw)), span, path, row);
      continue;
    }
    if (const char* mask = std::getenv("STILL_OVERLAY")) {
      still_overlay(renderer, world, mask, span, path, row);
      continue;
    }
    if (std::getenv("DUMP")) {  // only the two views and what the lookup makes of them
      std::vector<View> views(2);
      for (int k = 0; k < 2; ++k) {
        auto& q = views[size_t(k)];
        renderer.draw((2 * k + 1) * span / 4, k * span / 2, end((k + 1) * span / 2), q);
        // As they are stored, so that a difference between the two pictures is one of the lookup.
        for (auto* image : {&q.all, &q.solid, &q.glass}) for (float& x : image->v) x = float(_Float16(x));
        for (auto* layer : {&q.front, &q.glassy}) for (Motion& x : *layer) x.vx = float(_Float16(x.vx)), x.vy = float(_Float16(x.vy));
        q.at = .25f + .5f * float(k), q.from = .5f * float(k), q.to = q.from + .5f;
      }
      Cost cost;
      const Codes made = finish(trace(views, cost, true), 1);
      report("trace2", cost, row), dump(views, made, cost, path + "views.bin"), write(made, path + "trace2.ppm");
      continue;
    }
    const bool clip = std::getenv("CLIP");
    View v;
    const auto plain = [&](int n, bool centred, int span) {
      Image sum;
      sum.reset(world.w, world.h, 7);
      for (int j = 0; j < n; ++j) {
        const int i = centred ? (2 * j + 1) * span / (2 * n) : j * span / n;
        renderer.draw(i, i, i, v), add(sum, v.all);
      }
      return finish(sum, float(n));
    };
    write(plain(1, false, span), path + "step1.ppm");
    const Codes truth = plain(clip ? 64 : 128, true, span), still = plain(1, true, span);
    write(truth, path + "truth.ppm");
    std::vector<uint8_t> moving(size_t(world.w) * world.h);
    for (size_t p = 0; p < moving.size(); ++p)
      for (size_t k = 0; k < 3; ++k) moving[p] |= std::fabs(truth.v[p * 3 + k] - still.v[p * 3 + k]) > 1;
    const auto arm = [&](const std::string& name, const Codes& c) { score(name, c, truth, moving, row), write(c, path + name + ".ppm"); };
    for (int n : g_arms) arm("steps" + std::to_string(n), plain(n, true, span));
    if (clip) write(plain(8, false, kSteps), path + "today.ppm");  // the engine's eight steps over the whole frame
    for (int K : counts) {
      std::vector<View> views(static_cast<size_t>(K));
      float longest = 0;
      std::unique_ptr<View> seconds;  // view 0 with what its nearest objects hide
      for (int k = 0; k < K; ++k) {
        auto& q = views[size_t(k)];
        const int parts = g_knobs.ends && K > 1 ? 2 * K - 2 : 2 * K, i = g_knobs.ends && K > 1 ? 2 * k : 2 * k + 1;  // in `parts` of the shutter
        const int lo = std::max(i - 1, 0), hi = std::min(i + 1, parts);
        renderer.draw(end(i * span / parts), lo * span / parts, end(hi * span / parts), q);
        q.at = float(i) / parts, q.from = float(lo) / parts, q.to = float(hi) / parts;
        if (k == 0 && K < 3) seconds = std::make_unique<View>(), renderer.draw(end(i * span / parts), lo * span / parts, end(hi * span / parts), *seconds, false, true);
        for (const auto* m : {&q.front, &q.glassy}) for (const auto& s : *m) longest = std::max(longest, std::sqrt(s.vx * s.vx + s.vy * s.vy));
      }
      const int reach = int(std::ceil(longest * .5f));
      std::cout << row << ",\"views\":" << K << ",\"longest_px\":" << longest << "}" << std::endl;
      const std::string tag = std::to_string(K);
      if (K == 2 && g_arms.size() > 2 && !g_knobs.ends) {  // the game filter, everything as one picture that moves as the nearest surface does
        Image a;
        a.reset(world.w, world.h, 7);
        for (int k = 0; k < K; ++k) {
          auto nearest = views[size_t(k)].front;
          for (size_t p = 0; p < nearest.size(); ++p) if (views[size_t(k)].glassy[p].near != kFar) nearest[p] = views[size_t(k)].glassy[p];
          Blur(views[size_t(k)].all, nearest, reach).gather(24, k, a);
        }
        arm("gather" + tag, finish(a, float(K)));
      }
      Cost cost;
      arm("trace" + tag, finish(trace(views, cost, true), 1));
      report("trace" + tag, cost, row);
      if (seconds) {
        views[0].second = std::move(seconds->second), views[0].behind = std::move(seconds->behind);
        arm("trace" + tag + "+", finish(trace(views, cost, true), 1));
        report("trace" + tag + "+", cost, row);
      }
    }
    std::cerr << "frame " << frame << ": " << std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count() << " s\n";
  }
} catch (const std::exception& e) {
  std::cerr << "motion-blur: " << e.what() << '\n';
  return 1;
}
