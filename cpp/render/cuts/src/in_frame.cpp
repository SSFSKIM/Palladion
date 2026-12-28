#include "palladion/render/cuts/in_frame.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <future>
#include <list>
#include <map>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "palladion/eval/depth.h"
#include "palladion/render/cuts/faces.h"
#include "palladion/scene/cutting.h"
#include "palladion/scene/encoder.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/stop_colours.h"

namespace palladion::render::cuts {
namespace {
using U = std::uint32_t;
using Bytes = std::vector<std::uint8_t>;
using scene::Draw3;

/// What was asked for last stays, up to so many bytes. A value is what its key says, so two threads that make one at the
/// same time make the same.
template <class T>
class Kept {
 public:
  explicit Kept(std::size_t most) : most_(most) {}
  std::shared_ptr<const T> find(const ir::Hash& key) {
    const std::lock_guard lock(m_);
    const auto at = by_.find(key);
    if (at == by_.end()) return nullptr;
    order_.splice(order_.begin(), order_, at->second);
    return at->second->value;
  }
  template <class Make, class Size>
  std::shared_ptr<const T> get(const ir::Hash& key, Make&& make, Size&& size) {
    if (auto held = find(key)) return held;
    auto made = std::make_shared<const T>(make());
    const std::size_t bytes = size(*made);
    const std::lock_guard lock(m_);
    if (by_.contains(key)) return made;
    order_.push_front({key, made, bytes});
    by_.emplace(key, order_.begin());
    for (bytes_ += bytes; bytes_ > most_ && order_.size() > 1; order_.pop_back()) bytes_ -= order_.back().bytes, by_.erase(order_.back().key);
    return made;
  }
  std::size_t bytes() const {
    const std::lock_guard lock(m_);
    return bytes_;
  }

 private:
  struct Entry {
    ir::Hash key;
    std::shared_ptr<const T> value;
    std::size_t bytes;
  };
  const std::size_t most_;
  mutable std::mutex m_;
  std::list<Entry> order_;
  std::map<ir::Hash, typename std::list<Entry>::iterator> by_;
  std::size_t bytes_ = 0;
};

struct Body {
  Solid solid;
  std::array<double, 3> lo{}, hi{};
};
/// A face as a mesh that a frame brings itself, and its box; none where a body has none. `about`: where in the cutter's space
/// it counts from, so that single numbers tell its places as finely wherever the cutter itself stands.
struct Mesh {
  std::shared_ptr<const Bytes> data;
  ir::Hash hash;
  Vec3 about{};
  scene::Vec3 lo{}, hi{};
};
using Meshes = std::vector<std::optional<Mesh>>;  // one a body

const schema::MeshData& mesh_of(const ResourceFn& resources, const ir::Hash& id) {
  const auto bytes = resources ? resources(id) : std::span<const std::uint8_t>{};
  flatbuffers::Verifier verifier(bytes.data(), bytes.size(), {.max_depth = 64, .max_tables = 16, .max_size = FLATBUFFERS_MAX_BUFFER_SIZE});
  if (bytes.empty() || !verifier.VerifyBuffer<schema::MeshData>(nullptr)) throw std::invalid_argument("cuts: the mesh " + id.hex() + " of a body that is cut can't be read");
  return *flatbuffers::GetRoot<schema::MeshData>(bytes.data());
}

Body boxed(const std::vector<float>& points, std::span<const U> triangles) {
  Body b{Solid(points, triangles)};
  b.lo.fill(HUGE_VAL), b.hi.fill(-HUGE_VAL);
  for (std::size_t i = 0; i < points.size(); ++i) b.lo[i % 3] = std::min<double>(b.lo[i % 3], points[i]), b.hi[i % 3] = std::max<double>(b.hi[i % 3], points[i]);
  return b;
}

/// A formula's grid as a mesh, its triangles as the device draws them (expr/abi.h, I). Where an edge of the grid comes back
/// to another, or lies in one point, its points are one but for rounding, and are made one here, so that the mesh closes.
Body body_of_grid(const scene::Kernel& k, std::vector<float> p) {
  const U across = k.u_samples, down = k.v_samples;
  if (p.size() != std::size_t(across) * down * 3) throw std::invalid_argument("CUT_UNSUPPORTED: the points of a formula's surface that is cut can't be worked out");
  std::vector<std::uint8_t> there(p.size() / 3, 1);
  std::array<float, 3> lo, hi;
  lo.fill(HUGE_VALF), hi.fill(-HUGE_VALF);
  for (std::size_t i = 0; i < there.size(); ++i)
    for (std::size_t c = 0; c < 3; ++c) {
      if (!std::isfinite(p[3 * i + c])) there[i] = 0, p[3 * i + c] = 0;
      lo[c] = std::min(lo[c], p[3 * i + c]), hi[c] = std::max(hi[c], p[3 * i + c]);
    }
  const float near = 6e-5f * std::hypot(hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]);
  const auto point = [&](U u, U v) { return &p[3 * (std::size_t(v) * across + u)]; };
  // `count` pairs of points that are each near one another become one.
  const auto join = [&](U count, const auto& from, const auto& to) {
    for (U k = 0; k < count; ++k) {
      const float *a = from(k), *b = to(k);
      if (std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) > near) return;
    }
    for (U k = 0; k < count; ++k) std::copy_n(from(k), 3, to(k));
  };
  for (const U v : {0u, down - 1}) join(across, [&](U) { return point(0, v); }, [&](U u) { return point(u, v); });
  for (const U u : {0u, across - 1}) join(down, [&](U) { return point(u, 0); }, [&](U v) { return point(u, v); });
  join(down, [&](U v) { return point(0, v); }, [&](U v) { return point(across - 1, v); });
  join(across, [&](U u) { return point(u, 0); }, [&](U u) { return point(u, down - 1); });
  const bool turned = (k.domain[1] < k.domain[0]) != (k.domain[3] < k.domain[2]);
  std::vector<U> triangles;
  triangles.reserve(std::size_t(across - 1) * (down - 1) * 6);
  const auto add = [&](U a, U b, U c) {
    if (turned) std::swap(b, c);
    if (there[a] && there[b] && there[c]) triangles.insert(triangles.end(), {a, b, c});
  };
  for (U v = 0; v + 1 < down; ++v)
    for (U u = 0; u + 1 < across; ++u) {
      const U a = v * across + u, b = a + across + 1;
      add(a, a + 1, b), add(a, b, a + across);
    }
  return boxed(p, triangles);
}

