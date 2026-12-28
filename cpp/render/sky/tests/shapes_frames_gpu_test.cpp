// A small film of meshes whose points are data over time, under a sun, a panel and a sky: each frame is the same bytes whoever
// draws it, and the same picture as of plain meshes that have the same points.
#include <cmath>
#include <numbers>
#include <set>

#include "block_build.h"
#include "frames.h"
#include "palladion/gpu/testkit.h"
#include "scene_build.h"

namespace palladion::render::sky::test {
namespace {
namespace tk = gpu::testkit;
namespace S = schema;
namespace st = shapes::testing;
using eval::test::constant;
using eval::test::expr;
using P = schema::PropertyId;

constexpr std::int64_t kFrames = 8;
constexpr double kStep = .05;  // seconds from one sample to the next
constexpr double kFast = 3;    // units a second that the large one goes
#ifdef __APPLE__
constexpr bool kLit = false;  // panels, and a blurred frame from two views, are Vulkan's alone (source::Parts)
#else
constexpr bool kLit = true;
#endif

struct Film : eval::test::Package {
  std::shared_ptr<st::Blobs> blobs = std::make_shared<st::Blobs>();
  std::uint32_t fine = 1;   // times as many cells along each side of the large one
  std::uint32_t holes = 0;  // an image that cuts them into every body, by its u and v; 0: they have none
  bool leans = false;       // or it is one of normals
  bool own = false;         // each sample has faces of its own, and its points go on by their speeds

