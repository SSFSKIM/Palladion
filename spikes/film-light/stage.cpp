// pld-film-stage: a stretch of a package's frames as the light study's program reads it (stage.md): what C9's exact renderer
// takes from the package at every moment of every frame's shutter, triangles, places, materials, lamps, camera.
//
//   pld-film-stage PACKAGE FIRST COUNT MOMENTS ANGLE OUT
//
// Frame f's moment m is the middle of the m-th of MOMENTS equal parts of a shutter open for ANGLE of 360 degrees. Materials,
// exposure and background are held as they are at the frame's opening. A formula surface is its u_samples by v_samples.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

#include "../../tests/reference/include/palladion/reference/image.h"
#include "package.h"
#include "palladion/eval/opened_package.h"

using namespace palladion;
using namespace palladion::reference;
namespace rs = palladion::reference::scene;
using U = std::uint32_t;

namespace {
template <class T>
void put(const std::string& path, const std::vector<T>& v) {
  std::ofstream o(path, std::ios::binary);
  o.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * sizeof(T)));
  if (!o.good()) throw std::runtime_error("not written: " + path);
}
U octahedral(const rs::Vec& n0) {
  const double s = std::fabs(n0.x) + std::fabs(n0.y) + std::fabs(n0.z);
  double x = n0.x / s, y = n0.y / s;
  if (n0.z < 0) { const double a = (1 - std::fabs(y)) * (x >= 0 ? 1 : -1), b = (1 - std::fabs(x)) * (y >= 0 ? 1 : -1); x = a, y = b; }
  const auto q = [](double v) { return U(std::int32_t(std::lround(std::clamp(v, -1., 1.) * 32767))) & 0xffffu; };
  return q(x) | q(y) << 16;
}
U color10(const rs::Vec& c) {
  const auto q = [](double v) { return U(std::lround(std::sqrt(std::clamp(v, 0., 1.)) * 1023)); };
  return q(c.x) | q(c.y) << 10 | q(c.z) << 20;
}
struct Vertex { float p[3]; U normal, color; float uv[2]; float pad; };
struct Shape { U first_vertex, vertices, first_index, triangles; };
struct Body { U node, material, flags, pad; };
struct Material { float v[32]; };
struct Lamp { float at[3]; float kind; float x[3]; float size; float y[3]; float flags; float light[3]; float pad0; float way[3]; float pad1; };
struct Camera { float origin[3], perspective, ahead[3], near, across[3], exposure, down[3], aperture, focus, shift[2], pad; };
struct Sky { float overhead[4], horizon[4], ground[4], background[4], fill[4], lean[4]; };
void set(float* to, const rs::Vec& v) { to[0] = float(v.x), to[1] = float(v.y), to[2] = float(v.z); }
}  // namespace