Body read_body(const schema::MeshData& mesh, const ir::Hash& id) {
  if (!mesh.positions() || !mesh.indices()) throw std::invalid_argument("cuts: the mesh " + id.hex() + " of a body that is cut has no triangles");
  std::vector<float> points(mesh.positions()->begin(), mesh.positions()->end());
  const std::span<const U> triangles(mesh.indices()->data(), mesh.indices()->size() / 3 * 3);
  const U count = U(points.size() / 3);
  if (std::ranges::any_of(points, [](float x) { return !std::isfinite(x); }) || std::ranges::any_of(triangles, [&](U k) { return k >= count; }))
    throw std::invalid_argument("cuts: the mesh " + id.hex() + " of a body that is cut is malformed");
  return boxed(points, triangles);
}

double srgb_to_linear(double e) { return e <= 0.04045 ? e / 12.92 : std::pow((e + 0.055) / 1.055, 2.4); }

/// The mean of an image in linear light, by its alpha.
scene::Vec3 mean_of_image(const ResourceFn& resources, const ir::Hash& id) {
  std::span<const std::uint8_t> pixels;
  const auto made = resources.made(id) ? resources.pixels(id) : nullptr;  // a video's, which is no resource
  if (made) {
    pixels = *made;
  } else {
    const auto bytes = resources(id);
    flatbuffers::Verifier verifier(bytes.data(), bytes.size(), {.max_depth = 64, .max_tables = 16, .max_size = FLATBUFFERS_MAX_BUFFER_SIZE});
    if (bytes.empty() || !verifier.VerifyBuffer<schema::ImageData>(nullptr)) return {1, 1, 1};  // who draws it says so
    if (const auto* own = flatbuffers::GetRoot<schema::ImageData>(bytes.data())->pixels()) pixels = {own->data(), own->size()};
  }
  std::array<double, 256> linear;
  for (int k = 0; k < 256; ++k) linear[std::size_t(k)] = srgb_to_linear(k / 255.0);
  std::array<double, 4> sum{};
  const std::uint8_t* p = pixels.data();
  for (std::size_t k = 0; k + 4 <= pixels.size(); k += 4) {
    const double a = p[k + 3];
    for (std::size_t c = 0; c < 3; ++c) sum[c] += a * linear[p[k + c]];
    sum[3] += a;
  }
  if (!(sum[3] > 0)) return {1, 1, 1};
  return {float(sum[0] / sum[3]), float(sum[1] / sum[3]), float(sum[2] / sum[3])};
}
scene::Vec3 mean_of_corners(const schema::MeshData& mesh) {
  const auto* colors = mesh.colors();
  const std::size_t count = mesh.positions() ? mesh.positions()->size() / 3 : 0;
  if (!colors || !count || colors->size() < 3 * count) return {1, 1, 1};
  const std::size_t each = colors->size() / count;
  std::array<double, 3> sum{};
  for (std::size_t k = 0; k < count; ++k)
    for (std::size_t c = 0; c < 3; ++c) sum[c] += (*colors)[U(each * k + c)];
  return {float(sum[0] / double(count)), float(sum[1] / double(count)), float(sum[2] / double(count))};
}

/// Places on a grid that is finer than a picture can show from however near, and coarser than what they are off by where they
/// were worked out through a tree of matrices (Cutter::exact): so a body and a cutter that move together lie alike in every
/// frame, and their faces are made once. Along each of the cutter's axes by how far the body reaches there, since a cutter
/// may be flat or long.
struct Grid {
  static constexpr int kFine = 34;
  Vec3 wide{}, size{};  // of the body, in its own space and in the cutter's
  void reach(const Affine& m, const Body& b) {
    Vec3 own;
    for (std::size_t c = 0; c < 3; ++c) own[c] = std::max({std::abs(b.lo[c]), std::abs(b.hi[c])}), wide[c] = std::max(wide[c], own[c]);
    for (std::size_t r = 0; r < 3; ++r)
      for (std::size_t c = 0; c < 3; ++c) size[r] = std::max(size[r], std::abs(m[3 * c + r]) * own[c]);
  }
};
Affine settled(const Affine& m, const Grid& g) {
  Affine o = m;
  const double least = 1e-6 * std::max({g.wide[0], g.wide[1], g.wide[2]});
  for (std::size_t r = 0; r < 3; ++r) {
    if (!(g.size[r] > 0) || !(least > 0)) continue;
    const auto on = [&](double v, double by) {
      const double step = std::exp2(std::floor(std::log2(g.size[r] / by)) - Grid::kFine);
      return std::round(v / step) * step + 0.;  // no zero below zero
    };
    for (std::size_t c = 0; c < 3; ++c) o[3 * c + r] = on(m[3 * c + r], std::max(g.wide[c], least));
    o[9 + r] = on(m[9 + r], 1);
  }
  return o;
}