  std::uint32_t surface(S::SurfaceSourceUnion source, S::ValueUnion at, double size, std::array<double, 3> color) {
    S::SurfaceT s;
    s.source = std::move(source), s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), 0, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::Translation, std::move(at));
    base(n, P::Scale, constant({size, size, size}));
    base(n, P::BaseColor, constant({color[0], color[1], color[2]}));
    return n;
  }
  std::uint32_t plain(const std::vector<double>& p, const std::vector<double>* normals, const std::vector<std::uint32_t>& t, S::ValueUnion at, double size, std::array<double, 3> color,
                      const std::vector<double>* uvs = nullptr, const std::vector<double>* tangents = nullptr) {
    flatbuffers::FlatBufferBuilder fb;
    S::MeshDataT data;
    data.positions = p, data.indices = t;
    if (normals) data.normals = *normals;
    if (uvs) data.uvs = *uvs;
    if (tangents) data.tangents = *tangents;
    fb.Finish(S::MeshData::Pack(fb, &data));
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref({fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()}));
    S::SurfaceSourceUnion u;
    u.Set(std::move(m));
    return surface(std::move(u), std::move(at), size, color);
  }
  std::uint32_t body(bool shape, const st::Mesh& m, const std::vector<st::Sample>& samples, scene::Shape::At at, S::ValueUnion where, double size, std::array<double, 3> color) {
    const auto n = bare(shape, m, samples, at, std::move(where), size, color);
    if (!holes) return n;
    auto map = std::make_unique<S::SurfaceMapT>();
    map->kind = leans ? S::SurfaceMapKind::Normal : S::SurfaceMapKind::Cut, map->paint = std::make_unique<S::PaintUseT>(), map->paint->node = holes;
    auto& s = *pkg->composition->nodes[n]->kind.AsSurface();
    s.maps.push_back(std::move(map)), s.cut = leans ? 0 : .5;
    return n;
  }
  /// A mesh with these samples: as itself, or as the plain mesh that it is at `at`.
  std::uint32_t bare(bool shape, const st::Mesh& m, const std::vector<st::Sample>& samples, scene::Shape::At at, S::ValueUnion where, double size, std::array<double, 3> color) {
    scene::Shape is;
    S::SampledMeshT s;
    for (st::Sample k : samples) {
      st::Mesh faces = m;
      if (own && shape) {
        // The same skin by other faces each time: more of them, that have no size, and another one first.
        const std::uint32_t turn = std::uint32_t(s.samples.size());
        scene::Shape one;
        one.samples.push_back(blobs->add(st::block(k)));
        for (const st::Vertex& v : st::posed(m, one, {}, *blobs)) k.normals.push_back(v.normal);
        std::rotate(faces.indices.begin(), faces.indices.begin() + 3 * turn, faces.indices.end());
        for (std::uint32_t i = 0; i < 70 * turn; ++i) k.places.push_back(k.places[i]), k.normals.push_back(k.normals[i]), faces.indices.insert(faces.indices.end(), 3, faces.points++);
        k.speeds.assign(k.places.size(), {k.fast, 0, 0});
      }
      auto raw = st::block(k);
      const std::uint64_t bytes = raw.size();
      std::string why;
      const auto head = *ir::shape_head(raw, bytes, why);
      is.samples.push_back(blobs->add(std::move(raw)));
      if (!shape) continue;
      auto blob = std::make_unique<S::BlobT>();
      blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::make_span(is.samples.back().bytes)), blob->size = bytes, blob->role = "shape";
      auto of = std::make_unique<S::ShapeSampleT>();
      of->points = std::uint32_t(pkg->blobs.size());
      of->low = std::make_unique<S::Vec3>(head.low[0], head.low[1], head.low[2]), of->high = std::make_unique<S::Vec3>(head.high[0], head.high[1], head.high[2]);
      pkg->blobs.push_back(std::move(blob));
      if (own) {
        faces.uvs.clear(), faces.bare = true;
        auto file = faces.bytes();
        auto theirs = std::make_unique<S::BlobT>();
        theirs->size = file.size(), theirs->role = "faces";
        theirs->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::make_span(blobs->add(std::move(file)).bytes));
        of->mesh = std::uint32_t(pkg->blobs.size()), of->count = faces.points, of->triangles = std::uint32_t(faces.indices.size() / 3), of->fastest = std::make_unique<S::Vec3>(k.fast, 0, 0);
        pkg->blobs.push_back(std::move(theirs));
      }
      s.samples.push_back(std::move(of));
    }
    if (shape) {
      if (!own) s.mesh = std::make_unique<S::ResourceRef>(ref(m.bytes())), s.uv_area = .25f;  // one by one, on two by two
      s.sample_step = std::int64_t(std::llround(kStep * double(eval::kFlicksPerSecond))), s.between = S::ShapeBetween::Mixed;
      S::SurfaceSourceUnion u;
      u.Set(std::move(s));
      return surface(std::move(u), std::move(where), size, color);
    }
    is.step = float(kStep);
    std::vector<double> p, n;
    for (const st::Vertex& v : st::posed(m, is, at, *blobs)) {
      for (const double x : v.place) p.push_back(float(x));
      n.insert(n.end(), v.normal.begin(), v.normal.end());
    }
    const std::vector<double> uvs(m.uvs.begin(), m.uvs.end());
    std::vector<double> tangents;
    if (leans) {  // the way in which u grows from the point before to the one after it
      std::uint32_t across = 1;
      while (m.uvs[2 * across] > m.uvs[2 * across - 2]) ++across;
      for (std::uint32_t i = 0; i < p.size() / 3; ++i) {
        const std::uint32_t a = i % across ? i - 1 : i, b = i % across + 1 < across ? i + 1 : i;
        double way[3], up = 0, long2 = 0;
        for (int k = 0; k < 3; ++k) way[k] = p[3 * b + k] - p[3 * a + k], up += way[k] * n[3 * i + k];
        for (int k = 0; k < 3; ++k) way[k] -= up * n[3 * i + k], long2 += way[k] * way[k];
        for (const double w : way) tangents.push_back(w / std::sqrt(long2));
        tangents.push_back(1);
      }
    }
    return plain(p, &n, m.indices, std::move(where), size, color, uvs.empty() ? nullptr : &uvs, leans ? &tangents : nullptr);
  }
  static st::Sample wave(std::uint32_t across, std::uint32_t down, double at, double far, double fast = 0) {
    st::Sample s;
    s.place_form = ir::PlaceForm::Floats, s.speed_form = ir::SpeedForm::Floats, s.fast = fast;
    for (std::uint32_t i = 0; i < (across + 1) * (down + 1); ++i) {
      const double x = 2. * (i % (across + 1)) / across - 1, y = 2. * (i / (across + 1)) / down - 1;
      s.places.push_back({x + far, y, .25 * std::sin(5 * x + at) * std::cos(4 * y)});
    }
    return s;
  }

  /// The table of blobs in its order, each once.
  void settle() {
    auto& table = pkg->blobs;
    const auto id = [](const S::BlobT& b) { return std::vector<std::uint8_t>(b.digest->bytes()->begin(), b.digest->bytes()->end()); };
    std::vector<std::vector<std::uint8_t>> was, now;
    for (const auto& b : table) was.push_back(id(*b));
    std::ranges::sort(table, {}, [&](const auto& b) { return id(*b); });
    table.erase(std::unique(table.begin(), table.end(), [&](const auto& a, const auto& b) { return id(*a) == id(*b); }), table.end());
    for (const auto& b : table) now.push_back(id(*b));
    for (const auto& n : pkg->composition->nodes)
      if (auto* s = n->kind.AsSurface())
        if (auto* of = s->source.AsSampledMesh())
          for (const auto& k : of->samples)
            for (std::uint32_t* b : {&k->points, &k->mesh})
              if (*b != 0xFFFFFFFFu) *b = std::uint32_t(std::ranges::find(now, was[*b]) - now.begin());
  }

  static st::Mesh sheet(std::uint32_t across, std::uint32_t down) {
    st::Mesh m = st::grid(across, down);
    for (std::uint32_t i = 0; i < m.points; ++i) m.uvs.push_back(float(i % (across + 1)) / float(across)), m.uvs.push_back(float(i / (across + 1)) / float(down));
    return m;
  }

  /// `cut`: holes of an image of so many texels a side; -1: a map of normals.
  std::shared_ptr<const scene::OpenedScene> open(bool shapes, int cut = 0) {
    leans = cut < 0;
    if (leans) {  // dents, six by six, leaning by up to 40 degrees
      constexpr int kSide = 96;
      std::vector<std::uint8_t> texels;
      for (int i = 0; i < kSide * kSide; ++i) {
        const double x = .6 * std::sin(2 * std::numbers::pi * 6 * (i % kSide + .5) / kSide), y = .5 * std::sin(2 * std::numbers::pi * 6 * (i / kSide + .5) / kSide + 1);
        for (const double c : {x, y, std::sqrt(1 - x * x - y * y)}) texels.push_back(std::uint8_t(std::lround((c * .5 + .5) * 255)));
        texels.push_back(255);
      }
      S::ImagePaintT i;
      i.data = std::make_unique<S::ResourceRef>(ref(eval::test::image_data(kSide, kSide, texels)));
      S::NodeKindUnion q;
      q.Set(std::move(i));
      holes = add(std::move(q), 0, "ImagePaint");
    } else if (cut) {  // six by six texels, every other one a hole; or as many as rays of a wide lamp don't tell apart
      std::vector<std::uint8_t> texels;
      for (int i = 0; i < cut * cut; ++i) texels.insert(texels.end(), {255, 255, 255, std::uint8_t((i % cut + i / cut) % 2 ? 255 : 0)});
      S::ImagePaintT i;
      i.data = std::make_unique<S::ResourceRef>(ref(eval::test::image_data(std::uint32_t(cut), std::uint32_t(cut), texels)));
      S::NodeKindUnion q;
      q.Set(std::move(i));
      holes = add(std::move(q), 0, "ImagePaint");
    }
    const auto eye = camera();
    base(eye, P::Translation, constant({-.3, 0, 9}));
    base(eye, P::ExposureEv100, constant({0}));
    base(light(), P::Illuminance, constant({2}));
    if (kLit) {
      const auto lamp = light(0, S::LightKind::Rectangle);
      auto& l = *pkg->composition->nodes[lamp]->kind.AsLight();
      l.width = 1, l.height = 1;
      base(lamp, P::Translation, constant({1, 1, 6})), base(lamp, P::Power, constant({150}));
    }
    const auto sky = light(0, S::LightKind::Sky), fill = light(0, S::LightKind::Fill);
    base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({.7, .8, 1})), base(sky, P::GroundColor, constant({.3, .3, .3}));
    base(sky, P::Illuminance, constant({1})), base(fill, P::Illuminance, constant({.3}));
    plain({-8, -6, 0, 8, -6, 0, 8, 6, 0, -8, 6, 0}, nullptr, {0, 1, 2, 0, 2, 3}, constant({0, 0, 0}), 1, {.6, .6, .6});
    t().root = frames(kFrames);
    // One that is held between two samples, twice, and a large one whose points all go along x.
    const st::Mesh small = sheet(30, 30), large = sheet(100 * fine, 60 * fine);
    const std::vector<st::Sample> held{wave(30, 30, 0, 0), wave(30, 30, 1, 0)};
    for (const double x : {-2.4, 1.1}) {
      const auto n = body(shapes, small, held, own ? scene::Shape::At{} : scene::Shape::At{0, 1, .4f}, constant({x, -1.2, .8}), .9, {.8, .4, .3});  // the nearest one, where it has faces of its own
      if (shapes) base(n, P::SampleTime, constant({.4 * kStep}));
    }
    std::vector<st::Sample> goes;
    for (int k = 0; k < (shapes ? 7 : 1); ++k) goes.push_back(wave(100 * fine, 60 * fine, 0, kFast * kStep * k, kFast));
    // Twice: the second's record begins a sample later, so that both show the same points and have another first pose.
    for (const bool later : {false, true}) {
      const double size = later ? .4 : 1.1, y = later ? -2.6 : 1;
      const auto n = body(shapes, large, later && shapes ? std::vector(goes.begin() + 1, goes.end()) : goes, {},
                          shapes ? constant({-1, y, 1}) : expr({(b.constant(-1) + size * kFast * (b.time() + kStep)).id, b.constant(y).id, b.constant(1).id}), size, {.3, .5, .8});
      if (shapes) base(n, P::SampleTime, expr({later ? b.time().id : (b.time() + kStep).id}));
    }
    settle();
    const auto built = eval::test::build(*this, {}, blobs.get());
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};

