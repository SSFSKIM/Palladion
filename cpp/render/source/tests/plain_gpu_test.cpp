// A Mac's plain light (view3d/plain.h), drawn through the loop: which form a frame is drawn by, its picture beside the full light's,
// and that a scene it doesn't draw is drawn as by a registry without it.
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurfaceRef.h>

#include <mutex>
#include <set>

#include "drawn_frames.h"
#include "palladion/gpu/import.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/source/film.h"
#include "palladion/render/view3d/plain.h"
#include "table_build.h"

namespace palladion::render::source::test {
namespace {

using namespace std::chrono_literals;
using U = std::uint32_t;
using P = schema::PropertyId;
using eval::test::constant;
constexpr U kWide = 320, kHigh = 180;

// A white ground that faces the camera, and two metres before it a blue plate of two by two whose shadow falls to its left.
struct Shot {
  double plate = 1;     // its opacity
  double exposure = 0;  // of a finish; 0: none
  bool mist = false;
  U fine = 1;           // quads along a side of the ground
  double at = 0;        // where the plate stands, along x
  double shines = 0;
  bool copied = false;  // the plate by a table, which puts another one at 0
  bool spared = false;  // it is not in the sun's way
  bool bare = false;    // the ground throws no shadow
  double lean = M_PI / 4;  // how far the sun stands off the camera's own line, to the right
  double mark = 0;      // where a flat square lies, along x; 0: none
};
std::shared_ptr<const scene::OpenedScene> opened(const Shot& s) {
  eval::test::Rows p;
  p.t().root = p.frames(2);
  const U camera = p.camera();
  p.base(camera, P::VerticalFov, constant({2 * std::atan(.5)}));
  p.base(camera, P::Translation, constant({0, 0, 10})), p.base(camera, P::ExposureEv100, constant({0}));
  const U sun = p.light(0, schema::LightKind::Directional);
  p.pkg->composition->nodes[sun]->kind.AsLight()->casts_shadows = true;
  p.base(sun, P::Rotation, constant({0, std::sin(s.lean / 2), 0, std::cos(s.lean / 2)})), p.base(sun, P::Illuminance, constant({4}));
  U holds = 0;
  if (s.copied) {
    const U table = p.table(2);
    p.constants(table, "at", eval::test::Kind::Place, 3, {float(s.at), 0, 0, 0, 0, 0});
    schema::CopiesT c;
    c.table = table, c.place = 0;
    schema::NodeKindUnion k;
    k.Set(std::move(c)), holds = p.add(std::move(k), 0, "Copies");
  }
  const auto sheet = [&](double half, std::array<double, 3> at_, std::array<double, 3> colour, double opacity, U fine, U below = 0) {
    std::vector<double> at;
    std::vector<U> corners;
    for (U j = 0; j <= fine; ++j)
      for (U i = 0; i <= fine; ++i) at.insert(at.end(), {half * (2. * i / fine - 1), half * (2. * j / fine - 1), 0.});
    for (U j = 0; j < fine; ++j)
      for (U i = 0; i < fine; ++i) {
        const U a = j * (fine + 1) + i, b = a + fine + 1;
        corners.insert(corners.end(), {a, a + 1, b + 1, a, b + 1, b});
      }
    schema::MeshResourceT m;
    m.data = std::make_unique<schema::ResourceRef>(p.ref(eval::test::mesh_data(at, corners)));
    schema::SurfaceT surface;
    surface.source.Set(std::move(m)), surface.double_sided = true;
    schema::NodeKindUnion k;
    k.Set(std::move(surface));
    const U n = p.add(std::move(k), below, "Mesh");
    p.base(n, P::Translation, constant({at_[0], at_[1], at_[2]})), p.base(n, P::BaseColor, constant({colour[0], colour[1], colour[2]}));
    p.base(n, P::Roughness, constant({1})), p.base(n, P::Opacity, constant({opacity}));
    return n;
  };
  const U ground = sheet(12, {0, 0, -1}, {.8, .8, .8}, 1, s.fine), plate = sheet(1, {s.copied ? 0 : s.at, 0, 1}, {.1, .2, .8}, s.plate, 1, holds);
  if (s.shines) p.base(plate, P::Emission, constant({s.shines, s.shines, s.shines}));
  p.pkg->composition->nodes[ground]->kind.AsSurface()->casts_shadows = !s.bare;
  if (s.spared) {
    auto& casts = p.pkg->composition->nodes[sun]->kind.AsLight()->casts;
    casts = std::make_unique<schema::ThingsT>(), casts->but = {plate};
  }
  if (s.mark) {
    const U flat = p.path(0, eval::test::unit_square());
    p.base(flat, P::Translation, constant({s.mark, 0, 0})), p.base(flat, P::FillColor, constant({1, .5, 0})), p.base(flat, P::FillOpacity, constant({1}));
  }
  if (s.mist) {
    const U haze = p.density(schema::DensityKind::Haze, true);
    p.base(haze, P::Strength, constant({.03})), p.base(haze, P::LightColor, constant({.05, .1, .2}));
  }
  if (s.exposure) p.base(p.picture_finish(), P::Exposure, constant({s.exposure}));
  auto package = eval::test::build(p);
  if (!package) return nullptr;
  ir::Diagnostics diag;
  auto scene = scene::OpenedScene::open(std::move(package->file), diag);
  EXPECT_TRUE(scene) << eval::test::messages(diag);
  return scene;
}

// An encoder's surfaces, whose first plane is read as each is done.
class Planes final : public loop::Sink {
 public:
  Planes(gpu::Device& d, Pictures& out) : out_(out) {
    const void* keys[] = {kCVPixelBufferIOSurfacePropertiesKey, kCVPixelBufferMetalCompatibilityKey};
    CFDictionaryRef none = CFDictionaryCreate(nullptr, nullptr, nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    const void* values[] = {none, kCFBooleanTrue};
    CFDictionaryRef asked = CFDictionaryCreate(nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    for (int k = 0; k < 2; ++k) {
      CVPixelBufferRef buffer = nullptr;
      CVPixelBufferCreate(nullptr, kWide, kHigh, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, asked, &buffer);
      memory_.push_back(IOSurfaceRef(const_cast<void*>(CFRetain(CVPixelBufferGetIOSurface(buffer)))));
      CVPixelBufferRelease(buffer);
      auto made = gpu::importSurface(d, memory_.back(), "plain planes");
      EXPECT_TRUE(made.surface) << made.what;
      surfaces_.push_back(std::move(made.surface));
    }
    CFRelease(asked), CFRelease(none);
  }
  ~Planes() override {
    surfaces_.clear();
    for (IOSurfaceRef m : memory_) CFRelease(m);
  }
  U ring() const override { return U(surfaces_.size()); }
  std::shared_ptr<gpu::Surface> surface(U i) override { return surfaces_.at(i); }
  void onRelease(std::function<void(U)> wake) override { wake_ = std::move(wake); }
  void commit(const loop::Output& o) override {
    IOSurfaceRef m = memory_.at(U(o.surface));
    IOSurfaceLock(m, kIOSurfaceLockReadOnly, nullptr);
    const auto* from = static_cast<const std::uint8_t*>(IOSurfaceGetBaseAddressOfPlane(m, 0));
    const std::size_t row = IOSurfaceGetBytesPerRowOfPlane(m, 0);
    for (U k = 0; k < o.count; ++k) {
      auto& luma = out_.emplace_back();
      for (U y = 0; y < kHigh; ++y) luma.insert(luma.end(), from + y * row, from + y * row + kWide);
    }
    IOSurfaceUnlock(m, kIOSurfaceLockReadOnly, nullptr);
    done_ += o.count;
    surfaces_.at(U(o.surface))->released();
    if (wake_) wake_(U(o.surface));
  }
  bool drain() override { return false; }
  U finish() override { return done_; }

 private:
  Pictures& out_;
  std::vector<IOSurfaceRef> memory_;
  std::vector<std::shared_ptr<gpu::Surface>> surfaces_;
  std::function<void(U)> wake_;
  U done_ = 0;
};

struct Drawn {
  Pictures pictures;             // or their first planes
  std::set<std::string> plain;   // the forms of plain light that they are drawn by
};
// Two shots: one picture, half of each.
Drawn drawn(gpu::Device& device, const std::vector<Shot>& shots, bool plain, bool planes = false) {
  Drawn out;
  std::vector<std::shared_ptr<SceneWorkers>> all;
  for (const Shot& shot : shots) {
    const auto scene = opened(shot);
    if (!scene) return ADD_FAILURE() << "no scene", out;
    all.push_back(std::make_shared<SceneWorkers>(scene, brought_by(scene)));
  }
  const auto& workers = all.front();
  Parts parts;
  parts.rays = device.facts().rays.enabled, parts.plain = plain;
  parts.rows = workers->brought.rows;
  auto registry = make_registry(device.deviceClass(), parts);
  if (workers->brought.finish) registry = add_finish(*registry);
  const auto preset = make_preset("preview", *registry, device, [&](schema::PresetT& p) { p.settings->output_width = kWide, p.settings->output_height = kHigh; });
  std::mutex m;
  loop::EngineOptions options;
  options.onInstance = [&](loop::JobId, U, bool, const graph::Instance& i) {
    std::lock_guard l(m);
    for (const auto& w : i.works)
      if (w.implementation.starts_with("engine.plain")) out.plain.insert(w.implementation);
  };
  const std::uint64_t errors = device.errorCount();
  loop::Engine engine(device, options);
  loop::EngineJob job;
  job.registry = registry, job.preset = preset;
  job.pipelines = begin_pipelines(*registry, *preset, device);
  job.renderEpoch = render_epoch({}, *registry, device);
  const graph::TodayRoots roots{{planes ? graph::OutputKind::Surface : graph::OutputKind::Rgba8}, false, false};
  if (all.size() == 1) {
    job.source = std::make_shared<PackageSource>(workers, std::vector<std::int64_t>{0}, registry, preset, engine.residents(), roots);
  } else {
    std::vector<source::Shot> film;
    for (const auto& w : all) film.push_back({.duration = 2, .open = [w] { return w; }, .draws_3d = true});
    job.source = std::make_shared<FilmSource>(film, FilmSource::With{.registry = registry, .preset = preset, .store = engine.residents(), .roots = roots},
                                              std::vector{Passage{2, {{.first = Mix::Frame{0, 0}, .second = Mix::Frame{1, 0}}}}});
  }
  job.spec.id = 1;
  job.spec.streams.push_back({1, 0});
  std::string why;
  if (planes) {
    job.sinks.push_back(std::make_shared<Planes>(device, out.pictures));
  } else {
    media::LoopRawSinkOptions raw;
    raw.format = {kWide, kHigh, {30, 1}};
    raw.deliver = [&](U, std::span<const std::uint8_t> bytes) { return out.pictures.emplace_back(bytes.begin(), bytes.end()), true; };
    job.sinks.push_back(media::createLoopRawSink(raw, &why));
  }
  EXPECT_TRUE(job.sinks.back()) << why;
  engine.add(std::move(job));
  EXPECT_TRUE(engine.wait(1, 600s) && engine.settle(600s)) << "the job did not end";
  EXPECT_EQ(engine.failure(1), loop::Failure::None) << engine.failureText(1);
  for (const gpu::Incident& i : device.errors(errors).incidents) ADD_FAILURE() << i.codeName << ": " << i.text;
  if (const char* to = std::getenv("PLD_KEEP"))  // the pictures, in the order they are drawn, to look at
    for (const auto& picture : out.pictures) {
      static int number = 0;
      std::ofstream file(std::string(to) + "/" + std::to_string(number++) + ".ppm", std::ios::binary);
      file << "P6 " << kWide << " " << kHigh << " 255\n";
      for (std::size_t k = 0, each = planes ? 1 : 4; k < picture.size(); k += each)
        for (std::size_t c = 0; c < 3; ++c) file.put(char(picture[planes ? k : k + c]));
    }
  return out;
}
Drawn drawn(gpu::Device& device, const Shot& shot, bool plain, bool planes = false) { return drawn(device, std::vector{shot}, plain, planes); }
using Forms = std::set<std::string>;
int red(const std::vector<std::uint8_t>& p, U x, U y) { return p.at((y * kWide + x) * 4); }

class PlainGpu : public ::testing::Test {
 protected:
  static void SetUpTestSuite() {
    gpu::DeviceOptions o = gpu::testkit::options();
    o.rays = true;  // the full light's shadows
    device = gpu::testkit::open(o).release();
  }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device) GTEST_SKIP() << "no device";
  }
  static inline gpu::Device* device = nullptr;
};

TEST_F(PlainGpu, AViewIsDrawnInOnePassWithTheShadowOfItsSun) {
  for (const bool finish : {false, true})
    for (const double plate : {1., .5}) {
      SCOPED_TRACE(std::string(finish ? "a finish, " : "") + "a plate of " + std::to_string(plate));
      const Shot shot{.plate = plate, .exposure = finish ? -.5 : 0};
      const std::string layers = plate < 1 ? ".layers" : "";
      const Drawn full = drawn(*device, shot, false), plain = drawn(*device, shot, true), planes = drawn(*device, shot, true, true);
      ASSERT_TRUE(full.pictures.size() == 1 && plain.pictures.size() == 1 && planes.pictures.size() == 1);
      EXPECT_EQ(full.plain, Forms{});
      EXPECT_EQ(plain.plain, Forms{"engine.plain.picture" + layers});
      EXPECT_EQ(planes.plain, Forms{"engine.plain.planes" + std::string(finish ? ".finished" : "") + layers});

      const auto &a = full.pictures[0], &b = plain.pictures[0];
      const int lit = red(b, 198, 90), shade = red(b, 122, 90);
      EXPECT_GT(lit, 60);
      if (plate == 1) EXPECT_LT(shade, lit / 3);
      else EXPECT_TRUE(shade > lit / 3 && shade < lit - 10) << shade << " of " << lit;
      std::size_t off = 0;
      for (std::size_t k = 0; k < a.size(); ++k) off += std::abs(int(a[k]) - int(b[k])) > 6;
      EXPECT_LT(off, a.size() / 50) << "the full light's is another picture";  // the shadow's edges alone

      std::size_t wrong = 0;
      for (std::size_t k = 0; k < planes.pictures[0].size(); ++k) {
        const double luma = 16 + 219. / 255 * (.2126 * b[4 * k] + .7152 * b[4 * k + 1] + .0722 * b[4 * k + 2]);
        wrong += std::abs(luma - planes.pictures[0][k]) > 1.6;
      }
      EXPECT_EQ(wrong, 0u) << "the video's first plane is another picture";
    }
}

// More triangles than the GPU keeps of a pass that has no memory to put its samples into.
TEST_F(PlainGpu, AFrameOfManyTrianglesHasMemoryForItsSamples) {
  for (const double plate : {1., .5}) {
    const std::string layers = plate < 1 ? ".layers" : "";
    const Drawn few = drawn(*device, {.plate = plate}, true), many = drawn(*device, {.plate = plate, .fine = 1650}, true);
    EXPECT_EQ(many.plain, Forms{"engine.plain.picture" + layers + ".kept"});
    ASSERT_TRUE(few.pictures.size() == 1 && many.pictures.size() == 1);
    // At the shadow's edge a triangle that lies over a part of a pixel is lit at a place of that part.
    const auto [most, off] = apart(few.pictures[0], many.pictures[0]);
    EXPECT_TRUE(most < 32 && off < few.pictures[0].size() / 400) << off << " channels, the most by " << most;
  }
}

// What the full light says of these stands beside it: where the shadow is, and how bright things are.
TEST_F(PlainGpu, TheSunsShadowIsOfWhatIsInItsWayWhereverThatStands) {
  struct Case {
    const char* what;
    Shot shot;
    U x;  // a pixel of the ground where the plate's shadow would be
    bool shadow;
  };
  for (const Case& c : {Case{"a ground that throws none", {.bare = true}, 122, true}, Case{"a plate that the sun's light passes", {.spared = true}, 122, false},
                        Case{"a copy out of sight", {.at = 9.4, .copied = true}, 281, true}, Case{"one that the sun's light passes", {.at = 9.4, .copied = true, .spared = true}, 281, false},
                        Case{"a flat plate that the sun meets square, and nothing else that throws one", {.at = 3, .bare = true, .lean = 0}, 196, true}}) {
    SCOPED_TRACE(c.what);
    const Drawn full = drawn(*device, c.shot, false), plain = drawn(*device, c.shot, true);
    ASSERT_TRUE(full.pictures.size() == 1 && plain.pictures.size() == 1);
    EXPECT_EQ(plain.plain, Forms{"engine.plain.picture"});
    const auto &a = full.pictures[0], &b = plain.pictures[0];
    EXPECT_NEAR(red(a, c.x, 90), red(b, c.x, 90), 4);
    EXPECT_EQ(red(b, c.x, 90) < red(b, 20, 90) / 3, c.shadow) << red(b, c.x, 90) << " beside " << red(b, 20, 90);
    std::size_t off = 0;
    for (std::size_t k = 0; k < a.size(); ++k) off += std::abs(int(a[k]) - int(b[k])) > 6;
    EXPECT_LT(off, a.size() / 50) << "the full light's is another picture";
  }
}
// A sample holds no more than what the picture shows; under an exposure below 1 that is more than 1 before it.
TEST_F(PlainGpu, WhatIsBrightUnderALowExposureIsAsBright) {
  for (const double plate : {1., .5}) {
    SCOPED_TRACE(plate);
    const Shot shot{.plate = plate, .exposure = -2, .shines = 12, .mark = -5};
    const Drawn full = drawn(*device, shot, false), plain = drawn(*device, shot, true);
    ASSERT_TRUE(full.pictures.size() == 1 && plain.pictures.size() == 1);
    EXPECT_FALSE(plain.plain.empty());
    EXPECT_GT(red(full.pictures[0], 160, 90), 200);
    for (const U x : {160u, 50u})  // the plate and the flat square: what the plate lights is the full light's alone
      EXPECT_NEAR(red(full.pictures[0], x, 90), red(plain.pictures[0], x, 90), 3) << "at " << x;
  }
}
// Two frames whose 3D is the same are two pictures of it where another thing lies over each.
TEST_F(PlainGpu, APassageBetweenTwoPicturesOfTheSame3DIsDrawn) {
  const Shot one{.mark = -4}, other{.mark = 4};
  const Drawn a = drawn(*device, one, true), b = drawn(*device, other, true), both = drawn(*device, {one, other}, true);
  ASSERT_TRUE(a.pictures.size() == 1 && b.pictures.size() == 1 && both.pictures.size() == 1);
  EXPECT_EQ(both.plain, Forms{"engine.plain.picture"});
  int most = 0;
  for (std::size_t k = 0; k < both.pictures[0].size(); ++k)
    most = std::max(most, std::abs(2 * int(both.pictures[0][k]) - int(a.pictures[0][k]) - int(b.pictures[0][k])));
  EXPECT_LE(most, 4);
}

TEST_F(PlainGpu, ASceneThatItDoesNotDrawIsDrawnAsWithoutIt) {
  const Shot shot{.mist = true};
  const Drawn full = drawn(*device, shot, false), plain = drawn(*device, shot, true);
  EXPECT_EQ(plain.plain, Forms{});
  EXPECT_EQ(plain.pictures, full.pictures);
}

}  // namespace
}  // namespace palladion::render::source::test
