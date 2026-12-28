// Solids cut open (package.fbs Cutter), on a GPU: a body whose skin the shaders cut and whose face the processor made
// (render/cuts), against the same body cut beforehand, as an ordinary mesh; and where the two meet, no sample that shows
// what lies behind. By every path that shades a triangle.
#include <cstdlib>
#include <fstream>
#include <functional>
#include <numbers>

#include "palladion/gpu/testkit.h"
#include "palladion/render/cuts/faces.h"
#include "palladion/render/cuts/in_frame.h"
#include "palladion/scene/cutting.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
using Shape = schema::CutterShape;
using Bytes = std::vector<std::uint8_t>;
using D3 = std::array<double, 3>;

struct Corner {
  D3 p, n;
};
struct Shell {  // triangles, three corners each
  std::vector<Corner> corners;
};

struct Shells : Meshes {
  ir::Hash keep(const Shell& s) {
    std::vector<double> p, n;
    std::vector<U> at;
    for (const Corner& c : s.corners) at.push_back(U(at.size())), p.insert(p.end(), c.p.begin(), c.p.end()), n.insert(n.end(), c.n.begin(), c.n.end());
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(schema::CreateMeshDataDirect(fb, &p, &n, nullptr, &at));
    const std::span<const std::uint8_t> b(fb.GetBufferPointer(), fb.GetSize());
    const auto h = ir::blake3(b);
    bytes[h].assign(b.begin(), b.end());
    return h;
  }
};

double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
D3 mix(const D3& a, const D3& b, double t) { return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t}; }

Shell ball(double r, int rings) {
  Shell s;
  const auto at = [&](int i, int j) {
    const double b = std::numbers::pi * i / rings, a = std::numbers::pi * j / rings;
    const D3 n{std::sin(b) * std::cos(a), std::sin(b) * std::sin(a), std::cos(b)};
    return Corner{{r * n[0], r * n[1], r * n[2]}, n};
  };
  for (int i = 0; i < rings; ++i)
    for (int j = 0; j < 2 * rings; ++j) {
      const Corner a = at(i, j), b = at(i + 1, j), c = at(i + 1, (j + 1) % (2 * rings)), d = at(i, (j + 1) % (2 * rings));
      if (i + 1 < rings) s.corners.insert(s.corners.end(), {a, b, c});
      if (i > 0) s.corners.insert(s.corners.end(), {a, c, d});
    }
  return s;
}
Shell cube(double half) {
  Shell s;
  for (int k = 0; k < 3; ++k)
    for (const double side : {-1., 1.}) {
      const auto at = [&](double u, double v) {
        D3 p{}, n{};
        p[std::size_t(k)] = side * half, p[std::size_t((k + 1) % 3)] = u * half * side, p[std::size_t((k + 2) % 3)] = v * half, n[std::size_t(k)] = side;
        return Corner{p, n};
      };
      const Corner a = at(-1, -1), b = at(1, -1), c = at(1, 1), d = at(-1, 1);
      s.corners.insert(s.corners.end(), {a, b, c, a, c, d});
    }
  return s;
}

struct Plane {  // dot(n, p) > d is taken away
  D3 n;
  double d;
};
/// The part of a shell that is left where all of these hold at once is taken away.
Shell without(const Shell& s, const std::vector<Plane>& all) {
  using Polygon = std::vector<Corner>;
  const auto half = [](const Polygon& in, const Plane& h, bool within) {
    Polygon out;
    for (std::size_t i = 0; i < in.size(); ++i) {
      const Corner &a = in[i], &b = in[(i + 1) % in.size()];
      const double x = (dot(h.n, a.p) - h.d) * (within ? 1 : -1), y = (dot(h.n, b.p) - h.d) * (within ? 1 : -1);
      if (x >= 0) out.push_back(a);
      if ((x > 0 && y < 0) || (x < 0 && y > 0)) out.push_back({mix(a.p, b.p, x / (x - y)), mix(a.n, b.n, x / (x - y))});
    }
    return out;
  };
  Shell out;
  for (std::size_t t = 0; t < s.corners.size(); t += 3) {
    Polygon rest{s.corners[t], s.corners[t + 1], s.corners[t + 2]};
    for (const Plane& h : all) {
      const Polygon left = half(rest, h, false);
      for (std::size_t k = 2; k < left.size(); ++k) out.corners.insert(out.corners.end(), {left[0], left[k - 1], left[k]});
      rest = half(rest, h, true);
      if (rest.size() < 3) break;
    }
  }
  return out;
}

