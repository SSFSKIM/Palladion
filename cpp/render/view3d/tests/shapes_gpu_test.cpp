// Meshes whose points are data over time, on a GPU: each drawn as the plain mesh that has the same points and normals is, by
// every path that shades a triangle, whatever it wears and however it moves.
#include "block_build.h"
#include "films.h"
#include "palladion/gpu/testkit.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
namespace st = shapes::testing;
using st::P3;
constexpr U kAcross = 40;

/// A sheet in the picture's plane that waves, its points moving with `at`, by `far` further along x.
st::Sample wave(const st::Mesh& m, double at, double far = 0) {
  st::Sample s;
  s.each = 2;
  s.place_form = ir::PlaceForm::Floats, s.speed_form = ir::SpeedForm::Floats, s.value_form = ir::ValueForm::Words;
  for (U i = 0; i < m.points; ++i) {
    const double x = 2. * (i % (kAcross + 1)) / kAcross - 1, y = 2. * (i / (kAcross + 1)) / kAcross - 1, a = 4 * x + 2 * at, b = 3 * y - at;
    s.places.push_back({x + far, y + .1 * std::sin(a), .3 * std::sin(a) * std::cos(b)});
    s.speeds.push_back({0, .2 * std::cos(a), .3 * (2 * std::cos(a) * std::cos(b) + std::sin(a) * std::sin(b))});
    s.values.push_back(std::sin(3 * x + at)), s.values.push_back(y);
  }
  return s;
}

struct Stand : Sheets {
  std::shared_ptr<st::Blobs> made = std::make_shared<st::Blobs>();
  Stand() { blobs = made; }
  scene::Shape shape(const st::Mesh& m, const std::vector<st::Sample>& samples, std::vector<scene::Shape::At> at, bool carried = true) {
    scene::Shape s;
    const auto raw = m.bytes();
    s.mesh = ir::blake3(raw), bytes[s.mesh] = raw;
    for (const auto& k : samples) s.samples.push_back(made->add(st::block(k)));
    s.at = std::move(at), s.middle = s.at[0], s.step = .25f, s.carried = carried, s.rest = s.samples[0];
    s.points = m.points, s.vertices = m.vertex_count(), s.triangles = U(m.indices.size() / 3);
    return s;
  }
  /// The mesh as it is at a moment, and its value of that number at each vertex.
  ir::Hash plain(const st::Mesh& m, const scene::Shape& s, const scene::Shape::At& at, U value = 0) {
    std::vector<double> p, n, v, uv(m.uvs.begin(), m.uvs.end());
    for (const st::Vertex& of : st::posed(m, s, at, *made, value)) {
      for (const double x : of.place) p.push_back(float(x));
      n.insert(n.end(), of.normal.begin(), of.normal.end()), v.push_back(of.value);
    }
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(schema::CreateMeshDataDirect(fb, &p, &n, uv.empty() ? nullptr : &uv, &m.indices, &v, m.colors.empty() ? nullptr : &m.colors));
    return keep(fb);
  }
};
/// The same thing given as a shape.
scene::Draw3 drawn(scene::Draw3 base, scene::Shape s) {
  base.kind = scene::Draw3::Kind::Shape, base.mesh = s.mesh, base.shape = std::make_shared<const scene::Shape>(std::move(s));
  return base;
}
std::size_t apart(const Bytes& a, const Bytes& b, int by) {
  std::size_t n = 0;
  for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) n += std::abs(int(a[i]) - int(b[i])) > by;
  return a.size() == b.size() && !a.empty() ? n : 1u << 30;
}

/// The sheet with each vertex's own (u, v) and colour, and with a seam down its middle: two vertices to each point there.
st::Mesh sheet_mesh() {
  st::Mesh m = st::grid(kAcross, kAcross);
  for (U i = 0; i < m.points; ++i) m.vertices.push_back(i), m.shares.push_back(i);
  std::map<U, U> twin;
  for (std::size_t t = 0; t < m.indices.size(); t += 6)
    if (t / 6 % kAcross >= kAcross / 2)
      for (std::size_t k = t; k < t + 6; ++k)
        if (const U i = m.indices[k]; i % (kAcross + 1) == kAcross / 2) {
          const auto [at, is_new] = twin.try_emplace(i, U(m.vertices.size()));
          if (is_new) m.vertices.push_back(i), m.shares.push_back(i);
          m.indices[k] = at->second;
        }
  for (U v = 0; v < m.vertices.size(); ++v) {
    const U i = m.vertices[v];
    const float x = float(i % (kAcross + 1)) / kAcross, y = float(i / (kAcross + 1)) / kAcross;
    m.uvs.insert(m.uvs.end(), {v < m.points ? x : x + 1.5f, y});  // the image jumps at the seam
    m.colors.insert(m.colors.end(), {.3f + .7f * x, 1 - .6f * y, v < m.points ? .9f : .3f});
  }
  return m;
}

