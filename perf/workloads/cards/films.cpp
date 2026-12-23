// pld-films-count: the see-through surfaces of a 3D scene by shape, and how many of each lie over a pixel.
//
//   pld-films-count PACKAGE FIRST COUNT STRIDE
//
// A line of JSON a frame. `polygon`: all of a draw's triangles lie in one plane and fill a convex outline of at most eight
// edges; `flat`: in one plane, any outline; `closed`: a mesh of few triangles that is not flat; `curved`: any other mesh;
// `formula`: a surface given as a formula. `layers` are means over the picture, on a grid of 480 x 270, before hiding.
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/frame_program.h"
#include "palladion/schema/resources_generated.h"

using namespace palladion;
using namespace palladion::render;
using U = std::uint32_t;
using V3 = std::array<double, 3>;
V3 sub(V3 a, V3 b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 cross(V3 a, V3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double dot(V3 a, V3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

struct Shape {
  std::string kind;
  std::vector<V3> at;  // three a triangle
};
Shape shape_of(std::span<const std::uint8_t> bytes) {
  const auto& mesh = *flatbuffers::GetRoot<schema::MeshData>(bytes.data());
  Shape s;
  for (const U i : *mesh.indices()) s.at.push_back({mesh.positions()->Get(3 * i), mesh.positions()->Get(3 * i + 1), mesh.positions()->Get(3 * i + 2)});
  V3 lo = s.at[0], hi = s.at[0], n{};
  for (const auto& p : s.at)
    for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], p[k]), hi[k] = std::max(hi[k], p[k]);
  const double size = std::sqrt(dot(sub(hi, lo), sub(hi, lo)));
  double area = 0;
  for (std::size_t t = 0; t < s.at.size(); t += 3) {
    const auto c = cross(sub(s.at[t + 1], s.at[t]), sub(s.at[t + 2], s.at[t]));
    if (dot(c, c) > dot(n, n)) n = c;
    area += std::sqrt(dot(c, c)) / 2;
  }
  const double len = std::sqrt(dot(n, n));
  bool flat = len > 0;
  for (const auto& p : s.at) flat = flat && std::fabs(dot(sub(p, s.at[0]), n)) / len < 1e-5 * size;
  if (!flat) return s.kind = s.at.size() <= 36 ? "closed" : "curved", s;
  // The convex hull in the plane, against the area.
  const int u = std::fabs(n[0]) > std::max(std::fabs(n[1]), std::fabs(n[2])) ? 1 : 0, v = std::fabs(n[2]) >= std::max(std::fabs(n[0]), std::fabs(n[1])) ? 1 : 2;
  std::vector<std::array<double, 2>> q;
  for (const auto& p : s.at) q.push_back({p[u], p[v]});
  std::ranges::sort(q);
  q.erase(std::unique(q.begin(), q.end()), q.end());
  std::vector<std::array<double, 2>> h;
  const auto turn = [](auto a, auto b, auto c) { return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]); };
  for (int pass = 0; pass < 2; ++pass) {
    const std::size_t base = h.size();
    for (const auto& p : q) {
      while (h.size() >= base + 2 && turn(h[h.size() - 2], h.back(), p) <= 1e-9 * size * size) h.pop_back();
      h.push_back(p);
    }
    h.pop_back();
    std::ranges::reverse(q);
  }
  double hull = 0;
  for (std::size_t i = 0; i < h.size(); ++i) hull += h[i][0] * h[(i + 1) % h.size()][1] - h[i][1] * h[(i + 1) % h.size()][0];
  const int w = 3 - u - v;
  hull = std::fabs(hull) / 2 * len / std::fabs(n[w]);
  s.kind = h.size() <= 8 && std::fabs(hull - area) < 1e-3 * hull ? "polygon" : "flat";
  return s;
}