/// About an axis, times a size, then moved.
scene::Pose turned(D3 axis, double angle, double size, D3 at) {
  const double l = std::sqrt(dot(axis, axis)), c = std::cos(angle), s = std::sin(angle);
  const double x = axis[0] / l, y = axis[1] / l, z = axis[2] / l, u = 1 - c;
  const double m[9] = {c + x * x * u, y * x * u + z * s, z * x * u - y * s, x * y * u - z * s, c + y * y * u, z * y * u + x * s, x * z * u + y * s, y * z * u - x * s, c + z * z * u};
  scene::Pose p;
  for (int k = 0; k < 3; ++k)
    for (int r = 0; r < 3; ++r) p.turn[std::size_t(4 * k + r)] = float(size * m[3 * k + r]);
  p.turn[15] = 1, p.at = {at[0], at[1], at[2]};
  return p;
}
/// What a cutter takes away, in the space of a body that stands at the world's middle.
std::vector<Plane> planes_of(Shape shape, const scene::Pose& p) {
  std::vector<Plane> out;
  const cuts::Affine back = cuts::inverse(scene::cutter_place(p));
  for (std::size_t r = shape == Shape::HalfSpace ? 2 : 0; r < 3; ++r) {
    const D3 n{back[r], back[3 + r], back[6 + r]};
    if (shape == Shape::HalfSpace) out.push_back({n, -back[9 + r]});
    else out.push_back({n, -.5 - back[9 + r]}), out.push_back({{-n[0], -n[1], -n[2]}, -.5 + back[9 + r]});
  }
  return out;
}

/// The face that a cutter leaves in a body that stands at the world's middle, without the body's skin.
Shell lid_of(const Shell& whole, Shape shape, const scene::Pose& place) {
  std::vector<float> points;
  std::vector<U> at;
  for (const Corner& c : whole.corners) at.push_back(U(at.size())), points.insert(points.end(), {float(c.p[0]), float(c.p[1]), float(c.p[2])});
  const cuts::Solid solid(points, at);
  const cuts::Affine out = scene::cutter_place(place);
  const cuts::Part part{{{&solid, cuts::inverse(out)}}, 1, {}};
  const cuts::Faces faces = cuts::faces(shape, {&part, 1});
  Shell lid;
  for (const U k : faces.triangles) {
    const auto& p = faces.points[k];
    const auto& n = faces.normals[k];
    const D3 to = cuts::mapped(out, {p[0], p[1], p[2]}), end = cuts::mapped(out, {p[0] + n[0], p[1] + n[1], p[2] + n[2]});
    lid.corners.push_back({to, {end[0] - to[0], end[1] - to[1], end[2] - to[2]}});
  }
  return lid;
}

struct Look {
  float distance = 6, height = 3;  // of the camera, and of what it sees at that distance
  bool flat = false;               // orthographic
  std::array<float, 2> aim{};      // what lies in the middle
};