TEST(ShapesFilm, AShapeIsDrawnAsThePlainMeshThatHasItsPoints) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Stand s;
  const st::Mesh m = sheet_mesh();
  const std::vector<st::Sample> two{wave(m, 0), wave(m, .25)};
  const auto image = s.image(16, 16, [](U x, U y) { return std::array<U, 4>{x * 16 + 8, 250 - y * 15, (x + y) % 2 * 150 + 60, 255}; });
  const auto holes = s.image(8, 8, [](U x, U y) { return std::array<U, 4>{255, 255, 255, (x + y) % 2 * 255}; });
  const auto stops = scene::make_stop_list({{0, {.9f, .1f, .1f, 1}}, {.4f, {.1f, .8f, .2f, 1}}, {1, {.2f, .3f, 1, 1}}}, schema::Interpolation::OkLab, false);
  struct Look {
    const char* name;
    std::function<void(scene::Draw3&)> wear;
    U value = 0;
  };
  const Look looks[] = {
      {"bare", [](auto&) {}},
      {"unlit", [](auto& d) { d.domain = schema::RadiometricDomain::DisplayReferred, d.material = {{.8f, .4f, .2f, 1}, 0, 0, {}}; }},
      {"an image", [&](auto& d) { d.maps.push_back(on(Kind::Color, image)), d.maps[0].wrap_u = schema::Spread::Repeat; }},
      {"holes", [&](auto& d) { d.cut = .5f, d.maps.push_back(on(Kind::Cut, holes)), d.maps[0].wrap_u = schema::Spread::Repeat; }},
      {"colours", [](auto& d) { d.vertex_colors = true; }},
      {"its first number", [&](auto& d) { d.color_by = scene::ValueColor{schema::SurfaceValue::Vertex, -1, 1, stops, 1, 0}, d.material.base_color = {0, 0, 0, 1}; }},
      {"its second number, half", [&](auto& d) { d.color_by = scene::ValueColor{schema::SurfaceValue::Vertex, -1, 1, stops, .5f, 1}; }, 1},
      {"its height", [&](auto& d) { d.color_by = scene::ValueColor{schema::SurfaceValue::Z, -.3f, .3f, stops}, d.material.base_color = {0, 0, 0, 1}; }},
  };
  for (const Path& path : paths(*dev))
    for (const Look& look : looks)
      for (const auto& at : {scene::Shape::At{0, 0, 0}, {0, 1, .4f}}) {
        SCOPED_TRACE(std::string(path.name) + ", " + look.name + (at.share > 0 ? ", between two" : ""));
        const scene::Shape shape = s.shape(m, two, {at});
        scene::Draw3 base = sheet({});
        base.material = {{.7f, .6f, .5f, 1}, 0, .5f, {}};
        base.model[0].turn = {1.3f, 0, .5f, 0, 0, 1.4f, 0, 0, -.5f, 0, 1.3f, 0, 0, 0, 0, 1};  // turned about, so that its waves cover each other
        look.wear(base);
        base.translucent = path.lists;
        scene::Draw3 plain = base;
        plain.mesh = s.plain(m, shape, at, look.value);
        if (plain.color_by) plain.color_by->output = 0xFFFFFFFFu;
        const Bytes got = films.picture(s, {drawn(base, shape)}, path.how), want = films.picture(s, {plain}, path.how);
        // Its normals and places are the processor's to a float's last digits: the edge of a pixel's sample may go the other way.
        EXPECT_LE(apart(got, want, 1), want.size() / 1000);
        EXPECT_GT(apart(got, films.picture(s, std::vector<scene::Draw3>(), path.how), 8), 3000u) << "it does not show";
      }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Shapes beside plain things and beside each other: one of a node of its own, two small ones of one node, one drawn twice.