// `dense`: with so many points that a lit frame shows two moments of them, each for half of the shutter, against every eighth.
void same_film(int cut, bool dense = false, bool own = false) {
  Film shaped, meshes;
  shaped.own = meshes.own = own;
  if (dense) shaped.fine = meshes.fine = 6;
  const auto shapes = shaped.open(true, cut), plains = meshes.open(false, cut);
  ASSERT_TRUE(shapes && plains);
  source::Brought brought = source::brought_by(shapes);
  brought.blobs = shaped.blobs;
  const auto of_shapes = std::make_shared<source::SceneWorkers>(shapes, brought), of_plain = std::make_shared<source::SceneWorkers>(plains);
  std::vector<std::int64_t> all;
  for (std::int64_t f = 0; f < kFrames; ++f) all.push_back(f);
  using Pictures = std::vector<std::vector<std::uint8_t>>;
  const auto draw = [&](const char* how, const auto& workers, gpu::DeviceOptions options, const std::vector<std::int64_t>& frames, std::uint32_t threads, std::uint32_t steps, bool film,
                        std::vector<ir::Hash>& want, Pictures* pictures) {
    std::fprintf(stderr, "[shapes] %s, %u steps%s\n", how, steps, film ? ", looked up in two views" : "");
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    FramesAsk ask{.width = 640, .height = 360, .steps = steps, .workers = threads, .window = threads, .film = film, .angle = 360};  // over as much of a frame, film or none
    std::mutex m;
    if (pictures) {
      pictures->resize(frames.size());
      ask.deliver = [&](std::uint32_t at, std::span<const std::uint8_t> bytes) {
        const std::lock_guard lock(m);
        if (at < pictures->size()) (*pictures)[at].assign(bytes.begin(), bytes.end());
      };
    }
    const auto made = make_frames(*dev, workers, frames, ask);
    ASSERT_EQ(made.failure, "") << how;
    EXPECT_TRUE(tk::noErrors(*dev));
    if (want.empty()) want = made.bytes;
    std::string other;
    for (std::size_t k = 0; k < frames.size(); ++k)
      if (made.bytes[k] != want[std::size_t(frames[k])]) other += " " + std::to_string(frames[k]);
    EXPECT_EQ(other, "") << how << ", " << steps << (film ? " steps looked up in two views" : " steps");
  };
  if (dense) {
    std::vector<ir::Hash> want, other;
    Pictures two, every;
    const gpu::DeviceOptions plain = tk::options();
    ASSERT_NO_FATAL_FAILURE(draw("in order", of_shapes, plain, all, 0, 8, true, want, &two));
    if (::testing::Test::IsSkipped()) return;
    ASSERT_NO_FATAL_FAILURE(draw("backwards", of_shapes, plain, {all.rbegin(), all.rend()}, 0, 8, true, want, nullptr));
    ASSERT_NO_FATAL_FAILURE(draw("alone", of_shapes, plain, {5}, 0, 8, true, want, nullptr));
    gpu::DeviceOptions how = plain;
    how.poison = true, how.poisonPattern = 0x7f7fffffu;
    ASSERT_NO_FATAL_FAILURE(draw("poisoned", of_shapes, how, all, 0, 8, true, want, nullptr));
    ASSERT_NO_FATAL_FAILURE(draw("every moment", of_shapes, plain, all, 0, 8, false, other, &every));
    EXPECT_NE(want, other) << "not from two moments";
    for (std::size_t f = 0; f < all.size(); ++f) {
      ASSERT_EQ(two[f].size(), every[f].size());
      double sum = 0;
      for (std::size_t i = 0; i < two[f].size(); ++i) sum += std::abs(int(two[f][i]) - int(every[f][i]));
      std::fprintf(stderr, "[shapes] frame %zu: %.4f of 255 in the mean\n", f, sum / (double(two[f].size()) * 3 / 4));
      EXPECT_LT(sum / (double(two[f].size()) * 3 / 4), .8) << "frame " << f;
    }
    return;
  }
  // A film's blurred frames are looked up in two views, whose light asks for a shape that bends at every step.
  struct How {
    std::uint32_t steps;
    bool film;
  };
  for (const auto [steps, film] : {How{1, false}, How{8, false}, How{8, true}}) {
    if (film && !kLit) continue;
    std::vector<ir::Hash> want, other;
    Pictures posed, single;
    const gpu::DeviceOptions plain = tk::options();
    ASSERT_NO_FATAL_FAILURE(draw("in order", of_shapes, plain, all, 0, steps, film, want, &posed));
    if (::testing::Test::IsSkipped()) return;
    EXPECT_EQ(std::set<ir::Hash>(want.begin(), want.end()).size(), all.size());
    ASSERT_NO_FATAL_FAILURE(draw("one at a time", of_shapes, plain, all, 1, steps, film, want, nullptr));
    ASSERT_NO_FATAL_FAILURE(draw("backwards", of_shapes, plain, {all.rbegin(), all.rend()}, 0, steps, film, want, nullptr));
    ASSERT_NO_FATAL_FAILURE(draw("alone", of_shapes, plain, {5}, 0, steps, film, want, nullptr));
    gpu::DeviceOptions how = plain;
    how.budgets.derived = 64 << 10;  // nothing that is kept from one frame to the next
    ASSERT_NO_FATAL_FAILURE(draw("nothing kept", of_shapes, how, all, 0, steps, film, want, nullptr));
    how = plain, how.poison = true, how.poisonPattern = 0x7f7fffffu;
    ASSERT_NO_FATAL_FAILURE(draw("poisoned", of_shapes, how, all, 0, steps, film, want, nullptr));
    ASSERT_NO_FATAL_FAILURE(draw("plain meshes", of_plain, plain, all, 0, steps, film, other, &single));
    for (std::size_t f = 0; f < all.size(); ++f) {
      ASSERT_EQ(posed[f].size(), single[f].size());
      std::size_t far = 0;
      double sum = 0;
      for (std::size_t i = 0; i < posed[f].size(); i += 4) {
        int most = 0;
        for (std::size_t c = 0; c < 3; ++c) most = std::max(most, std::abs(int(posed[f][i + c]) - int(single[f][i + c]))), sum += std::abs(int(posed[f][i + c]) - int(single[f][i + c]));
        far += most > 12;
      }
      const double pixels = double(posed[f].size()) / 4;
      std::fprintf(stderr, "[shapes] frame %zu: %.4f %% of the pixels are apart, %.4f of 255 in the mean\n", f, 100 * double(far) / pixels, sum / 3 / pixels);
      // Not the same bytes: soft shadows are asked for with a chance of their own.
      EXPECT_LT(double(far) / pixels, .004) << "frame " << f << ", " << steps << " steps";
      EXPECT_LT(sum / 3 / pixels, .4) << "frame " << f << ", " << steps << " steps";
    }
  }
}