/// Where a body's boxes lie in a cutter's space.
struct Reach {
  Vec3 lo{HUGE_VAL, HUGE_VAL, HUGE_VAL}, hi{-HUGE_VAL, -HUGE_VAL, -HUGE_VAL};
  bool within = true;
  void add(schema::CutterShape shape, const Affine& m, const Body& b) {
    for (int k = 0; k < 8; ++k) {
      const Vec3 p = mapped(m, {k & 1 ? b.hi[0] : b.lo[0], k & 2 ? b.hi[1] : b.lo[1], k & 4 ? b.hi[2] : b.lo[2]});
      for (std::size_t c = 0; c < 3; ++c) lo[c] = std::min(lo[c], p[c]), hi[c] = std::max(hi[c], p[c]);
      within = within && inside(shape, p);
    }
  }
  /// Whether a face of the body can lie on the cutter's surface: not where the body lies wholly on one side of it.
  bool may_cross(schema::CutterShape shape) const {
    if (within) return false;
    if (shape == schema::CutterShape::HalfSpace) return hi[2] >= 0;
    for (std::size_t c = 0; c < 3; ++c)
      if (lo[c] > 0.5 || hi[c] < -0.5) return false;
    return true;
  }
  /// Whether the cutter takes anything of the body, else it need not be asked.
  bool may_meet(schema::CutterShape shape) const {
    if (shape == schema::CutterShape::HalfSpace) return hi[2] > 0;
    return lo[0] < 0.5 && lo[1] < 0.5 && lo[2] < 0.5 && hi[0] > -0.5 && hi[1] > -0.5 && hi[2] > -0.5;
  }
};

/// How fine the faces of a curved cutter are, from how large it is on the screen. In steps, so that they stay the same
/// while a camera draws a little nearer.
Fineness fineness_of(const scene::FrameDescription& d, const scene::Cutter& cutter, U height) {
  if (cutter.shape == schema::CutterShape::HalfSpace || cutter.shape == schema::CutterShape::Box) return {};
  double most = 0;
  for (const scene::CameraStep& cam : {d.view->steps.front(), d.view->steps.back()})
    for (const scene::Pose& p : {cutter.place.front(), cutter.place.back()}) {
      double radius = 0;
      for (std::size_t c = 0; c < 3; ++c) radius = std::max<double>(radius, std::hypot(p.turn[4 * c], p.turn[4 * c + 1], p.turn[4 * c + 2]) / 2);
      double pixels = height / std::max(double(cam.ortho_height), 1e-30);  // to a unit
      if (cam.projection == schema::Projection::Perspective) {
        const auto& v = cam.view_from_world;
        double at[3];
        for (std::size_t k = 0; k < 3; ++k) at[k] = p.at[k] - d.scene3->origin[k];
        double off = 0;
        for (std::size_t r = 0; r < 3; ++r) {
          const double x = v[r] * at[0] + v[4 + r] * at[1] + v[8 + r] * at[2] + v[12 + r];
          off += x * x;
        }
        const double nearest = std::max({std::sqrt(off) - radius * std::sqrt(2.0), double(cam.near), radius * 1e-3});
        pixels = height / (2 * std::tan(double(cam.vertical_fov) / 2) * nearest);
      }
      if (std::isfinite(pixels * radius)) most = std::max(most, pixels * radius);
    }
  // A chord of the angle a leaves out radius * a^2 / 8.
  const auto angle = [&](double leaves, double least, double widest) {
    const double a = std::sqrt(8 * leaves / std::max(most, 1e-9));
    return std::clamp(std::exp2(std::floor(2 * std::log2(a)) / 2), least, widest);
  };
  // An outline leaves out no more than its skin goes on past the cut (view3d/cutter.slang's kRim), or one sees between the two.
  return {angle(1. / 256, 0.002, 0.1), angle(0.25, 0.03, 0.15)};
}