TEST(ShapesFilm, ManyStandTogether) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Stand s;
  const st::Mesh small = sheet_mesh(), large = [] {
    st::Mesh m = st::grid(kAcross, 1100);  // 45,000 points
    return m;
  }();
  st::Sample still;
  still.place_form = ir::PlaceForm::Floats;
  for (U i = 0; i < large.points; ++i) {
    const double x = 2. * (i % (kAcross + 1)) / kAcross - 1, y = 2. * (i / (kAcross + 1)) / 1100 - 1;
    still.places.push_back({x, y, .2 * std::sin(5 * x) * std::sin(4 * y)});
  }
  const scene::Shape a = s.shape(small, {wave(small, 0), wave(small, .25)}, {{0, 1, .4f}}), b = s.shape(small, {wave(small, 1)}, {{0, 0, 0}}),
                     c = s.shape(large, {still}, {{0, 0, 0}});
  for (const Path& path : paths(*dev)) {
    SCOPED_TRACE(path.name);
    std::vector<scene::Draw3> shapes, plains;
    const auto put = [&](const scene::Shape* of, const st::Mesh* m, float x, float y, float z, float size, scene::Vec4 colour) {
      scene::Draw3 d = sheet(s.cube);
      d.model = {scene::Mat4{size, 0, .4f * size, 0, 0, size, 0, 0, -.4f * size, 0, size, 0, x, y, z, 1}};
      d.material = {colour, 0, .6f, {}}, d.translucent = path.lists, d.entity = U(shapes.size() + 1);
      shapes.push_back(of ? drawn(d, *of) : d);
      if (of) d.mesh = s.plain(*m, *of, of->at[0]);
      plains.push_back(d);
    };
    put(&a, &small, -1.4f, .6f, 0, .8f, {.8f, .3f, .3f, 1});
    put(nullptr, nullptr, 0, 0, -.6f, .7f, {.4f, .8f, .4f, 1});
    put(&c, &large, .9f, -.5f, .2f, .9f, {.3f, .4f, .9f, 1});
    put(&b, &small, .8f, .9f, .1f, .6f, {.8f, .8f, .3f, 1});
    put(&a, &small, -1.2f, -.9f, .3f, .7f, {.7f, .4f, .8f, 1});
    const Bytes got = films.picture(s, shapes, path.how), want = films.picture(s, plains, path.how);
    EXPECT_LE(apart(got, want, 1), want.size() / 500);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Through a shutter: one whose points all go the same way is blurred as the plain mesh that is moved so, by itself and with
// the thing's own movement against it, where it stands still.
TEST(ShapesFilm, AShutterDrawsOutWhatItsPointsDo) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Stand s;
  const st::Mesh m = sheet_mesh();
  constexpr double kFar = .5;
  const std::vector<st::Sample> two{wave(m, 0, 0), wave(m, 0, kFar)};
  const scene::Shape still = s.shape(m, {two[0]}, {{0, 0, 0}});
  const auto plain = s.plain(m, still, still.at[0]);
  std::vector<Films::How> hows{{.steps = 4}};
  if (dev->deviceClass() == gpu::DeviceClass::VulkanCore) hows.push_back({.two_views = true, .steps = 4});
  for (const auto& how : hows)
    for (const bool held : {false, true}) {
      SCOPED_TRACE(std::string(how.two_views ? "two views" : "four steps") + (held ? ", held" : ""));
      std::vector<scene::Shape::At> at;
      scene::Draw3 goes = sheet({}), stands = goes;
      goes.material = stands.material = {{.7f, .6f, .5f, 1}, 0, .7f, {}};
      const auto frame = goes.model[0];
      goes.model = {}, stands.model = {};
      std::vector<scene::Pose> with, without;
      for (U k = 0; k < 4; ++k) {
        const float w = (float(k) + .5f) / 4;
        at.push_back({0, 1, w});
        scene::Pose there = frame, back = frame;
        there.at[0] += float(kFar) * w * frame.turn[0], back.at[0] -= float(kFar) * w * frame.turn[0];
        with.push_back(held ? frame : there), without.push_back(held ? back : frame);
      }
      goes.model.assign(without.begin(), without.end()), stands.model.assign(with.begin(), with.end());
      stands.mesh = plain;
      const Bytes got = films.picture(s, {drawn(goes, s.shape(m, two, at, false))}, how), want = films.picture(s, {stands}, how);
      const int by = how.two_views ? 6 : 1;
      std::printf("[shapes] %s%s: %zu of %zu bytes over %d codes apart, %d at most\n", how.two_views ? "two views" : "four steps", held ? ", held" : "", apart(got, want, by), want.size(), by, most(got, want));
      EXPECT_LE(apart(got, want, by), want.size() / 100);
      const std::vector<scene::Pose> once{frame};
      stands.model.assign(once.begin(), once.end());
      const std::size_t moved = apart(got, films.picture(s, {stands}, how), 8);
      held ? EXPECT_LE(moved, want.size() / 100) : EXPECT_GT(moved, 1000u);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