TEST(ShapesFrames, TheSameBytesWhoeverDrawsAndThePictureOfPlainMeshes) { same_film(0); }
// The sun, the panel and the sky shine through the holes of an image.
TEST(ShapesFrames, HolesByAnImageLetTheLightThrough) { same_film(6); }
// A mesh that bends keeps no tangents: each triangle has its own.
TEST(ShapesFrames, ANormalMapLiesAsOnPlainMeshes) { same_film(-1); }
// Finer holes than its rays are apart: the image's smaller copies tell how much of it is open, as on a plain mesh.
TEST(ShapesFrames, FineHolesLetTheLightThrough) { same_film(512); }
TEST(ShapesFrames, ADenseOneIsShownAtTwoMoments) {
  if (!kLit) GTEST_SKIP() << "a blurred frame from two views is Vulkan's alone";
  same_film(0, true);
}

// Water: each sample has other points and other faces, and goes on by its own speed until the next is nearer.
TEST(ShapesFrames, FacesOfTheirOwn) { same_film(0, false, true); }
TEST(ShapesFrames, ADenseOneWithFacesOfItsOwn) {
  if (!kLit) GTEST_SKIP() << "a blurred frame from two views is Vulkan's alone";
  same_film(0, true, true);
}

/// A sheet that waves, over a floor, coloured by where its points are at rest from left to right: as one formula, as a flat one
/// that bends (Surface.bend), or as a flat mesh that does. Beside it a small one of as many points as are posed by themselves,
/// so that a frame has two groups of what bends.
enum class Bent { Written, Formula, Mesh };
std::shared_ptr<const scene::OpenedScene> bent(Film& f, Bent how) {
  auto& b = f.b;
  const auto wave = [&](auto x, auto y, auto z) {
    const auto t = b.time();
    return std::array{x + b.constant(.15) * sin(b.constant(3) * y + b.constant(4) * t), y + b.constant(.3) * sin(b.constant(2) * x + b.constant(3) * t), z + b.constant(.35) * sin(b.constant(4) * x + b.constant(5) * t) * cos(b.constant(3) * y)};
  };
  const auto eye = f.camera();
  f.base(eye, P::Translation, constant({0, 0, 9})), f.base(eye, P::ExposureEv100, constant({0}));
  f.base(f.light(), P::Illuminance, constant({2}));
  if (kLit) {
    const auto lamp = f.light(0, S::LightKind::Rectangle);
    auto& l = *f.pkg->composition->nodes[lamp]->kind.AsLight();
    l.width = 1, l.height = 1;
    f.base(lamp, P::Translation, constant({1, 1, 6})), f.base(lamp, P::Power, constant({150}));
  }
  const auto sky = f.light(0, S::LightKind::Sky);
  f.base(sky, P::LightColor, constant({.4, .6, 1})), f.base(sky, P::HorizonColor, constant({.7, .8, 1})), f.base(sky, P::GroundColor, constant({.3, .3, .3})), f.base(sky, P::Illuminance, constant({1}));
  f.plain({-8, -6, 0, 8, -6, 0, 8, 6, 0, -8, 6, 0}, nullptr, {0, 1, 2, 0, 2, 3}, constant({0, 0, 0}), 1, {.6, .6, .6});
  f.t().root = f.frames(kFrames);
  struct Size {
    std::uint32_t across, down;
    double place[3], scale;
  };
  for (const auto& [kAcross, kDown, place, scale] : {Size{60, 40, {0, 0, 1.2}, 1.8}, Size{250, 200, {2.6, 1.2, .8}, .5}}) {
    std::uint32_t n;
    if (how == Bent::Mesh) {
      st::Sample flat;
      flat.place_form = ir::PlaceForm::Floats;
      for (std::uint32_t i = 0; i < (kAcross + 1) * (kDown + 1); ++i) flat.places.push_back({2. * (i % (kAcross + 1)) / kAcross - 1, 2. * (i / (kAcross + 1)) / kDown - 1, 0});
      n = f.bare(true, st::grid(kAcross, kDown), {flat}, {}, constant({place[0], place[1], place[2]}), scale, {.8, .8, .8});
      f.base(n, P::SampleTime, constant({0}));
    } else {
      const auto u = b.param(0), v = b.param(1), none = b.constant(0);
      const auto to = how == Bent::Written ? wave(u, v, none) : std::array{u, v, none};
      S::ParametricSurfaceT ps;
      ps.x = to[0].id, ps.y = to[1].id, ps.z = to[2].id;
      ps.u_min = ps.v_min = -1, ps.u_max = ps.v_max = 1, ps.u_samples = kAcross + 1, ps.v_samples = kDown + 1;
      S::SurfaceSourceUnion source;
      source.Set(std::move(ps));
      n = f.surface(std::move(source), constant({place[0], place[1], place[2]}), scale, {.8, .8, .8});
    }
    auto& s = *f.pkg->composition->nodes[n]->kind.AsSurface();
    if (how != Bent::Written) {
      s.bend = std::make_unique<S::ExprRefT>();
      for (const auto& e : wave(b.param(0), b.param(1), b.param(2))) s.bend->outputs.push_back(e.id);
    }
    s.color_by = std::make_unique<S::ColorByT>();
    s.color_by->value = how == Bent::Written ? S::SurfaceValue::Formula : S::SurfaceValue::X, s.color_by->low = -1, s.color_by->high = 1;
    if (how == Bent::Written) s.color_by->formula = b.param(0).id;
    s.color_by->palette.emplace_back(0., S::Vec3(.9, .2, .1)), s.color_by->palette.emplace_back(1., S::Vec3(.1, .3, .9));
  }
  f.settle();
  const auto built = eval::test::build(f, {}, f.blobs.get());
  EXPECT_TRUE(built);
  ir::Diagnostics d;
  auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
  EXPECT_TRUE(o) << eval::test::messages(d);
  return o;
}