class Films {
 public:
  explicit Films(gpu::Device& d, U width, U height) : width(width), height(height), dev_(d), store_(d), reg_(registry(false)) {
    std::string why;
    pl_ = Pipelines::begin(*reg_, d, nullptr, &why, 0);
    EXPECT_TRUE(pl_) << why;
  }
  struct How {
    bool fused = false, two_views = false;
    bool tile = false;  // the member that keeps the layers in tile memory
    U steps = 1;
  };
  std::shared_ptr<const scene::FrameDescription> show(std::vector<scene::Draw3> draws, std::vector<scene::Cutter> cutters, const Look& look, U steps) const {
    scene::DescriptionBuilder b;
    scene::View v;
    v.background = {1, 0, 1};
    v.frame_size = {8.f * float(width) / float(height), 8};
    for (U k = 0; k < steps; ++k)
      v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -look.aim[0] - 1e-4f * float(k), -look.aim[1], -look.distance, 1},
                         look.flat ? schema::Projection::Orthographic : schema::Projection::Perspective, 2 * std::atan(look.height / 2 / look.distance), look.height, .1f, 100.f});
    b.view(v);
    b.light({{.3f, .5f, 1}, {1, .9f, .8f}, 3});
    b.environment({.35f, .3f, .4f});
    for (auto& d : draws) b.draw3(d);
    b.cutters(std::move(cutters));
    return b.finish();
  }
  /// The picture; where there are cutters, with the faces put in as a frame's maker does.
  Bytes picture(Shells meshes, std::vector<scene::Draw3> draws, std::vector<scene::Cutter> cutters, const Look& look, How how) {
    Bytes out;
    Ask ask;
    ask.width = width, ask.height = height, ask.steps = how.steps, ask.fused = how.fused, ask.two_views = how.two_views;
    ask.transform = "Khronos PBR Neutral";
    if (how.tile) ask.view = view_implementation(dev_.deviceClass(), CountLinks::Granted) + std::string(".tile");
    ask.pools = {{"nodes", A(width) * height * 16}, {"tail32", 60'000}, {"lists", A(width) * height}};
    auto frame = faced_.of(show(std::move(draws), std::move(cutters), look, how.steps), [&](const ir::Hash& id) { return std::span<const std::uint8_t>(meshes.bytes.at(id)); }, height);
    frame.description->scene3->each_draw([&](U, const scene::Draw3& d) {
      const auto b = frame.resources(d.mesh);
      if (!meshes.bytes.contains(d.mesh)) meshes.bytes[d.mesh].assign(b.begin(), b.end());
    });
    [&] {
      Frame known;  // what the attempts before asked for: which pools there are is the member's own
      for (U attempts = 1;; ++attempts) {
        ASSERT_LE(attempts, 4u) << "drawn again with what it asked for, and that was too small";
        Frame f;
        f.capacities = known.capacities, f.demands = known.demands;
        ASSERT_NO_FATAL_FAILURE(instantiate_frame(dev_, reg_, pl_, frame.description, meshes, store_, ask, f));
        std::vector<std::pair<std::string, A>> demands;
        out.clear();
        ASSERT_NO_FATAL_FAILURE(run(dev_, nullptr, f, out, nullptr, &demands));
        if (demands.empty()) return;
        known.capacities = f.capacities, known.demands = f.demands;
      }
    }();
    EXPECT_EQ(out.size(), width * height * 4u);
    return out;
  }
  const U width, height;

 private:
  gpu::Device& dev_;
  TestStore store_;
  std::shared_ptr<const RegistrySnapshot> reg_;
  std::shared_ptr<const Pipelines> pl_;
  cuts::Faced faced_;
};

struct Path {
  const char* name;
  Films::How how;
  bool lists = false;
};
constexpr Path kEveryPath[] = {{"resolve", {}}, {"fused", {.fused = true}}, {"lists", {}, true}, {"shutter", {.two_views = true, .steps = 4}}};
constexpr Path kApplePath[] = {{"resolve", {}}, {"fused", {.fused = true}}, {"lists", {}, true}, {"tile", {.tile = true}}, {"tile lists", {.tile = true}, true}};
std::span<const Path> paths(const gpu::Device& d) {
  if (d.deviceClass() == gpu::DeviceClass::AppleTile) return kApplePath;
  return std::span(kEveryPath).first(d.deviceClass() == gpu::DeviceClass::VulkanCore ? 4 : 3);
}

scene::Draw3 body(ir::Hash mesh, scene::Vec3 colour, bool clear) {
  scene::Draw3 d;
  d.mesh = mesh, d.model = {turned({0, 0, 1}, 0, 1, {0, 0, 0})};
  d.domain = schema::RadiometricDomain::SceneReferred;
  d.material = {{colour[0], colour[1], colour[2], clear ? .5f : 1}, 0, .6f, {}};
  d.translucent = d.double_sided = clear;
  d.body = true, d.entity = 7;
  return d;
}

/// PLD_CUTS_PICTURES: a directory for the pictures, to be looked at.
void save(const std::string& name, const Bytes& rgba, U width, U height) {
  const char* to = std::getenv("PLD_CUTS_PICTURES");
  if (!to || rgba.size() != std::size_t(width) * height * 4) return;
  std::ofstream f(std::string(to) + "/" + name + ".ppm", std::ios::binary);
  f << "P6\n" << width << " " << height << "\n255\n";
  for (std::size_t i = 0; i < rgba.size(); i += 4) f.write(reinterpret_cast<const char*>(&rgba[i]), 3);
}

struct Off {
  std::size_t shown = 0, pixels = 0;  // that are not the background; that differ by over 6 codes
  int most = 0;
};
Off apart(const Bytes& a, const Bytes& b) {
  Off o;
  if (a.size() != b.size() || a.empty()) return {0, 1u << 30, 255};
  for (std::size_t i = 0; i < a.size(); i += 4) {
    int d = 0;
    for (std::size_t c = 0; c < 3; ++c) d = std::max(d, std::abs(int(a[i + c]) - int(b[i + c])));
    o.shown += !(a[i] == a[0] && a[i + 1] == a[1] && a[i + 2] == a[2]), o.pixels += d > 6, o.most = std::max(o.most, d);
  }
  return o;
}

// A cube and a ball under a half space and a box, both turned, from far and from so near that the rim runs right across the
// picture: as the same solid cut beforehand, whose face and skin share their corners.
TEST(CutsGpu, ACutBodyIsAsOneCutBeforehand) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev, 160, 120);
  const auto half = turned({.3, 1, .2}, .7, 1, {.1, -.05, .12}), box = turned({1, .4, .3}, .5, 1.1, {.45, .4, .55});
  const std::vector<std::pair<const char*, Look>> looks{{"far", {}}, {"near", {.distance = 6, .height = .22f, .aim = {-.18f, .3f}}}, {"flat", {.flat = true}}};
  for (const Path& path : paths(*dev))
    for (const bool round : {false, true})
      for (const auto& [cutter_name, shape, place] : {std::tuple{"half", Shape::HalfSpace, half}, {"box", Shape::Box, box}})
        for (const auto& [look_name, look] : looks) {
          const std::string name = std::string(path.name) + (round ? "-ball-" : "-cube-") + cutter_name + "-" + look_name;
          SCOPED_TRACE(name);
          const Shell whole = round ? ball(.9, 40) : cube(.7);
          Shells s;
          scene::Draw3 cut = body(s.keep(whole), {.7f, .5f, .2f}, path.lists);
          cut.cut_by = {0}, cut.cut_color = scene::Vec3{.8f, .1f, .1f};
          const Bytes got = films.picture(s, {cut}, {{shape, {place}}}, look, path.how);
          save(name, got, films.width, films.height);
          scene::Draw3 left = body(s.keep(without(whole, planes_of(shape, place))), {.7f, .5f, .2f}, path.lists);
          left.cut_by.clear();
          const Shell lid = lid_of(whole, shape, place);  // the face alone, of the same body
          scene::Draw3 face = body(s.keep(lid), {.8f, .1f, .1f}, path.lists);
          const Bytes want = films.picture(s, {left, face}, {}, look, path.how);
          save(name + "-want", want, films.width, films.height);
          const Off off = apart(got, want);
          if (look.height > 1) EXPECT_GT(off.shown, films.width * films.height / 12u);
          EXPECT_LE(off.pixels, films.width * films.height / 2000u) << "most " << off.most;
        }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A body whose skin is several meshes, as a model's in two materials or a polyhedron's faces: the picture is that of one mesh.