int main(int argc, char** argv) try {
  if (argc != 5) throw std::runtime_error("usage: pld-films-count PACKAGE FIRST COUNT STRIDE");
  constexpr int W = 480, H = 270;
  ir::Diagnostics said;
  const auto opened = scene::OpenedScene::open_file(argv[1], said);
  if (!opened || said.has_errors()) throw std::runtime_error("no such package");
  schema::PresetSettingsT settings;
  settings.output_width = 1920, settings.output_height = 1080, settings.shutter_steps = 1, settings.shutter_angle = 360;
  const view3d::ResourceFn resources = [&](const ir::Hash& id) { return opened->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); };
  view3d::ShapeCache shapes;
  scene::Worker worker(opened);
  std::map<ir::Hash, Shape> meshes;
  for (int n = 0; n < std::stoi(argv[3]); ++n) {
    const auto d = worker.describe(U(std::stoi(argv[2]) + n * std::stoi(argv[4])), eval::Shutter::of(settings), said);
    if (!d || !d->scene3) throw std::runtime_error("a frame is not described");
    const auto p = view3d::prepare_view(*d, settings, resources, shapes);
    struct Sum {
      int draws = 0, lit = 0, by_value = 0;
      double layers = 0;
      std::size_t triangles = 0;
    };
    std::map<std::string, Sum> sums;
    for (const U k : p.translucent) {
      const auto& draw = d->scene3->draws[k];
      if (draw.kind == scene::Draw3::Kind::Kernel) {
        ++sums["formula"].draws;
        continue;
      }
      auto it = meshes.find(draw.mesh);
      if (it == meshes.end()) it = meshes.emplace(draw.mesh, shape_of(resources(draw.mesh))).first;
      const auto& s = it->second;
      auto& sum = sums[s.kind];
      ++sum.draws, sum.lit += draw.domain == schema::RadiometricDomain::SceneReferred, sum.by_value += bool(draw.color_by), sum.triangles += s.at.size() / 3;
      const float* m = p.records[k].mvp;
      std::size_t inside = 0;
      for (std::size_t t = 0; t < s.at.size(); t += 3) {
        V3 c[3];
        for (int i = 0; i < 3; ++i) {
          const auto& q = s.at[t + std::size_t(i)];
          const auto row = [&](int r) { return m[r] * q[0] + m[4 + r] * q[1] + m[8 + r] * q[2] + m[12 + r]; };
          c[i] = {row(0), row(1), row(3)};
        }
        const V3 e[3] = {cross(c[1], c[2]), cross(c[2], c[0]), cross(c[0], c[1])};
        int x0 = 0, x1 = W, y0 = 0, y1 = H;
        if (c[0][2] > 0 && c[1][2] > 0 && c[2][2] > 0) {
          double lx = 1e9, hx = -1e9, ly = 1e9, hy = -1e9;
          for (const auto& q : c) lx = std::min(lx, q[0] / q[2]), hx = std::max(hx, q[0] / q[2]), ly = std::min(ly, -q[1] / q[2]), hy = std::max(hy, -q[1] / q[2]);
          x0 = int(std::clamp((lx + 1) * W / 2 - 1, 0., double(W))), x1 = int(std::clamp((hx + 1) * W / 2 + 1, 0., double(W)));
          y0 = int(std::clamp((ly + 1) * H / 2 - 1, 0., double(H))), y1 = int(std::clamp((hy + 1) * H / 2 + 1, 0., double(H)));
        }
        const double det = dot(c[0], e[0]);
        for (int y = y0; y < y1; ++y)
          for (int x = x0; x < x1; ++x) {
            const V3 to{(x + .5) * 2 / W - 1, 1 - (y + .5) * 2 / H, 1};
            bool in = true;
            for (const auto& q : e) in = in && dot(q, to) * det > 0;
            inside += in;
          }
      }
      sum.layers += double(inside) / W / H;
    }
    std::cout << "{\"frame\":" << std::stoi(argv[2]) + n * std::stoi(argv[4]) << ",\"opaque\":" << p.opaque.size();
    for (const auto& [name, s] : sums)
      std::cout << ",\"" << name << "\":{\"draws\":" << s.draws << ",\"lit\":" << s.lit << ",\"by_value\":" << s.by_value << ",\"triangles\":" << s.triangles << ",\"layers\":" << s.layers << "}";
    std::cout << "}" << std::endl;
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-films-count: " << e.what() << '\n';
  return 1;
}