TEST(BendsFrames, TheSamePictureHoweverItIsSaid) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  std::vector<std::int64_t> all;
  for (std::int64_t f = 0; f < kFrames; ++f) all.push_back(f);
  struct How {
    std::uint32_t steps;
    bool film;
  };
  for (const auto [steps, film] : {How{1, false}, How{8, false}, How{8, true}}) {
    if (film && !kLit) continue;
    std::vector<std::vector<std::vector<std::uint8_t>>> pictures;
    for (const Bent how : {Bent::Written, Bent::Formula, Bent::Mesh}) {
      Film scene;
      const auto opened = bent(scene, how);
      ASSERT_TRUE(opened);
      source::Brought brought = source::brought_by(opened);
      brought.blobs = scene.blobs;
      auto& to = pictures.emplace_back(all.size());
      FramesAsk ask{.width = 640, .height = 360, .steps = steps, .film = film, .angle = 360};
      std::mutex m;
      ask.deliver = [&](std::uint32_t at, std::span<const std::uint8_t> bytes) {
        const std::lock_guard lock(m);
        if (at < to.size()) to[at].assign(bytes.begin(), bytes.end());
      };
      const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(opened, brought), all, ask);
      ASSERT_EQ(made.failure, "") << int(how);
      EXPECT_TRUE(tk::noErrors(*dev));
      EXPECT_EQ(std::set<ir::Hash>(made.bytes.begin(), made.bytes.end()).size(), all.size());
    }
    for (std::size_t way = 1; way < pictures.size(); ++way)
      for (std::size_t f = 0; f < all.size(); ++f) {
        const auto &a = pictures[0][f], &x = pictures[way][f];
        ASSERT_EQ(a.size(), x.size());
        std::size_t far = 0;
        double sum = 0;
        for (std::size_t i = 0; i < a.size(); i += 4) {
          int most = 0;
          for (std::size_t c = 0; c < 3; ++c) most = std::max(most, std::abs(int(a[i + c]) - int(x[i + c]))), sum += std::abs(int(a[i + c]) - int(x[i + c]));
          far += most > 12;
        }
        const double pixels = double(a.size()) / 4;
        std::fprintf(stderr, "[bends] %s, %u steps%s, frame %zu: %.4f %% of the pixels are apart, %.4f of 255 in the mean\n", way == 1 ? "formula" : "mesh", steps, film ? " in two views" : "", f,
                     100 * double(far) / pixels, sum / 3 / pixels);
        EXPECT_LT(double(far) / pixels, .004) << "way " << way << ", frame " << f << ", " << steps << " steps";
        EXPECT_LT(sum / 3 / pixels, .4) << "way " << way << ", frame " << f << ", " << steps << " steps";
      }
  }
}

// Without the blobs a frame is refused by name.
TEST(ShapesFrames, WithoutTheirSamplesTheyAreRefused) {
  Film film;
  const auto opened = film.open(true);
  ASSERT_TRUE(opened);
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(opened), {0}, {64, 36, 1, "", 0, 0, false, {}});
  EXPECT_NE(made.failure.find("SHAPE_UNSUPPORTED"), std::string::npos) << made.failure;
}

}  // namespace
}  // namespace palladion::render::sky::test
