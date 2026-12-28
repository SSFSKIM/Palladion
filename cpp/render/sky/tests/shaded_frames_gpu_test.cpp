// A small film of the shadows alone of sheets that a shader makes faint, whose sheets stand beside the picture: each frame is the same
// bytes whoever draws it, and the picture of sheets that say by themselves how faint they are.
#include <cmath>
#include <fstream>
#include <set>

#include "frames.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/gpu/testkit.h"
#include "table_build.h"

namespace palladion::render::sky::test {
namespace {
namespace tk = gpu::testkit;
namespace S = schema;
using eval::E;
using eval::test::constant;
using eval::test::expr;
using eval::test::Kind;
using P = schema::PropertyId;

constexpr std::uint32_t kRows = 12;
constexpr std::int64_t kFrames = 6;
#ifdef __APPLE__
constexpr bool kLit = false;  // panels, and a blurred frame from two views, are Vulkan's alone (source::Parts)
#else
constexpr bool kLit = true;
#endif

// Black, and so are the sheets that say it themselves and the bar over them: what they send on, which goes past what a shader fades,
// is not what is looked at here.
const std::string kLook = R"(import palladion.shader;
struct Halves : ISurfaceMaterial {
    struct Params { float left, right; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(0.0, 0.0, 0.5).withOpacity(at.own.x < 0.0 ? p.left : p.right); }
};
)";

enum class How { None, Said, Shader };
enum class By { Panel, Ball, Sky };  // a sun with a panel; or with a ball, by which a frame's lamps are asked as many are (view3d::many_lamps); or a sky and a fill
struct Film : eval::test::Rows {
  std::uint32_t sheet(std::uint32_t parent, std::vector<double> at, std::vector<double> half) {
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data({-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, {0, 1, 2, 0, 2, 3})));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), parent, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::Translation, constant(at)), base(n, P::Scale, constant(half));
    return n;
  }
  // A sheet of two halves, each of a share of its own. `own`: what a copy's row says, by which they are multiplied.
  void halves(How how, std::uint32_t parent, std::vector<double> at, double half, double left, double right, std::optional<E> own = {}) {
    if (how == How::None) return;
    const auto faint = [&](std::uint32_t n, double by) { base(n, P::BaseColor, constant({0, 0, 0})), base(n, P::Opacity, own ? expr({(*own * by).id}) : constant({by})); };
    if (how == How::Said) {
      faint(sheet(parent, {at[0] - half / 2, at[1], at[2]}, {half / 2, half, 1}), left);
      faint(sheet(parent, {at[0] + half / 2, at[1], at[2]}, {half / 2, half, 1}), right);
      return;
    }
    const auto n = sheet(parent, at, {half, half, 1}), s = shader(S::ShaderPoint::SurfaceMaterial, "Halves", kLook);
    shader_value(s, "left", {left}), shader_value(s, "right", {right});
    pkg->composition->nodes[n]->kind.AsSurface()->shader = s;
    if (own) faint(n, 1);
  }
  std::shared_ptr<const scene::OpenedScene> open(How how, By by) {
    base(camera(), P::Translation, constant({0, 0, 4}));
    if (by == By::Sky) return sky(how);
    const bool ball = by == By::Ball;
    // From far to the right and above, down to the middle of the picture; the sheets hang half-way, where the camera doesn't look.
    const double turn = std::atan2(5., 3.);
    const auto slants = [&](std::uint32_t n) { base(n, P::Rotation, constant({0, std::sin(turn / 2), 0, std::cos(turn / 2)})); };
    const auto sun = light();
    slants(sun), base(sun, P::Illuminance, constant({2}));
    if (kLit) {
      const auto lamp = light(0, ball ? S::LightKind::Ball : S::LightKind::Rectangle);
      auto& l = *pkg->composition->nodes[lamp]->kind.AsLight();
      if (ball) base(lamp, P::LampRadius, constant({.4}));
      else l.width = 1, l.height = 1;
      slants(lamp), base(lamp, P::Translation, constant({10, 0, 6})), base(lamp, P::Power, constant({400}));
    }
    base(sheet(0, {0, 0, 0}, {12, 12, 1}), P::BaseColor, constant({.6, .6, .6}));
    t().root = frames(kFrames);
    halves(how, 0, {4.6, -.6, 3}, .5, .85, .3);
    // One over a part of the first, and one that flies past; and a solid bar.
    halves(how, 0, {5.0, -.3, 2.8}, .4, .25, .6);
    const auto flies = group();
    base(flies, P::Translation, expr({(b.time() * 6. - 1.).id, b.constant(0).id, b.constant(0).id}));
    halves(how, flies, {5.2, .5, 3}, .3, .7, .4);
    sheet(0, {5.6, 0, 3}, {.05, 1, 1});
    const auto rows = table(kRows);
    const E k = b.param(0);
    formula(rows, "place", {5.0 + 0.7 * cos(k * 2.4 + b.time() * 3.0), 0.9 + 0.2 * sin(k * 1.7), 2.9 + 0.01 * k}, Kind::Place), formula(rows, "share", {0.2 + 0.06 * k});
    S::CopiesT c;
    c.table = rows, c.place = 0;
    S::NodeKindUnion u;
    u.Set(std::move(c));
    if (how != How::None) halves(how, group(add(std::move(u), 0, "Copies")), {0, 0, 0}, .12, .9, .5, b.column(reads(rows, 1)));
    return opened();
  }
  // The sheets hang low over the floor above and below the picture, whose camera sees 4.9 by 2.7 of it from straight above: one that
  // flies past, copies, and a bar over them. So the picture has their shadows alone.
  std::shared_ptr<const scene::OpenedScene> sky(How how) {
    const auto above = light(0, S::LightKind::Sky), fill = light(0, S::LightKind::Fill);
    base(camera(), P::Translation, constant({0, 0, 1.5}));
    base(above, P::LightColor, constant({.4, .6, 1})), base(above, P::HorizonColor, constant({.7, .8, 1})), base(above, P::GroundColor, constant({.3, .3, .3}));
    base(above, P::Illuminance, constant({.7})), base(fill, P::Illuminance, constant({.2}));
    base(sheet(0, {0, 0, 0}, {12, 12, 1}), P::BaseColor, constant({.6, .6, .6}));
    t().root = frames(kFrames);
    halves(how, 0, {-.2, 3.95, .8}, 2.5, .85, .3);
    halves(how, 0, {.4, -3.9, .7}, 2.45, .25, .9);
    const auto flies = group();
    base(flies, P::Translation, expr({(b.time() * 4. - .5).id, b.constant(0).id, b.constant(0).id}));
    halves(how, flies, {0, 2.05, .5}, .6, .7, .4);
    base(sheet(0, {.2, 1.65, 1.2}, {2, .2, 1}), P::BaseColor, constant({0, 0, 0}));
    const auto rows = table(kRows);
    const E k = b.param(0);
    formula(rows, "place", {1.1 * cos(k * 2.4 + b.time() * 3.0), -1.95 + 0.2 * sin(k * 1.7), 0.3 + 0.005 * k}, Kind::Place), formula(rows, "share", {0.2 + 0.06 * k});
    S::CopiesT c;
    c.table = rows, c.place = 0;
    S::NodeKindUnion u;
    u.Set(std::move(c));
    if (how != How::None) halves(how, group(add(std::move(u), 0, "Copies")), {0, 0, 0}, .3, .9, .5, b.column(reads(rows, 1)));
    return opened();
  }
  std::shared_ptr<const scene::OpenedScene> opened() {
    ir::Diagnostics d;
    std::shared_ptr<const scene::OpenedScene> out;
    if (auto package = daemon::jobs::build_package(wire(), d)) out = scene::OpenedScene::open(std::move(package->file), d);
    EXPECT_TRUE(out) << eval::test::messages(d);
    return out;
  }
};