TEST(CutsGpu, SeveralDrawsBoundOneBody) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev, 160, 120);
  const auto half = turned({.3, 1, .2}, .7, 1, {.1, -.05, .12}), round = turned({0, 0, 1}, 0, 1.3, {.3, .2, .7});
  for (const auto& [shape, place] : {std::pair{Shape::HalfSpace, half}, {Shape::Ball, round}}) {
    const Shell whole = cube(.7);
    Shells s;
    scene::Draw3 one = body(s.keep(whole), {.7f, .5f, .2f}, false);
    one.cut_by = {0}, one.cut_color = scene::Vec3{.8f, .1f, .1f};
    const Bytes want = films.picture(s, {one}, {{shape, {place}}}, {}, {});
    std::vector<scene::Draw3> sides;
    for (std::size_t k = 0; k < 6; ++k) {
      Shell side;
      side.corners.assign(whole.corners.begin() + std::ptrdiff_t(6 * k), whole.corners.begin() + std::ptrdiff_t(6 * k + 6));
      scene::Draw3 d = one;
      d.mesh = s.keep(side), d.body = k == 0, d.joint = 1;
      if (k) d.cut_color.reset();
      sides.push_back(d);
    }
    const Bytes got = films.picture(s, sides, {{shape, {place}}}, {}, {});
    const Off off = apart(got, want);
    EXPECT_GT(off.shown, films.width * films.height / 12u);
    EXPECT_EQ(off.pixels, 0u) << "most " << off.most;
    std::size_t red = 0;
    for (std::size_t i = 0; i < got.size(); i += 4) red += got[i] > 2 * got[i + 1] && got[i] > 2 * got[i + 2];
    EXPECT_GT(red, 300u) << "no face";
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A box whose sides lie in the body's own, as an author gives them who takes a corner out of a block: nothing is left hanging
// there, not a sample, and what stands against the box from outside keeps its skin though the box cuts it too.
TEST(CutsGpu, ASideInTheBodysOwnSurfaceLeavesNothing) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev, 240, 180);
  std::size_t shown = 0;
  for (int k = 0; k < 8; ++k) {
    SCOPED_TRACE(k);
    const double by = .37 + .211 * k;  // the half side of the block
    const auto stands = turned({1, -1, .1 * k}, .8 + .05 * k, 1 / by, {.13 * k, .07, -.2 * k});
    // From here to the block's own sides; for the picture that is wanted, on beyond them.
    const D3 from{-.3 * by, .11 * by, .25 * by};
    const auto box = [&](double to, bool in_world) {
      scene::Pose p;
      const cuts::Affine m = scene::cutter_place(stands);
      const D3 middle{(from[0] + to) / 2, (from[1] + to) / 2, (from[2] + to) / 2};
      for (std::size_t c = 0; c < 3; ++c)
        for (std::size_t r = 0; r < 3; ++r) p.turn[4 * c + r] = float((to - from[c]) * (in_world ? m[3 * c + r] : c == r));
      p.turn[15] = 1;
      const D3 at = in_world ? cuts::mapped(m, middle) : middle;
      p.at = {at[0], at[1], at[2]};
      return p;
    };
    const Shell whole = cube(by);
    // A slab against the block's side at +x.
    Shell slab = cube(by);
    for (Corner& c : slab.corners) c.p = {by * 1.15 + c.p[0] * .15, c.p[1], c.p[2] * .7};
    Shells s;
    scene::Draw3 cut = body(s.keep(whole), {.7f, .5f, .2f}, false), beside = body(s.keep(slab), {.1f, .6f, .2f}, false);
    cut.model = beside.model = {stands}, cut.cut_by = beside.cut_by = {0}, beside.entity = 8;
    cut.cut_color = beside.cut_color = scene::Vec3{.8f, .1f, .1f};
    const Look look{.aim = {.13f * float(k), .07f}};
    const Bytes got = films.picture(s, {cut, beside}, {{Shape::Box, {box(by, true)}}}, look, {});
    save("flush-" + std::to_string(k), got, films.width, films.height);
    const auto wide = box(2 * by, false);
    scene::Draw3 left = body(s.keep(without(whole, planes_of(Shape::Box, wide))), {.7f, .5f, .2f}, false);
    scene::Draw3 lid = body(s.keep(lid_of(whole, Shape::Box, wide)), {.8f, .1f, .1f}, false);
    left.model = lid.model = {stands}, beside.cut_by.clear(), beside.cut_color.reset();
    const Bytes want = films.picture(s, {left, lid, beside}, {}, look, {});
    save("flush-" + std::to_string(k) + "-want", want, films.width, films.height);
    const Off off = apart(got, want);
    shown += off.shown;
    EXPECT_LE(off.pixels, films.width * films.height / 2000u) << "most " << off.most;
  }
  EXPECT_GT(shown, films.width * films.height / 2u);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The rim of a face is no place to look through: the background, which nothing else here is like, shows in no pixel of a