Meshes make(schema::CutterShape shape, std::span<const Part> parts, const Fineness& fine) {
  const Faces f = faces(shape, parts, fine);
  Meshes out(parts.size());
  std::vector<U> named(f.points.size(), ~0u);
  // One place for all the bodies, whose faces share their edges.
  Vec3 lo, hi, about{};
  lo.fill(HUGE_VAL), hi.fill(-HUGE_VAL);
  for (const Vec3& p : f.points)
    for (std::size_t c = 0; c < 3; ++c) lo[c] = std::min(lo[c], p[c]), hi[c] = std::max(hi[c], p[c]);
  for (std::size_t c = 0; !f.points.empty() && c < 3; ++c) about[c] = (lo[c] + hi[c]) / 2;
  for (std::size_t i = 0, from = 0; i < parts.size(); from = f.ends[i++]) {
    if (f.ends[i] == from) continue;
    schema::MeshDataT m;
    m.indices.reserve(f.ends[i] - from);
    std::vector<U> used;
    Mesh mesh;
    mesh.about = about;
    mesh.lo.fill(HUGE_VALF), mesh.hi.fill(-HUGE_VALF);
    for (std::size_t k = from; k < f.ends[i]; ++k) {
      const U v = f.triangles[k];
      if (named[v] == ~0u) {
        named[v] = U(used.size()), used.push_back(v);
        for (std::size_t c = 0; c < 3; ++c) {
          const double at = f.points[v][c] - about[c];
          m.positions.push_back(at), m.normals.push_back(f.normals[v][c]);
          mesh.lo[c] = std::min(mesh.lo[c], float(at)), mesh.hi[c] = std::max(mesh.hi[c], float(at));
        }
      }
      m.indices.push_back(named[v]);
    }
    for (const U v : used) named[v] = ~0u;
    flatbuffers::FlatBufferBuilder b(m.positions.size() * 16 + m.indices.size() * 4 + 256);
    b.Finish(schema::MeshData::Pack(b, &m));
    mesh.data = std::make_shared<const Bytes>(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
    mesh.hash = ir::blake3(*mesh.data);
    out[i] = std::move(mesh);
  }
  return out;
}

/// A body's skin at rest for a kernel that asks how deep a place lies. `pieces`: its surfaces, each with how it lies there.
Bytes skin_of(std::span<const std::pair<const Solid*, std::array<double, 12>>> pieces) {
  std::vector<eval::BodyDepth::Triangle> all;
  std::size_t count = 0;
  for (const auto& [solid, _] : pieces) count += solid->triangles().size();
  all.reserve(count);
  for (const auto& [solid, m] : pieces) {
    const auto at = [&m](const Vec3& p) {
      Vec3 o;
      for (std::size_t r = 0; r < 3; ++r) o[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
      return o;
    };
    const bool mirrored = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]) < 0;
    for (const Solid::Triangle& t : solid->triangles()) {
      const auto& [a, b, c] = t.corners;
      all.push_back({at(solid->point(a)), at(solid->point(mirrored ? c : b)), at(solid->point(mirrored ? b : c))});
    }
  }
  const std::vector<U> words = eval::BodyDepth(std::move(all)).words();
  Bytes out(words.size() * sizeof(U));
  std::memcpy(out.data(), words.data(), out.size());
  return out;
}

const scene::SurfaceMap* map_of(const Draw3& d, schema::SurfaceMapKind kind) {
  const auto at = std::ranges::find(d.maps, kind, &scene::SurfaceMap::kind);
  return at == d.maps.end() ? nullptr : &*at;
}
}  // namespace

struct Faced::Impl {
  Kept<Body> bodies{std::size_t{512} << 20};
  Kept<Meshes> meshes{std::size_t{128} << 20};
  Kept<scene::Vec3> means{4096 * sizeof(scene::Vec3)};
  struct Key {  // a key view with its faces, and their meshes
    std::shared_ptr<const scene::FrameDescription> seen;
    std::vector<Mesh> brings;
  };
  Kept<Key> keys{std::size_t{64} << 20};
  /// The skins that shaders ask how deep a place lies below. One takes seconds of all processors for a million triangles, and frames are
  /// made side by side: so who comes while one is being made waits for it.
  Kept<Bytes> skins{std::size_t{256} << 20};
  std::mutex making_;
  std::map<ir::Hash, std::shared_future<std::shared_ptr<const Bytes>>> making;

  std::shared_ptr<const Bytes> skin(const ir::Hash& key, const auto& make) {
    std::promise<std::shared_ptr<const Bytes>> mine;
    std::shared_future<std::shared_ptr<const Bytes>> theirs;
    {
      const std::lock_guard lock(making_);
      if (auto held = skins.find(key)) return held;
      const auto [at, is_new] = making.try_emplace(key);
      if (is_new) at->second = mine.get_future().share();
      else theirs = at->second;
    }
    if (theirs.valid()) return theirs.get();
    std::shared_ptr<const Bytes> made;
    std::exception_ptr wrong;
    try {
      made = skins.get(key, make, [](const Bytes& b) { return b.size(); });
      mine.set_value(made);
    } catch (...) {
      mine.set_exception(wrong = std::current_exception());
    }
    const std::lock_guard lock(making_);
    making.erase(key);
    if (wrong) std::rethrow_exception(wrong);
    return made;
  }

  scene::Vec3 mean(const ir::Hash& of, const auto& make) {
    return *means.get(of, make, [](const scene::Vec3& v) { return sizeof v; });
  }
  scene::Vec3 colour(const Draw3& d, const ResourceFn& resources) {
    if (d.cut_color) return *d.cut_color;
    scene::Vec3 c{d.material.base_color[0], d.material.base_color[1], d.material.base_color[2]};
    if (d.color_by && d.color_by->scale && d.color_by->scale->edges.empty()) {  // no number has a colour in it
      for (std::size_t k = 0; k < 3; ++k) c[k] += (d.color_by->scale->none[k] - c[k]) * d.color_by->share;
    } else if (d.color_by) {
      std::array<double, 3> sum{};
      const auto table = scene::linear_table(*d.color_by->stops, d.color_by->share, d.material.base_color, 256);
      for (const auto& t : table)
        for (std::size_t k = 0; k < 3; ++k) sum[k] += t[k] / double(table.size());
      for (std::size_t k = 0; k < 3; ++k) c[k] = float(sum[k]);
    }
    const auto times = [&](const scene::Vec3& by) {
      for (std::size_t k = 0; k < 3; ++k) c[k] *= by[k];
    };
    if (d.vertex_colors) times(mean(d.mesh, [&] { return mean_of_corners(mesh_of(resources, d.mesh)); }));
    if (const scene::SurfaceMap* m = map_of(d, schema::SurfaceMapKind::Color)) times(mean(m->image, [&] { return mean_of_image(resources, m->image); }));
    return c;
  }

