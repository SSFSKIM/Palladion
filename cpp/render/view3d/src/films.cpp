#include "films.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

#include "palladion/ir/hash.h"

namespace palladion::render::view3d {
namespace {

using U = std::uint32_t;
using Vec3 = std::array<double, 3>;

Vec3 sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 cross(const Vec3& a, const Vec3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 scaled(const Vec3& a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }

// A mesh in one plane, its triangles all wound the same way, with one normal.
struct Sheet {
  Vec3 from{}, across{}, up{};  // a point of the plane and two directions in it: across x up is the side that triangles wind to
  Vec3 normal{};                // the vertices' own
  std::vector<std::array<Vec3, 2>> edges;  // of one triangle alone
};

std::map<std::string, int> refused;  // trial
std::optional<Sheet> sheet_of(std::span<const std::uint8_t> bytes) {
  const auto& mesh = *flatbuffers::GetRoot<schema::MeshData>(bytes.data());
  const auto& p = *mesh.positions();
  const auto& index = *mesh.indices();
  const U triangles = index.size() / 3;
  if (std::getenv("FILMS_SAY")) std::fprintf(stderr, "mesh of %u triangles, %u vertices\n", triangles, p.size() / 3);
  if (triangles > 2'000'000) return ++refused["mesh big"], std::nullopt;
  const auto at = [&](U i) { return Vec3{double(float(p[3 * i])), double(float(p[3 * i + 1])), double(float(p[3 * i + 2]))}; };
  // The plane of the largest triangle.
  Vec3 n{}, lo = at(index[0]), hi = lo;
  double most = 0;
  U largest = 0;
  for (U t = 0; t < triangles; ++t) {
    const Vec3 a = at(index[3 * t]), b = at(index[3 * t + 1]), c = at(index[3 * t + 2]), m = cross(sub(b, a), sub(c, a));
    if (const double l = dot(m, m); l > most) most = l, n = m, largest = t;
    for (const Vec3& v : {a, b, c})
      for (std::size_t k = 0; k < 3; ++k) lo[k] = std::min(lo[k], v[k]), hi[k] = std::max(hi[k], v[k]);
  }
  if (!(most > 0)) return ++refused["mesh empty"], std::nullopt;
  n = scaled(n, 1 / std::sqrt(most));
  Sheet s;
  s.from = at(index[3 * largest]);
  const double size = std::sqrt(dot(sub(hi, lo), sub(hi, lo)));
  const Vec3 first = sub(at(index[3 * largest + 1]), s.from);
  s.across = scaled(first, size / std::sqrt(dot(first, first)));
  s.up = cross(n, s.across);
  for (U i : index)
    if (std::fabs(dot(sub(at(i), s.from), n)) > 1e-5 * size) return ++refused["mesh " + std::to_string(int(std::floor(std::log10(std::fabs(dot(sub(at(i), s.from), n)) / size))))], std::nullopt;
  s.normal = n;
  if (const auto* q = mesh.normals(); q && q->size()) {
    const auto normal = [&](U i) { return Vec3{(*q)[3 * i], (*q)[3 * i + 1], (*q)[3 * i + 2]}; };
    s.normal = normal(index[0]);
    double spread = 0;
    for (U i : index) {
      const Vec3 d = sub(normal(i), s.normal);
      spread = std::max(spread, dot(d, d));
      if (dot(d, d) > 2.5e-7 * dot(s.normal, s.normal) && !std::getenv("FILMS_ANY")) {
        return ++refused["mesh normals"], std::nullopt;
      }
    }
    std::fprintf(stderr, "spread %.2g of %u triangles, normal %.3f %.3f %.3f, face %.3f %.3f %.3f\n", std::sqrt(spread), triangles, s.normal[0], s.normal[1], s.normal[2], n[0], n[1], n[2]);
  }
  std::map<Vec3, U> places;
  std::unordered_map<std::uint64_t, int> open;
  std::vector<Vec3> place;
  for (U t = 0; t < triangles; ++t) {
    const Vec3 v[3] = {at(index[3 * t]), at(index[3 * t + 1]), at(index[3 * t + 2])};
    if (const double side = dot(cross(sub(v[1], v[0]), sub(v[2], v[0])), n); side <= 0) {
      if (side < -1e-12 * size * size) return std::fprintf(stderr, "side %g of %g at %u of %u\n", side, size * size, t, triangles), ++refused["mesh sides"], std::nullopt;
      continue;
    }
    U id[3];
    for (int k = 0; k < 3; ++k) {
      const auto [it, fresh] = places.try_emplace(v[k], U(place.size()));
      if (fresh) place.push_back(v[k]);
      id[k] = it->second;
    }
    for (int k = 0; k < 3; ++k) {
      const U a = id[k], b = id[(k + 1) % 3];
      open[std::uint64_t(std::min(a, b)) << 32 | std::max(a, b)] += a < b ? 1 : -1;
    }
  }
  for (const auto& [key, n] : open)
    for (int k = 0; k < std::abs(n); ++k) {
      const Vec3 a = place[key >> 32], b = place[key & 0xffffffffu];
      s.edges.push_back(n > 0 ? std::array{a, b} : std::array{b, a});
    }
  return s;
}

// A trial's store, for the process.
const Sheet* sheet(const ir::Hash& mesh, const ResourceFn& resources) {
  static std::mutex m;
  static std::map<ir::Hash, std::optional<Sheet>> all;
  std::lock_guard l(m);
  auto it = all.find(mesh);
  if (it == all.end()) it = all.emplace(mesh, sheet_of(resources(mesh))).first;
  return it->second ? &*it->second : nullptr;
}

struct Touched {
  int first, last;  // 8 x 8s of the row that an edge comes near
  int turn;         // of the way round, where it crosses the row's middle
};

}  // namespace

std::shared_ptr<const Films> find_films(const PreparedView& v, U step, const scene::CameraStep& camera, U width, U height, const ResourceFn& resources) {
  constexpr double kNear = 1. / 16;  // px, of a corner that the raster rounds
  constexpr U kLeast = 8;            // 8 x 8s that make a film worth a record
  auto out = std::make_shared<Films>();
  const int wide = int((width + 7) / 8), tall = int((height + 7) / 8);
  std::vector<std::vector<Touched>> rows(static_cast<std::size_t>(tall));
  std::vector<std::array<double, 3>> corner;
  for (auto it = v.translucent.rbegin(); it != v.translucent.rend() && out->films.size() < Films::kMost; ++it) {
    const U draw = *it;
    const DrawRecord& r = v.records[std::size_t(step) * v.record_count + draw];
    if (v.surface(draw) || r.meta[3]) { ++refused["formula or value"]; continue; }
    const Sheet* s = sheet(v.meshes[draw], resources);
    if (!s) { ++refused["not flat"]; continue; }
    const auto clip = [&](const Vec3& p, double w) {
      std::array<double, 4> c;
      for (std::size_t k = 0; k < 4; ++k) c[k] = double(r.mvp[k]) * p[0] + double(r.mvp[4 + k]) * p[1] + double(r.mvp[8 + k]) * p[2] + double(r.mvp[12 + k]) * w;
      return c;
    };
    // The plane's own coordinates to clip, and back from the picture's to its depth.
    const auto a = clip(s->from, 1), b = clip(s->across, 0), c = clip(s->up, 0);
    const Vec3 A{a[0], a[1], a[3]}, B{b[0], b[1], b[3]}, C{c[0], c[1], c[3]};
    const double det = dot(A, cross(B, C));
    const bool front = det > 0;
    if (det == 0 || (!v.double_sided[draw] && front == (r.meta[1] != 0))) { ++refused[det == 0 ? "edge on" : "culled"]; continue; }
    // z = a[2] i + b[2] j + c[2] k over the row of the inverse that gives (i, j, k) from (x, y, 1) w.
    const Vec3 ia = scaled(cross(B, C), 1 / det), ib = scaled(cross(C, A), 1 / det), ic = scaled(cross(A, B), 1 / det);
    Vec3 z;
    for (std::size_t k = 0; k < 3; ++k) z[k] = a[2] * ia[k] + b[2] * ib[k] + c[2] * ic[k];
    // Its outline by rows of 8 x 8s.
    bool whole = true;
    int top = tall, low = -1;
    corner.clear();
    for (const auto& e : s->edges)
      for (const Vec3& p : e) {
        const auto q = clip(p, 1);
        whole = whole && q[3] > 0 && q[2] >= 0 && q[2] <= q[3];
        corner.push_back({(q[0] / q[3] * .5 + .5) * width, (.5 - q[1] / q[3] * .5) * height, 0});
      }
    if (!whole) { ++refused["cut by near or far"]; continue; }
    for (std::size_t e = 0; e < corner.size(); e += 2) {
      const auto& p = corner[e];
      const auto& q = corner[e + 1];
      const double y0 = std::min(p[1], q[1]) - kNear, y1 = std::max(p[1], q[1]) + kNear;
      const int from = int(std::clamp(std::floor(y0 / 8), 0., double(tall))), to = int(std::clamp(std::floor(y1 / 8), -1., double(tall - 1)));
      const double slope = q[1] != p[1] ? (q[0] - p[0]) / (q[1] - p[1]) : 0;
      for (int row = from; row <= to; ++row) {
        double x0 = std::min(p[0], q[0]), x1 = std::max(p[0], q[0]);
        if (q[1] != p[1]) {  // the part of it in the row
          const double u = p[0] + (8. * row - kNear - p[1]) * slope, w = p[0] + (8. * row + 8 + kNear - p[1]) * slope;
          x0 = std::max(x0, std::min(u, w)), x1 = std::min(x1, std::max(u, w));
        }
        const double middle = 8. * row + 4;
        const int turn = (p[1] <= middle) == (q[1] <= middle) ? 0 : p[1] <= middle ? 1 : -1;
        rows[std::size_t(row)].push_back({int(std::floor(std::clamp((x0 - kNear) / 8, -1., double(wide)))),
                                          int(std::floor(std::clamp((x1 + kNear) / 8, -1., double(wide)))), turn});
        top = std::min(top, row), low = std::max(low, row);
      }
    }
    const std::size_t had = out->spans.size();
    U covered = 0;
    for (int row = top; row <= low; ++row) {
      auto& t = rows[std::size_t(row)];
      std::ranges::sort(t, {}, &Touched::first);
      int turns = 0, end = -1;
      for (const Touched& x : t) {
        if (std::abs(turns) == 1)
          for (int u = std::max(end + 1, 0); u < x.first; u += int(abi::kSpanBins)) {
            const U n = std::min(U(x.first - u), abi::kSpanBins);
            out->spans.push_back({U(row) << 16 | U(u), U(out->films.size()) << 16 | (n - 1)});
            covered += n;
          }
        turns += x.turn, end = std::max(end, x.last);
      }
      t.clear();
    }
    if (std::getenv("FILMS_SAY")) std::fprintf(stderr, "draw %u edges %zu covered %.4f %s normal %.3f %.3f %.3f alpha %.3f flags %u\n", draw, s->edges.size(), covered * 64. / (double(width) * height), covered < kLeast ? "small" : "", s->normal[0], s->normal[1], s->normal[2], r.base[3], r.meta[0]);
    if (covered < kLeast) {
      out->spans.resize(had);
      ++refused["small"];
      continue;
    }
    // From the picture's middle, in pixels: x = 2 px / width, y = -2 py / height.
    abi::Film f{{float(z[0] * 2 / width), float(z[1] * -2 / height), float(z[2])}, draw, {}, front};
    for (std::size_t k = 0; k < 3; ++k)
      f.normal[k] = float(double(r.normal[k]) * s->normal[0] + double(r.normal[4 + k]) * s->normal[1] + double(r.normal[8 + k]) * s->normal[2]);
    out->films.push_back(f);
  }
  if (std::getenv("FILMS_SAY")) { std::string t; for (const auto& [k, n] : refused) t += k + " " + std::to_string(n) + ", "; std::fprintf(stderr, "refused: %s\n", t.c_str()); refused.clear(); }
  if (out->films.empty()) return nullptr;
  const SurfaceCamera eye = surface_camera(camera, width, height);
  for (std::size_t k = 0; k < 3; ++k) {
    out->sight.across[k] = eye.across[k], out->sight.down[k] = eye.down[k];
    out->sight.ahead[k] = eye.ahead[k] + eye.across[k] * .5f * float(width) + eye.down[k] * .5f * float(height);
  }
  return out;
}

}  // namespace palladion::render::view3d