// ball that fills the picture, whichever way the cutter is turned.
TEST(CutsGpu, NothingShowsBetweenSkinAndFace) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev, 256, 256);
  Shells s;
  scene::Draw3 cut = body(s.keep(ball(1, 48)), {.02f, .5f, .02f}, false);
  cut.cut_by = {0}, cut.cut_color = scene::Vec3{.02f, .02f, .6f};
  std::size_t seen = 0, skin = 0, face = 0;
  const auto count = [&](const Bytes& got, int shape, int k) {
    for (std::size_t i = 0; i < got.size(); i += 4) {
      const int r = got[i], g = got[i + 1], b = got[i + 2];
      const bool through = r > 30 + std::max(std::min(g, b), 60);  // some of its red
      if (through) std::printf("[cuts] seen through: shape %d, way %d, at %zu %zu: %d %d %d\n", shape, k, i / 4 % films.width, i / 4 / films.width, r, g, b);
      seen += through;
      skin += g > b + 40, face += b > g + 40;
    }
  };
  for (int k = 0; k < 24; ++k)
    for (const Shape shape : {Shape::HalfSpace, Shape::Box, Shape::Ball, Shape::Cylinder}) {
      const double a = .37 * k;
      const auto place = turned({std::cos(a), .3 + std::sin(2 * a), .4 * std::sin(a)}, .9 * std::sin(1.7 * a), shape == Shape::HalfSpace ? 1 : 1.3,
                                {.3 * std::sin(3 * a), .3 * std::cos(2 * a), shape == Shape::HalfSpace ? .25 + .2 * std::sin(a) : .9});
      const Bytes got = films.picture(s, {cut}, {{shape, {place}}}, {.distance = 4, .height = .9f}, {});
      count(got, int(shape), k);
      if (k < 2) save("rim-" + std::to_string(int(shape)) + "-" + std::to_string(k), got, films.width, films.height);
    }
  EXPECT_EQ(seen, 0u);
  EXPECT_GT(skin, 96u * 256 * 256 / 50);
  EXPECT_GT(face, 96u * 256 * 256 / 10);
  // From very near, the rim at the middle of the picture: a ball of 5000 pixels; and one that lies far from where its mesh
  // counts from, as a part of a large model does.
  skin = face = 0;
  Shell far = ball(1, 48);
  for (Corner& c : far.corners) c.p[0] += 50;
  scene::Draw3 off = cut;
  off.mesh = s.keep(far), off.model = {turned({0, 0, 1}, 0, 1, {-50, 0, 0})};
  for (int k = 0; k < 24; ++k)
    for (const auto& [draw, height] : {std::pair{cut, .05f}, {off, .05f}, {off, .9f}}) {
      const double a = .37 * k, d = .25 + .2 * std::sin(a);
      const auto place = turned({std::cos(a), std::sin(a), .2 * std::sin(3 * a)}, .6 + .25 * std::sin(1.7 * a), 1, {0, 0, 0});
      D3 n{place.turn[8], place.turn[9], place.turn[10]};
      const double flat = std::hypot(n[0], n[1]), r = std::sqrt(1 - d * d);
      const D3 up{-n[2] * n[0] / flat, -n[2] * n[1] / flat, flat};  // the way within the plane that goes most towards the camera
      scene::Pose at = place;
      at.at = {d * n[0], d * n[1], d * n[2]};
      if (k % 2) {  // it stands far off within its plane
        const scene::CutterPlace m = scene::cutter_place(place);
        for (std::size_t c = 0; c < 3; ++c) at.at[c] += 80 * m[c] + 30 * m[3 + c];
      }
      const bool near = height < .1f;
      const std::array<float, 2> aim{float(d * n[0] + r * up[0]), float(d * n[1] + r * up[1])};
      const Bytes got = films.picture(s, {draw}, {{Shape::HalfSpace, {at}}}, {.distance = 4, .height = height, .aim = near ? aim : std::array<float, 2>{}}, {});
      count(got, near ? 10 : 11, k);
      if (k < 2) save("near-" + std::to_string(near) + "-" + std::to_string(k), got, films.width, films.height);
    }
  EXPECT_EQ(seen, 0u);
  EXPECT_GT(skin, 72u * 256 * 256 / 10);
  EXPECT_GT(face, 72u * 256 * 256 / 10);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
