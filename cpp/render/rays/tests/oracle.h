// What rays meet in a frame's scene, from its description on the CPU, triangle by triangle in doubles: it knows nothing
// of structures, instances or masks.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>

#include "cast.h"
#include "palladion/ir/schema.h"

namespace palladion::render::rays::test {

using D3 = std::array<double, 3>;
inline D3 operator-(const D3& a, const D3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline D3 crossed(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
inline double dotted(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

struct Shape {
  std::vector<std::array<D3, 3>> triangles;
  D3 lo{1e300, 1e300, 1e300}, hi{-1e300, -1e300, -1e300};
  void add(const std::array<D3, 3>& t) {
    triangles.push_back(t);
    for (const D3& p : t)
      for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], p[k]), hi[k] = std::max(hi[k], p[k]);
  }
};

struct Answer3 {
  U draw = 0;  // and one
  double at = 0;
  double facing = 1;  // the cosine between the ray and the normal of what it met: along a surface, rounding moves `at` further
  double edge = 0;    // the longest of its triangle
  U layers = 0;
  double through = 1;
  bool near_edge = false;  // the ray passes some triangle's edge by less than rounding can tell, or two at one distance
  std::vector<U> beside{};  // the other draws, and one, that it meets where it meets `draw`: things that stand in one place
};

class Oracle {
 public:
  /// `streams`: Ask::streams of the same frame.
  Oracle(std::shared_ptr<const scene::FrameDescription> d, const regions::ResourceFn& resources,
         const std::map<U, std::vector<float>>& streams, U steps)
      : d_(std::move(d)) {
    const auto& scene = *d_->scene3;
    for (U i = 0; i < scene.draw_count; ++i) {
      const auto& draw = scene.draw(i);
      if (!draw.casts_shadows) continue;
      if (draw.kind == scene::Draw3::Kind::Mesh) {
        auto [it, fresh] = meshes_.try_emplace(draw.mesh);
        if (fresh) load(*flatbuffers::GetRoot<schema::MeshData>(resources(draw.mesh).data()), it->second);
      }
    }
    for (U m = 0; m < kMoments; ++m)
      for (U i = 0; i < scene.draw_count; ++i) {
        const auto& draw = scene.draw(i);
        if (!draw.casts_shadows) continue;
        const auto at = seen_from(draw.model[std::min<std::size_t>(draw.model.size() - 1, moment_step(m, steps))], scene.origin);
        Placed3 p;
        p.draw = i, p.glass = draw.translucent, p.alpha = draw.material.base_color[3];
        if (!inverse(at, p.back)) continue;
        if (draw.kind == scene::Draw3::Kind::Mesh) {
          p.shape = &meshes_.at(draw.mesh);
        } else {
          const auto& k = draw.kernel;
          const U leaf = U(k.params.size() / k.leaf_count), s = moment_step(m, leaf);
          auto [it, fresh] = surfaces_.try_emplace({i, s});
          if (fresh) load(streams.at(i), exprnodes::streams_layout(k.u_samples, k.v_samples, leaf), s, it->second);
          p.shape = &it->second;
        }
        moments_[m].push_back(p);
      }
  }

  Answer3 ask(const Ray& r) const {
    U m = 0;
    while (!(r.mask >> m & 1)) ++m;
    Answer3 out;
    double most = r.most;
    struct Layer {
      double at;
      U draw;
      double alpha;
    };
    std::vector<Layer> glass;
    std::vector<std::pair<double, U>> met;
    const D3 o{r.from[0], r.from[1], r.from[2]}, d{r.to[0], r.to[1], r.to[2]};
    for (const Placed3& p : moments_[m]) {
      const D3 from = p.point(o), to = p.direction(d);
      if (!meets(*p.shape, from, to, most)) continue;
      for (const auto& t : p.shape->triangles) {
        const D3 e1 = t[1] - t[0], e2 = t[2] - t[0], q = crossed(to, e2);
        const double det = dotted(e1, q);
        if (det == 0) continue;
        const D3 s = from - t[0], x = crossed(s, e1);
        const double u = dotted(s, q) / det, v = dotted(to, x) / det, at = dotted(e2, x) / det;
        const double edge = std::min({u, v, 1 - u - v});
        if (edge < -1e-4 || at < r.least - 1e-4 || at > most + 1e-4 * std::max(1., most)) continue;
        if (std::abs(edge) < 1e-4 || std::abs(at - r.least) < 1e-4 || std::abs(at - most) <= 1e-4 * std::max(1., most)) out.near_edge = true;
        if (edge < 0 || at < r.least || at > most) continue;
        if (p.glass) glass.push_back({at, p.draw, p.alpha});
        else met.emplace_back(at, p.draw + 1);
        if (!p.glass && at < most) {
          const D3 normal = crossed(e1, e2);
          most = at, out.draw = p.draw + 1, out.at = at;
          out.facing = std::abs(det) / std::sqrt(dotted(to, to) * dotted(normal, normal));
          const D3 e3 = e2 - e1;
          out.edge = std::sqrt(std::max({dotted(e1, e1), dotted(e2, e2), dotted(e3, e3)}) * dotted(d, d) / dotted(to, to));
        }
      }
    }
    for (const auto& [at, draw] : met)
      if (draw != out.draw && std::abs(at - out.at) <= 1e-4 * std::max(1., out.at)) out.beside.push_back(draw);
    for (const Layer& l : glass) {
      if (out.draw && std::abs(l.at - most) <= 1e-4 * std::max(1., most)) out.near_edge = true;
      if (l.at < most) ++out.layers, out.through *= 1 - l.alpha;
    }
    return out;
  }

  std::vector<Answer3> ask(const std::vector<Ray>& rays) const {
    std::vector<Answer3> out(rays.size());
    std::atomic<std::size_t> next = 0;
    std::vector<std::thread> threads;
    for (U k = 0; k < std::max(1u, std::thread::hardware_concurrency()); ++k)
      threads.emplace_back([&] {
        for (std::size_t i; (i = next++) < rays.size();) out[i] = ask(rays[i]);
      });
    for (auto& t : threads) t.join();
    return out;
  }
  std::size_t triangles() const {
    std::size_t n = 0;
    for (const Placed3& p : moments_[0]) n += p.shape->triangles.size();
    return n;
  }

 private:
  struct Placed3 {
    const Shape* shape;
    U draw;
    bool glass;
    double alpha;
    double back[3][4];  // world to the shape's own
    D3 point(const D3& p) const {
      D3 o;
      for (int r = 0; r < 3; ++r) o[r] = back[r][0] * p[0] + back[r][1] * p[1] + back[r][2] * p[2] + back[r][3];
      return o;
    }
    D3 direction(const D3& p) const {
      D3 o;
      for (int r = 0; r < 3; ++r) o[r] = back[r][0] * p[0] + back[r][1] * p[1] + back[r][2] * p[2];
      return o;
    }
  };
  static bool inverse(const scene::Mat4& m, double (&out)[3][4]) {
    const D3 a{m[0], m[1], m[2]}, b{m[4], m[5], m[6]}, c{m[8], m[9], m[10]}, t{m[12], m[13], m[14]};
    const D3 rows[3] = {crossed(b, c), crossed(c, a), crossed(a, b)};
    const double det = dotted(a, rows[0]);
    if (det == 0) return false;
    for (int r = 0; r < 3; ++r) {
      for (int k = 0; k < 3; ++k) out[r][k] = rows[r][k] / det;
      out[r][3] = -dotted(rows[r], t) / det;
    }
    return true;
  }
  static bool meets(const Shape& s, const D3& o, const D3& d, double most) {
    double from = 0, to = most;
    for (int k = 0; k < 3; ++k) {
      const double wide = 1e-3 * (1 + std::abs(s.hi[k]) + std::abs(s.lo[k])), lo = s.lo[k] - wide, hi = s.hi[k] + wide;
      if (d[k] == 0) {
        if (o[k] < lo || o[k] > hi) return false;
        continue;
      }
      const double a = (lo - o[k]) / d[k], b = (hi - o[k]) / d[k];
      from = std::max(from, std::min(a, b)), to = std::min(to, std::max(a, b));
    }
    return from <= to * (1 + 1e-6) + 1e-6;
  }
  static void load(const schema::MeshData& m, Shape& s) {
    const auto& p = *m.positions();
    const auto& at = *m.indices();
    const auto point = [&](U i) { return D3{double(float(p[3 * i])), double(float(p[3 * i + 1])), double(float(p[3 * i + 2]))}; };
    for (U k = 0; k + 2 < at.size(); k += 3) s.add({point(at[k]), point(at[k + 1]), point(at[k + 2])});
  }
  static void load(const std::vector<float>& w, const exprnodes::StreamsLayout& l, U step, Shape& s) {
    const float* p = w.data() + l.draw_offset(step) / 4;
    const auto point = [&](U i) { return D3{p[6 * i], p[6 * i + 1], p[6 * i + 2]}; };
    for (U k = 0; k < 6 * l.cells; k += 3) {
      U at[3];
      std::memcpy(at, w.data() + l.index_offset(step) / 4 + k, 12);
      if (at[0] != at[1]) s.add({point(at[0]), point(at[1]), point(at[2])});
    }
  }

  std::shared_ptr<const scene::FrameDescription> d_;
  std::map<ir::Hash, Shape> meshes_;
  std::map<std::pair<U, U>, Shape> surfaces_;
  std::array<std::vector<Placed3>, kMoments> moments_;
};

/// A Mac (M2 Pro) finds a long thin triangle off its place by up to 6e-6 of its length: a strip of 120 m x 0.6 m by 0.5 mm.
/// Cut across into triangles as long as they are wide it is as exact as elsewhere.
inline double slack_of(const gpu::Device& d) { return d.facts().backend == gpu::Backend::Metal ? 1e-5 : 0; }

/// What of the device's answers is not the oracle's: rays that pass an edge closer than either can tell are counted apart. Of
/// two things that stand in one place either is right: a Mac says one or the other, however their structure came out.
struct Compared {
  U rays = 0, met = 0, glass = 0, at_edges = 0, wrong = 0;
  std::string first;  // of the wrong ones
};
/// `slack`: how far off its plane a device may find a triangle, for each metre of its longest edge.
inline Compared compare(const std::vector<Ray>& rays, const std::vector<Hit>& hits, const std::vector<Answer3>& answers, double slack) {
  Compared c;
  for (std::size_t i = 0; i < rays.size(); ++i) {
    const Hit& h = hits[i];
    const Answer3& a = answers[i];
    ++c.rays, c.met += a.draw != 0, c.glass += a.layers != 0;
    const float* o = rays[i].from;
    const double apart = 2e-4 * std::max(1., a.at) + (2e-6 * (std::abs(o[0]) + std::abs(o[1]) + std::abs(o[2])) + slack * a.edge) / std::max(a.facing, 1e-3);
    const bool same = (h.draw == a.draw || std::ranges::find(a.beside, h.draw) != a.beside.end()) && std::abs(h.at - a.at) <= apart && h.layers == a.layers &&
                      std::abs(h.through - a.through) < 1e-4;
    if (same) continue;
    if (a.near_edge) {
      ++c.at_edges;
      continue;
    }
    if (!c.wrong++) {
      char text[256];
      std::snprintf(text, sizeof text, "ray %zu, mask %x: draw %d at %.6f behind %u layers, %.4f through; the CPU has %d at %.6f, %u, %.4f",
                    i, rays[i].mask, int(h.draw) - 1, h.at, h.layers, h.through, int(a.draw) - 1, a.at, a.layers, a.through);
      c.first = text;
    }
  }
  return c;
}

/// Rays from a camera's eye over its picture, then from what those met: a share towards `light`, the rest anywhere.
class Rays {
 public:
  explicit Rays(U seed) : state_(seed) {}
  double next() {  // splitmix64
    std::uint64_t z = state_ += 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull, z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return double((z ^ (z >> 31)) >> 11) * 0x1p-53;
  }
  Ray ray(const D3& from, const D3& to, double least = 1e-3, double most = 1e4) {
    Ray r{};
    const double length = std::sqrt(dotted(to, to));
    for (int k = 0; k < 3; ++k) r.from[k] = float(from[k]), r.to[k] = float(to[k] / length);
    r.least = float(least), r.most = float(most), r.mask = 1u << U(next() * kMoments);
    return r;
  }
  D3 anywhere() {
    for (;;) {
      const D3 d{2 * next() - 1, 2 * next() - 1, 2 * next() - 1};
      if (const double n = dotted(d, d); n > 1e-3 && n <= 1) return d;
    }
  }
  std::vector<Ray> from_camera(const scene::View& v, U count) {
    const auto& c = v.steps[v.steps.size() / 2];
    const auto& m = c.view_from_world;  // column-major; its rows are the camera's axes in the world
    const D3 x{m[0], m[4], m[8]}, y{m[1], m[5], m[9]}, z{m[2], m[6], m[10]};
    D3 eye{};
    for (int k = 0; k < 3; ++k) eye[k] = -(x[k] * m[12] + y[k] * m[13] + z[k] * m[14]);
    const double tall = std::tan(c.vertical_fov / 2), wide = tall * v.frame_size[0] / v.frame_size[1];
    std::vector<Ray> out;
    for (U i = 0; i < count; ++i) {
      const double a = (2 * next() - 1) * wide, b = (2 * next() - 1) * tall;
      D3 d;
      for (int k = 0; k < 3; ++k) d[k] = a * x[k] + b * y[k] - z[k];
      out.push_back(ray(eye, d));
    }
    return out;
  }
  std::vector<Ray> onward(const std::vector<Ray>& rays, const std::vector<Answer3>& met, const D3& light) {
    std::vector<Ray> out;
    for (std::size_t i = 0; i < rays.size(); ++i) {
      if (!met[i].draw) continue;
      D3 at;
      for (int k = 0; k < 3; ++k) at[k] = rays[i].from[k] + rays[i].to[k] * met[i].at * .9995;
      Ray r = ray(at, i % 2 ? light : anywhere());
      r.mask = rays[i].mask;
      out.push_back(r);
    }
    return out;
  }

 private:
  std::uint64_t state_;
};

}  // namespace palladion::render::rays::test