  /// A glowing body glows inside too: as its skin does on the whole, or as strongly in the colour that its faces have.
  scene::Vec3 glow(const Draw3& d, const ResourceFn& resources) {
    if (d.cut_light) return *d.cut_light;
    scene::Vec3 e = d.material.emission;
    if (e == scene::Vec3{}) return e;
    if (const scene::SurfaceMap* m = map_of(d, schema::SurfaceMapKind::Emission)) {
      const scene::Vec3 by = mean(m->image, [&] { return mean_of_image(resources, m->image); });
      for (std::size_t k = 0; k < 3; ++k) e[k] *= by[k];
    }
    if (!d.cut_color) return e;
    const float strength = std::max({e[0], e[1], e[2]});
    return {(*d.cut_color)[0] * strength, (*d.cut_color)[1] * strength, (*d.cut_color)[2] * strength};
  }

  struct Whole {  // a body: the draw that says how its faces look, and all that bound it, that one the first
    std::vector<U> draws;
  };
  /// Whether a body that the cutter cuts lies otherwise in it, or in another of its cutters, or has another shape, at some step.
  static bool slides(const scene::Scene3& s, const scene::Cutter& cutter, std::span<const U> cut, std::span<const Whole> wholes, std::size_t steps) {
    for (const U n : cut)
      for (const U i : wholes[n].draws) {
        const Draw3& w = s.draw(i);
        if (w.kind == Draw3::Kind::Kernel && w.kernel.params.size() > w.kernel.leaf_count) return true;
        if (scene::slides(cutter, w, steps) || std::ranges::any_of(w.cut_by, [&](U c) { return scene::slides(s.cutters[c], w, steps); })) return true;
      }
    return false;
  }
  using Refusal = scene::Scene3::CutSteps;
  struct Added {
    std::shared_ptr<const scene::Run3> run;
    std::vector<U> of;  // for each face the draw that it belongs to
    Refusal refusal = Refusal::None;
    std::vector<Mesh> brings;
    std::map<ir::Hash, std::shared_ptr<const Bytes>> skins;  // Draw3::skin
  };
  Added add(const scene::FrameDescription& d, const ResourceFn& resources, U height, const PointsFn& points) {
    const scene::Scene3& s = *d.scene3;
    std::vector<Whole> wholes;
    std::map<U, std::size_t> joints;
    const auto each_cut = [&](auto&& f) {
      for (const scene::Scene3::Placed& p : s.runs)
        for (U k = 0; p.run->cut && k < p.run->draws.size(); ++k)
          if (const Draw3& w = p.run->draws[k]; !w.cut_by.empty()) f(p.first + k, w);
    };
    each_cut([&](U i, const Draw3& w) {
      if (w.body) {
        if (w.joint) joints.emplace(w.joint, wholes.size());
        wholes.push_back({{i}});
      }
    });
    each_cut([&](U i, const Draw3& w) {
      if (!w.joint || w.body) return;
      // Where the first of them isn't shown, the first that is stands for it.
      const auto [at, first] = joints.try_emplace(w.joint, wholes.size());
      if (first) wholes.emplace_back();
      wholes[at->second].draws.push_back(i);
    });
    std::vector<std::vector<U>> cut(s.cutters.size());  // of `wholes`
    for (U n = 0; n < wholes.size(); ++n)
      for (const U c : s.draw(wholes[n].draws[0]).cut_by) cut.at(c).push_back(n);
    const std::size_t steps = scene::scene3_steps(d);
    struct Shape {
      ir::Hash name;
      std::shared_ptr<const Body> body;
    };
    const auto bytes = [](const Body& b) { return b.solid.bytes(); };
    std::map<std::pair<U, std::size_t>, Shape> read;  // by draw, and by step of a formula whose values change
    const auto shape_at = [&](U draw, std::size_t step) -> const Shape& {
      const Draw3& w = s.draw(draw);
      const std::size_t of = w.kind == Draw3::Kind::Kernel && w.kernel.leaf_count && w.kernel.params.size() > w.kernel.leaf_count ? step : 0;
      Shape& at = read[{draw, of}];
      if (at.body) return at;
      if (w.kind == Draw3::Kind::Mesh) {
        at.name = w.mesh;
        at.body = bodies.get(w.mesh, [&] { return read_body(mesh_of(resources, w.mesh), w.mesh); }, bytes);
        return at;
      }
      const scene::Kernel& k = w.kernel;
      if (k.u_samples < 2 || k.v_samples < 2) throw std::invalid_argument("CUT_UNSUPPORTED: a surface without a grid is cut (entity " + std::to_string(w.entity) + ")");
      if (std::uint64_t(k.u_samples) * k.v_samples > kMostSamples)
        throw std::invalid_argument("CUT_UNSUPPORTED: a body given by a formula has " + std::to_string(k.u_samples) + " x " + std::to_string(k.v_samples) + " samples (entity " +
                                    std::to_string(w.entity) + "); one that is cut has at most " + std::to_string(kMostSamples));
      scene::Encoder e("palladion.cuts.formula.v1");
      e.hash(k.kernel).count(k.outputs).raw(k.outputs.data(), 4 * k.outputs.size()).u32(k.u_samples).u32(k.v_samples).f32s(k.domain);
      e.raw(k.params.data() + of * k.leaf_count, 4 * std::size_t(k.leaf_count));
      at.name = e.done();
      at.body = bodies.get(at.name, [&] { return body_of_grid(k, points ? points(k, of) : std::vector<float>{}); }, bytes);
      return at;
    };
    struct Worn {
      scene::Vec3 colour, glow;
      bool known = false;
    };
    std::map<U, Worn> looks;  // of a draw's faces
    struct Face {
      U draw;
      Mesh mesh;
      std::vector<std::size_t> at;  // the steps that show it
      std::shared_ptr<const scene::ShaderCall> shader{};
      ir::Hash skin{};
    };
    Added out;
    // A cut can take an entire open sheet away without ever leaving a cap (a plane going through
    // a parallel sheet). Even a stationary skin then has no rim to follow in either view. All cutters
    // are convex, so finding one surviving vertex is enough to stop checking the rest of a mesh.
    if (steps > 1) each_cut([&](U, const Draw3& w) {
      if (out.refusal != Refusal::None) return;
      if (scene::shape_changes(w)) return void(out.refusal = Refusal::Deforming);
      for (const U c : w.cut_by) {
        const auto& cutter = s.cutters[c];
        if (!scene::slides(cutter, w, steps)) continue;
        if (w.translucent) return void(out.refusal = Refusal::Layered);
        if (w.body || w.joint) continue;  // checked below by the section itself
        if (w.kind != Draw3::Kind::Mesh) return void(out.refusal = Refusal::Unbounded);
        const auto& mesh = mesh_of(resources, w.mesh);
        const auto gone = [&](std::size_t k) {
          const auto into = scene::into_cutter(cutter, w, k);
          if (!into || !mesh.positions() || !mesh.indices()) return false;
          const auto& p = *mesh.positions();
          for (const U i : *mesh.indices()) {
            if (3 * std::size_t(i) + 2 >= p.size()) return false;
            if (!inside(cutter.shape, mapped(*into, {p[3 * i], p[3 * i + 1], p[3 * i + 2]}))) return false;
          }
          return true;
        };
        const bool first = gone(0);
        for (std::size_t k = 1; k < steps; ++k)
          if (gone(k) != first) return void(out.refusal = Refusal::Transient);
      }
    });

    const auto worn = [](const Draw3& w) { return w.cut_shader ? w.cut_shader : w.shader && (!w.cut_color || w.shader->uses_base) ? w.shader : nullptr; };
    // The skin at a step of the body that `w` is the first of.
    const auto skin_at = [&](const Whole& whole, std::size_t step) {
      static const std::array<double, 12> alike = Draw3::InBody{}.place;
      const auto lies = [&](U i) -> const auto& { return s.draw(i).in_body ? s.draw(i).in_body->place : alike; };
      scene::Encoder e("palladion.cuts.skin.v1");
      e.count(whole.draws);
      for (const U i : whole.draws) e.hash(shape_at(i, step).name).raw(lies(i).data(), sizeof(std::array<double, 12>));
      const ir::Hash name = e.done();
      if (!out.skins.contains(name))
        out.skins.emplace(name, skin(name, [&] {
          std::vector<std::pair<const Solid*, std::array<double, 12>>> pieces;
          for (const U i : whole.draws) pieces.push_back({&shape_at(i, step).body->solid, lies(i)});
          return skin_of(pieces);
        }));
      return name;
    };
    scene::BlockArray<Draw3> draws;
    for (U c = 0; c < cut.size(); ++c) {
      if (cut[c].empty()) continue;
      const scene::Cutter& cutter = s.cutters[c];
      const Fineness fine = fineness_of(d, cutter, height);
      std::size_t all = cutter.place.size();
      for (const U n : cut[c])
        for (const U i : wholes[n].draws) {
          const Draw3& w = s.draw(i);
          all = std::max({all, w.model.size(), w.kind == Draw3::Kind::Kernel && w.kernel.leaf_count ? w.kernel.params.size() / w.kernel.leaf_count : 1});
        }
      std::vector<Face> found;
      std::map<std::tuple<U, ir::Hash, Vec3, ir::Hash>, std::size_t> where;  // in `found`, by the draw, the mesh, where that lies and the skin
      // Where nothing slides in the shutter one face serves all of it, made where they lie at the first step.
      const std::size_t made_at = slides(s, cutter, cut[c], wholes, all) ? all : 1;
      for (std::size_t k = 0; k < made_at; ++k) {
        std::vector<Part> parts;
        std::vector<U> which;
        for (const U n : cut[c]) {
          const std::vector<U>& of = wholes[n].draws;
          Part p;
          Reach reach;
          Grid grid;
          for (const U i : of)
            if (const auto into = scene::into_cutter(cutter, s.draw(i), k)) {
              const Body& body = *shape_at(i, k).body;
              reach.add(cutter.shape, *into, body), grid.reach(*into, body);
              p.pieces.push_back({&body.solid, *into});
            }
          if (p.pieces.size() < of.size() || !reach.may_cross(cutter.shape)) continue;
          const Draw3& w = s.draw(of[0]);
          p.volume = of.size() == 1 ? std::abs(p.pieces[0].solid->volume() * determinant(scene::cutter_place(scene::step_of(w.model, k))))
                                    : std::abs(volume(p.pieces) * determinant(scene::cutter_place(scene::step_of(cutter.place, k))));
          for (Piece& piece : p.pieces) piece.to_cutter = settled(piece.to_cutter, grid);
          for (const U other : w.cut_by) {
            if (other == c) continue;
            const scene::Cutter& that = s.cutters[other];
            Reach meets;
            Grid on;
            std::optional<Affine> there;
            for (const U i : of)
              if (const auto into = scene::into_cutter(that, s.draw(i), k)) {
                meets.add(that.shape, *into, *shape_at(i, k).body), on.reach(*into, *shape_at(i, k).body);
                if (i == of[0]) there = into;
              }
            if (there && meets.may_meet(that.shape)) p.others.push_back({that.shape, after(settled(*there, on), inverse(p.pieces[0].to_cutter))});
          }
          parts.push_back(std::move(p)), which.push_back(n);
        }
        if (parts.empty()) continue;
        by_rank(parts);
        scene::Encoder e("palladion.cuts.faces.v2");
        e.u8(std::uint8_t(cutter.shape)).raw(&fine, sizeof fine).count(parts);
        for (std::size_t n = 0; n < parts.size(); ++n) {
          const Part& p = parts[n];
          e.count(p.pieces);
          for (std::size_t i = 0; i < p.pieces.size(); ++i) e.hash(shape_at(wholes[which[n]].draws[i], k).name).raw(p.pieces[i].to_cutter.data(), sizeof(Affine));
          e.raw(&p.volume, sizeof p.volume).count(p.others);
          for (const Part::Other& o : p.others) e.u8(std::uint8_t(o.shape)).raw(o.to_other.data(), sizeof o.to_other);
        }
        const ir::Hash key = e.done();
        const auto made = meshes.get(key, [&] { return make(cutter.shape, parts, fine); }, [](const Meshes& m) {
          std::size_t n = sizeof m;
          for (const auto& i : m) n += sizeof i + (i ? i->data->size() : 0);
          return n;
        });
        for (std::size_t n = 0; n < parts.size(); ++n) {
          const auto& mesh = (*made)[n];
          if (!mesh) continue;
          const U draw = wholes[which[n]].draws[0];
          const auto shader = worn(s.draw(draw));
          const ir::Hash skin = shader && shader->reads_depth ? skin_at(wholes[which[n]], k) : ir::Hash{};
          const auto [at, is_new] = where.try_emplace({draw, mesh->hash, mesh->about, skin}, found.size());
          if (is_new) found.push_back({draw, *mesh, {}, shader, skin});
          found[at->second].at.push_back(k);
        }
      }
      if (made_at == 1)
        for (Face& f : found)
          for (std::size_t k = 1; k < all; ++k) f.at.push_back(k);
      // A new triangulation is still the same face. Only a section missing altogether at some instant
      // comes or goes. Neither the time nor the light of a transient section follows from a pair of views.
      if (made_at > 1) {
        std::map<U, std::size_t> seen;
        for (const Face& f : found) seen[f.draw] += f.at.size();
        for (const auto& entry : seen) if (entry.second != all) out.refusal = Refusal::Transient;
      }
      for (const Face& f : found) {
        const Draw3& w = s.draw(f.draw);
        Draw3& face = draws.emplace_back();
        face.mesh = f.mesh.hash;
        if (made_at > 1) face.cap_on = Draw3::Cap{c, f.draw};
        const auto stands = [&](std::size_t k) {
          scene::Pose p = scene::step_of(cutter.place, k);
          p.at = mapped(cutter.exact.empty() ? scene::cutter_place(p) : scene::step_of(cutter.exact, k), f.mesh.about);
          return p;
        };
        if (f.at.size() == all && cutter.place.size() == 1) {
          face.model.push_back(stands(0));
        } else {  // flattened to nothing at the steps of others
          face.model.resize(all > 1 && f.at.size() == all ? cutter.place.size() : steps);
          for (std::size_t k = 0; k < face.model.size(); ++k)
            if (f.at.size() == all || std::ranges::binary_search(f.at, k)) face.model[k] = stands(k);
            else face.model[k].at = scene::step_of(cutter.place, k).at;
        }
        auto& [c, shines, known] = looks[f.draw];
        if (!known) c = colour(w, resources), shines = glow(w, resources), known = true;
        face.material.base_color = {c[0], c[1], c[2], w.material.base_color[3]};
        face.material.roughness = w.material.roughness, face.material.metalness = w.material.metalness;
        face.material.emission = shines;
        face.translucent = w.translucent, face.glass = w.glass, face.domain = w.domain;
        face.double_sided = w.translucent, face.casts_shadows = w.casts_shadows, face.entity = w.entity, face.fleeting = true;
        if (f.shader) face.shader = f.shader, face.inside_of = f.draw, face.skin = f.skin;
        out.of.push_back(f.draw), out.brings.push_back(f.mesh);
      }
    }
    if (!draws.empty()) out.run = scene::make_run3(std::move(draws));
    return out;
  }