class ShadedFrames : public ::testing::TestWithParam<By> {};
TEST_P(ShadedFrames, TheShadowsOfWhatAShaderFadesAreThoseOfWhatIsAsFaint) {
  if (GetParam() == By::Ball && !kLit) GTEST_SKIP() << "balls are Vulkan's";
  const auto shaded = Film().open(How::Shader, GetParam()), said = Film().open(How::Said, GetParam()), none = Film().open(How::None, GetParam());
  ASSERT_TRUE(shaded && said && none);
  std::vector<std::int64_t> all;
  for (std::int64_t f = 0; f < kFrames; ++f) all.push_back(f);
  using Pictures = std::vector<std::vector<std::uint8_t>>;
  const auto draw = [&](const char* how, const auto& scene, gpu::DeviceOptions options, std::vector<std::int64_t> frames, std::uint32_t threads, std::uint32_t steps, bool film,
                        std::vector<ir::Hash>& want, Pictures* pictures) {
    std::fprintf(stderr, "[shaded] %s, %u steps%s\n", how, steps, film ? ", looked up in two views" : "");
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    FramesAsk ask{640, 360, steps, "", threads, threads, film, {}};
    std::mutex m;
    if (pictures) {
      pictures->resize(frames.size());
      ask.deliver = [&](std::uint32_t at, std::span<const std::uint8_t> bytes) {
        const std::lock_guard lock(m);
        if (at < pictures->size()) (*pictures)[at].assign(bytes.begin(), bytes.end());
      };
    }
    const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), frames, ask);
    ASSERT_EQ(made.failure, "") << how;
    EXPECT_TRUE(tk::noErrors(*dev));
    if (want.empty()) want = made.bytes;
    std::string other;
    for (std::size_t k = 0; k < frames.size(); ++k)
      if (made.bytes[k] != want[std::size_t(frames[k])]) other += " " + std::to_string(frames[k]);
    EXPECT_EQ(other, "") << how << ", " << steps << (film ? " steps looked up in two views" : " steps");
  };
  const auto apart = [](const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b, double& far, double& mean) {
    far = mean = 0;
    for (std::size_t i = 0; i < a.size(); i += 4) {
      int most = 0;
      for (std::size_t c = 0; c < 3; ++c) most = std::max(most, std::abs(int(a[i + c]) - int(b[i + c]))), mean += std::abs(int(a[i + c]) - int(b[i + c]));
      far += most > 12;
    }
    far /= double(a.size()) / 4, mean /= 3 * double(a.size()) / 4;
  };
  for (const auto& [steps, film] : {std::pair{1u, false}, {8u, false}, {8u, true}}) {
    if (film && !kLit) continue;
    const bool quick = std::getenv("PLD_QUICK");
    if (quick && steps > 1) continue;
    std::vector<ir::Hash> want, other, empty;
    Pictures asked, told, bare;
    const gpu::DeviceOptions plain = tk::options();
    ASSERT_NO_FATAL_FAILURE(draw("in order", shaded, plain, all, 0, steps, film, want, &asked));
    if (IsSkipped()) return;
    EXPECT_EQ(std::set<ir::Hash>(want.begin(), want.end()).size(), all.size());
    if (!quick) ASSERT_NO_FATAL_FAILURE(draw("one at a time", shaded, plain, all, 1, steps, film, want, nullptr));
    gpu::DeviceOptions how = plain;
    how.poison = true, how.poisonPattern = 0x7f7fffffu;
    if (!quick) ASSERT_NO_FATAL_FAILURE(draw("backwards, poisoned", shaded, how, {all.rbegin(), all.rend()}, 0, steps, film, want, nullptr));
    ASSERT_NO_FATAL_FAILURE(draw("said by the sheets", said, plain, all, 0, steps, film, other, &told));
    ASSERT_NO_FATAL_FAILURE(draw("without them", none, plain, all, 0, steps, film, empty, &bare));
    for (std::size_t f = 0; f < all.size(); ++f) {
      ASSERT_EQ(asked[f].size(), told[f].size());
      double far, mean, shade, shades;
      apart(asked[f], told[f], far, mean), apart(told[f], bare[f], shade, shades);
      std::fprintf(stderr, "[shaded] frame %zu: %.4f %% of the pixels are apart, %.4f of 255 in the mean; the shadows are %.1f %% and %.2f\n", f, 100 * far, mean, 100 * shade, shades);
      if (const char* to = std::getenv("PLD_PICTURES"); to && f == 2)
        for (const auto& [name, of] : {std::pair{"asked", &asked}, {"told", &told}, {"bare", &bare}}) {
          std::ofstream o(std::string(to) + "/" + name + "-" + std::to_string(steps) + (film ? "f" : "") + ".ppm", std::ios::binary);
          o << "P6\n640 360\n255\n";
          for (std::size_t i = 0; i < (*of)[f].size(); i += 4) o.write(reinterpret_cast<const char*>((*of)[f].data() + i), 3);
        }
      EXPECT_GT(shade, .05) << "the shadows aren't in the picture";
      EXPECT_LT(far, .002) << "frame " << f << ", " << steps << " steps";
      EXPECT_LT(mean, .3) << "frame " << f << ", " << steps << " steps";
    }
  }
}

INSTANTIATE_TEST_SUITE_P(Lamps, ShadedFrames, ::testing::Values(By::Panel, By::Ball, By::Sky), [](const auto& i) { return i.param == By::Panel ? "APanel" : i.param == By::Ball ? "ABall" : "ASky"; });

}  // namespace
}  // namespace palladion::render::sky::test