int main(int argc, char** argv) try {
  if (argc != 7) throw std::invalid_argument("usage: pld-film-stage PACKAGE FIRST COUNT MOMENTS ANGLE OUT");
  const auto number = [&](int i) { return std::stoll(argv[i]); };
  const std::int64_t first = number(2), count = number(3), moments = number(4), angle = number(5);
  const std::string out = argv[6];
  std::filesystem::create_directories(out);
  ir::Diagnostics said;
  const auto package = eval::OpenedPackage::open(reference::read_file(argv[1]), said);
  const eval::SceneEvaluator* evaluator = package ? package->evaluator(said) : nullptr;
  if (!evaluator) { for (const auto& i : said.items()) std::fprintf(stderr, "%s\n", i.message.c_str()); throw std::runtime_error("the package was refused"); }
  rs::Choices choices;
  choices.grid = true, choices.width = 1920, choices.height = 1080, choices.threads = 16;
  choices.leave_out = {"overlay", "card", "curve-in-space", "surface-lines", "frame-effect"};
  rs::Reader reader(package->container(), *evaluator, choices);

  std::vector<Vertex> vertices;
  std::vector<U> indices;
  std::vector<Shape> shapes;
  std::map<const void*, U> of;                                  // a shape by its address: all are kept alive in `kept`
  std::vector<std::shared_ptr<const rs::Shape>> kept;
  std::map<std::string, U> triangles_of;                        // equal lists of triangles are one
  std::vector<Body> bodies;
  std::map<std::pair<U, std::string>, U> body_of;
  struct Instant { std::map<U, std::pair<U, std::array<float, 12>>> worn; std::vector<Lamp> lamps; Camera camera; Sky sky; };
  std::vector<Instant> instants;
  std::vector<std::vector<Material>> materials;                 // by frame, by body
  std::string look;
  const auto shape_of = [&](const rs::Body& b) {
    // A palette's colours are baked to the corners, so a shape is one with its palette's body.
    const auto [at, fresh] = of.try_emplace(b.shape.get(), U(shapes.size()));
    if (!fresh) return at->second;
    kept.push_back(b.shape);
    const rs::Shape& s = *b.shape;
    Shape o{U(vertices.size()), 0, 0, U(s.triangles.size())};
    const bool flat = s.normals.empty();
    std::vector<std::array<U, 3>> corners;
    const auto add = [&](U k, const rs::Vec& n) {
      Vertex v{};
      set(v.p, s.points[k]);
      const double size = rs::length(n);
      v.normal = octahedral(size > 0 && std::isfinite(size) ? n / size : rs::Vec{0, 0, 1});
      v.color = b.palette && !s.values.empty() ? color10(b.palette->color(s.values[k], b.color)) : !s.colors.empty() ? color10(s.colors[k]) : ~0u;
      if (!s.uvs[0].empty()) v.uv[0] = float(s.uvs[0][k][0]), v.uv[1] = float(s.uvs[0][k][1]);
      vertices.push_back(v);
    };
    if (flat) {
      for (const auto& t : s.triangles) {
        const rs::Vec n = rs::cross(s.points[t[1]] - s.points[t[0]], s.points[t[2]] - s.points[t[0]]);
        const U at0 = U(vertices.size()) - o.first_vertex;
        for (const U k : t) add(k, n);
        corners.push_back({at0, at0 + 1, at0 + 2});
      }
    } else {
      for (U k = 0; k < s.points.size(); ++k) add(k, s.normals[k]);
      corners = s.triangles;
    }
    o.vertices = U(vertices.size()) - o.first_vertex;
    std::string key(reinterpret_cast<const char*>(corners.data()), corners.size() * 12);
    const auto [same, unseen] = triangles_of.try_emplace(std::move(key), U(indices.size()));
    if (unseen) for (const auto& t : corners) indices.insert(indices.end(), t.begin(), t.end());
    o.first_index = same->second;
    shapes.push_back(o);
    return at->second;
  };
  for (std::int64_t f = first; f < first + count; ++f) {
    const std::int64_t opens = evaluator->grid().frame_start(f), length = (evaluator->grid().frame_start(f + 1) - opens) * angle / 360;
    materials.emplace_back();
    for (std::int64_t m = 0; m < moments; ++m) {
      const rs::Reading read = reader.at(opens + length * (2 * m + 1) / (2 * moments), opens);
      const rs::World& w = read.world;
      look = w.look;
      Instant now;
      for (const rs::Body& b : w.bodies) {
        const auto [at, fresh] = body_of.try_emplace({b.node, b.name}, U(bodies.size()));
        if (fresh) bodies.push_back({b.node, at->second, (b.double_sided ? 1u : 0u) | (b.casts_shadows ? 2u : 0u) | (b.display_referred ? 4u : 0u), 0});
        const rs::Place& p = b.place;
        now.worn[at->second] = {shape_of(b), {float(p.x.x), float(p.y.x), float(p.z.x), float(p.at.x), float(p.x.y), float(p.y.y), float(p.z.y), float(p.at.y),
                                              float(p.x.z), float(p.y.z), float(p.z.z), float(p.at.z)}};
        if (m == 0) {
          if (materials.back().size() < bodies.size()) materials.back().resize(bodies.size());
          Material& x = materials.back()[at->second];
          x = {};
          const bool colored = !b.shape->colors.empty() || (b.palette && !b.shape->values.empty());
          set(x.v, colored ? rs::Vec{1, 1, 1} : b.color), x.v[3] = float(b.metalness), set(x.v + 4, b.emission), x.v[7] = float(b.roughness);
          x.v[11] = float(b.opacity), x.v[13] = 1.5f, x.v[15] = float(b.cut);
          for (int k = 16; k < 21; ++k) x.v[k] = -1;
        }
        if (!b.images.empty() && f == first && m == 0) std::fprintf(stderr, "%s wears %zu images, left out\n", b.name.c_str(), b.images.size());
      }
      for (const rs::Lamp& l : w.lamps) {
        Lamp o{};
        o.flags = float((l.two_sided ? 1 : 0) + (l.casts_shadows ? 2 : 0));
        if (l.kind == rs::Lamp::Kind::Sun) {
          o.kind = 0, o.size = float(l.across), set(o.at, l.to), set(o.light, l.color * l.lux);
        } else {
          const double area = rs::length(l.right) * rs::length(l.up);
          o.kind = 1, set(o.at, l.middle), set(o.x, l.right * 0.5), set(o.y, l.up * 0.5), set(o.way, l.way), o.size = float(area);
          set(o.light, l.color * (l.lumens / (rs::kPi * area * (l.two_sided ? 2 : 1))));
        }
        now.lamps.push_back(o);
      }
      const rs::Camera& c = w.camera;
      const double tall = c.height, wide = tall * 16 / 9;
      Camera& k = now.camera;
      k = {};
      // A picture's point (x, y), 0 to 1 from the top left: ahead + across (x - 1/2) + down (y - 1/2), for 16 to 9.
      set(k.origin, c.place.at), set(k.ahead, -c.place.z), set(k.across, c.place.x * wide), set(k.down, -c.place.y * tall);
      k.perspective = c.perspective, k.near = float(c.near), k.exposure = float(c.exposure()), k.aperture = float(c.aperture), k.focus = float(c.focus);
      k.shift[0] = float(c.shift[0]), k.shift[1] = float(c.shift[1]);
      Sky& s = now.sky;
      s = {};
      set(s.overhead, w.sky.overhead), set(s.horizon, w.sky.horizon), set(s.ground, w.sky.ground), set(s.background, w.background), set(s.fill, w.fill.radiance), set(s.lean, w.fill.lean);
      s.fill[3] = float(w.fill.reach);
      instants.push_back(std::move(now));
      if (f == first && m == 0) for (const auto& [kind, nodes] : read.undrawn) std::fprintf(stderr, "left out: %s, %zu\n", kind.c_str(), nodes.size());
    }
  }
  const U n = U(bodies.size());
  std::size_t lamps = 0;
  for (const Instant& i : instants) lamps = std::max(lamps, i.lamps.size());
  std::vector<U> wears;
  std::vector<std::array<float, 12>> poses;
  std::vector<Lamp> all_lamps;
  std::vector<Camera> cameras;
  std::vector<Sky> skies;
  std::vector<Material> all_materials;
  for (Instant& i : instants) {
    for (U b = 0; b < n; ++b) {
      const auto at = i.worn.find(b);
      wears.push_back(at == i.worn.end() ? ~0u : at->second.first), poses.push_back(at == i.worn.end() ? std::array<float, 12>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0} : at->second.second);
    }
    i.lamps.resize(lamps);
    all_lamps.insert(all_lamps.end(), i.lamps.begin(), i.lamps.end()), cameras.push_back(i.camera), skies.push_back(i.sky);
  }
  for (auto& m : materials) m.resize(n), all_materials.insert(all_materials.end(), m.begin(), m.end());
  put(out + "/vertices.bin", vertices), put(out + "/indices.bin", indices), put(out + "/shapes.bin", shapes), put(out + "/bodies.bin", bodies);
  put(out + "/wears.bin", wears), put(out + "/poses.bin", poses), put(out + "/lamps.bin", all_lamps), put(out + "/cameras.bin", cameras), put(out + "/skies.bin", skies);
  put(out + "/materials.bin", all_materials);
  const double fps = 705600000. / double(evaluator->grid().frame_start(1) - evaluator->grid().frame_start(0));
  std::ofstream meta(out + "/meta.txt");
  meta << "stage 1\nfirst " << first << "\nframes " << count << "\nmoments " << moments << "\nangle " << angle << "\nfps " << fps << "\nbodies " << n << "\nmaterials " << n << "\nlamps " << lamps
       << "\nlook " << look << "\naspect " << 16. / 9 << "\n";
  for (const auto& [key, b] : body_of) meta << "body " << b << " " << key.second << "\n";
  std::size_t tris = 0;
  for (U b = 0; b < n; ++b) if (wears[b] != ~0u) tris += shapes[wears[b]].triangles;
  std::printf("%lld frames of %lld moments: %u bodies, %zu shapes, %zu triangles in the first, %zu vertices, %zu lamps, look %s\n", (long long)count, (long long)moments, n, shapes.size(), tris,
              vertices.size(), lamps, look.c_str());
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-film-stage: %s\n", e.what());
  return 1;
}