  /// The volumes' order in place of the volumes: those that differ by rounding alone are equal in every frame.
  static void by_rank(std::vector<Part>& parts) {
    std::vector<U> order(parts.size());
    for (U k = 0; k < order.size(); ++k) order[k] = k;
    std::ranges::stable_sort(order, {}, [&](U k) { return parts[k].volume; });
    std::vector<double> rank(parts.size());
    double at = 0;
    for (std::size_t k = 0; k < order.size(); ++k) {
      if (k && parts[order[k]].volume > parts[order[k - 1]].volume * (1 + 1e-5)) ++at;
      rank[order[k]] = at;
    }
    for (std::size_t k = 0; k < parts.size(); ++k) parts[k].volume = rank[k];
  }

  /// The scene with the faces after its own draws.
  static std::shared_ptr<const scene::Scene3> with(const scene::Scene3& s, const Added& added) {
    auto out = std::make_shared<scene::Scene3>(s);
    const U first = U(s.draw_count);
    out->cut_steps = added.refusal;
    if (!added.run) return out;
    out->add(added.run);
    // The lamps have to do with a face as they have with its body.
    if (!s.lamps_of.empty()) {
      std::vector<std::uint16_t> of;
      for (const U body : added.of) of.push_back(s.lamps_of[body]);
      out->lamps_of.insert(out->lamps_of.begin() + first, of.begin(), of.end());
    }
    for (scene::Lamp& l : out->lamps)
      if (!l.stands_in.empty())
        for (U k = 0; k < added.of.size(); ++k)
          if (std::ranges::binary_search(s.lamps[std::size_t(&l - out->lamps.data())].stands_in, added.of[k])) l.stands_in.push_back(first + k);
    out->hash = scene::Encoder("palladion.cuts.scene.v1").hash(s.hash).hash(added.run->hash).done();
    return out;
  }

  scene::KeyView faced(const scene::KeyView& view, const ResourceFn& resources, U height, const PointsFn& points, std::vector<Mesh>& brings) {
    const auto& s = view.seen->scene3;
    if (!s || s->cutters.empty()) return view;
    const ir::Hash name = scene::Encoder("palladion.cuts.key.v1").hash(view.seen->digest).u32(height).done();
    const auto kept = keys.get(name, [&] {
      Key k;
      Added a = add(*view.seen, resources, height, points);
      if (!a.run) return k.seen = view.seen, k;
      auto seen = std::make_shared<scene::FrameDescription>(*view.seen);
      seen->scene3 = with(*s, a);
      scene::seal(*seen);
      k.seen = std::move(seen), k.brings = std::move(a.brings);
      return k;
    }, [](const Key& k) {
      std::size_t n = sizeof k + (k.brings.empty() ? 0 : sizeof *k.seen + k.seen->scene3->runs.back().run->draws.size() * sizeof(Draw3));
      for (const Mesh& m : k.brings) n += sizeof m + m.data->size();
      return n;
    });
    brings.insert(brings.end(), kept->brings.begin(), kept->brings.end());
    return {kept->seen, view.origin};
  }
};

Faced::Faced() : impl_(std::make_unique<Impl>()) {}
Faced::~Faced() = default;
std::size_t Faced::bytes() const { return impl_->bodies.bytes() + impl_->meshes.bytes() + impl_->keys.bytes() + impl_->skins.bytes(); }

Faced::Frame Faced::of(std::shared_ptr<const scene::FrameDescription> d, ResourceFn resources, U height, const PointsFn& points) {
  if (!d || !d->scene3 || d->scene3->cutters.empty() ||
      std::ranges::none_of(d->scene3->runs, [](const scene::Scene3::Placed& p) { return p.run->cut; }))
    return {std::move(d), std::move(resources)};
  Impl::Added added = impl_->add(*d, resources, height, points);
  auto out = std::make_shared<scene::FrameDescription>(*d);
  if (added.run || added.refusal != Impl::Refusal::None) out->scene3 = Impl::with(*d->scene3, added);
  if (d->around) {
    auto around = std::make_shared<scene::Around>(*d->around);
    for (scene::KeyView& k : around->keys) k = impl_->faced(k, resources, height, points, added.brings);
    for (std::size_t n = 0; n < added.of.size(); ++n) {
      const U draw = added.of[n], own = d->scene3->draw_count + U(n);
      const std::uint8_t still = around->still.at(draw);
      around->still.push_back(still);
      const auto box = std::ranges::find(around->moving, draw, &scene::Around::Box::draw);
      if (!still && box != around->moving.end()) {
        const float loose = box->loose;
        around->moving.push_back({own, added.brings[n].lo, added.brings[n].hi, loose});
      }
    }
    if (added.run) around->hash = scene::Encoder("palladion.cuts.around.v1").hash(around->hash).hash(added.run->hash).done();
    out->around = std::move(around);
  }
  scene::seal(*out);
  auto brought = std::make_shared<std::map<ir::Hash, std::shared_ptr<const Bytes>>>(std::move(added.skins));
  for (Mesh& m : added.brings) brought->emplace(m.hash, std::move(m.data));
  ResourceFn both = resources.with_bytes([brought, inner = resources](const ir::Hash& id) {
    if (const auto at = brought->find(id); at != brought->end()) return std::span<const std::uint8_t>(*at->second);
    return inner ? inner(id) : std::span<const std::uint8_t>{};
  });
  return {std::move(out), std::move(both)};
}

}  // namespace palladion::render::cuts
