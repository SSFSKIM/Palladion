// Cards that stand in the scene's light, read as pictures (shaders/view3d/sheet.slang): under lamps whose shadows cross them they show
// what a mesh in their place shows, and where no shadow falls what they show drawn path by path.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include "../../sky/tests/frames.h"
#include "palladion/gpu/testkit.h"
#include "scene_build.h"

namespace palladion::render::shadows::test {
namespace {
namespace tk = gpu::testkit;
namespace S = schema;
using eval::test::constant;
using P = schema::PropertyId;
using D3 = std::array<double, 3>;
using U = std::uint32_t;
constexpr U kWide = 480, kHigh = 270;

struct Lamp {
  D3 turn{};                    // about x, then y, in radians, from one that shines along -z
  double lux = 4, size = .0093;  // the angle it is wide
  bool casts = true;
};
struct Bar {
  D3 at, half;
};
struct Shot {
  std::vector<Lamp> lamps{{{.5, .6, 0}}};
  std::vector<Bar> bars;
  double turn = 0;               // of the card, about y
  D3 colour{.8, .55, .3};        // encoded
  double opacity = 1;
  D3 behind{.05, .06, .09};
  D3 eye{0, 0, 9};
};
// Of a turn about y after one about x.
std::array<double, 4> turned(double x, double y) {
  const double a = std::sin(x / 2), b = std::cos(x / 2), c = std::sin(y / 2), d = std::cos(y / 2);
  return {d * a, c * b, -c * a, d * b};
}
double decoded(double e) { return e <= .04045 ? e / 12.92 : std::pow((e + .055) / 1.055, 2.4); }
struct Room : eval::test::Package {
  enum Sheet { Card, Mesh, None };
  std::shared_ptr<const scene::OpenedScene> open(const Shot& s, Sheet sheet) {
    pkg->composition->background = std::make_unique<S::Vec3>(s.behind[0], s.behind[1], s.behind[2]);
    base(camera(), P::Translation, constant({s.eye[0], s.eye[1], s.eye[2]}));
    for (const Lamp& l : s.lamps) {
      const U n = light();
      pkg->composition->nodes[n]->kind.AsLight()->casts_shadows = l.casts;
      base(n, P::Illuminance, constant({l.lux}));
      const auto q = turned(-l.turn[0], l.turn[1]);
      base(n, P::Rotation, constant({q[0], q[1], q[2], q[3]}));
      pkg->composition->nodes[n]->kind.AsLight()->angular_size = l.size;
    }
    for (const Bar& b : s.bars) box(b);
    const auto q = turned(0, s.turn);
    const std::vector<double> colour(s.colour.begin(), s.colour.end());
    if (sheet == Card) {
      const U n = path(0, eval::test::unit_square(), S::FillRule::NonZero, S::Embedding::PlanarInWorld);
      pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
      base(n, P::FillColor, constant({s.colour[0], s.colour[1], s.colour[2]})), base(n, P::StrokeOpacity, constant({0}));
      base(n, P::FillOpacity, constant({s.opacity}));
      base(n, P::Rotation, constant({q[0], q[1], q[2], q[3]})), base(n, P::Scale, constant({4, 2.5, 1}));
    } else if (sheet == Mesh) {
      const U n = solid({-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, {0, 1, 2, 0, 2, 3}, false);
      base(n, P::BaseColor, constant({decoded(s.colour[0]), decoded(s.colour[1]), decoded(s.colour[2])}));
      base(n, P::Roughness, constant({1})), base(n, P::Metalness, constant({0})), base(n, P::Specular, constant({0}));  // a card's light is diffuse alone
      if (s.opacity < 1) base(n, P::Opacity, constant({s.opacity}));
      base(n, P::Rotation, constant({q[0], q[1], q[2], q[3]})), base(n, P::Scale, constant({4, 2.5, 1}));
    }
    t().root = frames(1);
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }

 private:
  U solid(const std::vector<double>& p, const std::vector<U>& t, bool casts) {
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data(p, t)));
    S::SurfaceT s;
    s.source.Set(std::move(m)), s.double_sided = true, s.casts_shadows = casts;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    return add(std::move(k), 0, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
  }
  void box(const Bar& b) {
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? 1 : -1);
    const U n = solid(p, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5}, true);
    base(n, P::Translation, constant({b.at[0], b.at[1], b.at[2]})), base(n, P::Scale, constant({b.half[0], b.half[1], b.half[2]}));
    base(n, P::BaseColor, constant({.4, .4, .4}));
  }
};

class Sheets : public ::testing::Test {
 protected:
  void SetUp() override {
    gpu::DeviceOptions options = tk::options();
    options.rays = true;
    std::string why;
    dev = tk::open(options, &why);
    if (!dev) {
      if (tk::required()) FAIL() << "no device: " << why;
      GTEST_SKIP() << "no device: " << why;
    }
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  }
  void TearDown() override { if (dev) tk::drain(dev); }
  std::vector<std::uint8_t> draw(const Shot& s, Room::Sheet sheet, bool pictures, const std::string& name) {
    std::vector<std::uint8_t> out;
    const auto scene = Room().open(s, sheet);
    if (!scene) return out;
    sky::test::FramesAsk ask{kWide, kHigh, 1};
    ask.pictures = pictures;
    ask.deliver = [&](U, std::span<const std::uint8_t> rgba) { out.assign(rgba.begin(), rgba.end()); };
    EXPECT_EQ(sky::test::make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, ask).failure, "") << name;
    if (const char* keep = std::getenv("PLD_KEEP"); keep && !out.empty())
      if (std::FILE* f = std::fopen((std::string(keep) + "/" + name + ".rgba").c_str(), "wb")) std::fwrite(out.data(), 1, out.size(), f), std::fclose(f);
    return out;
  }
  struct Apart {
    int most = 0;
    double mean = 0, past = 0;  // of all channels; the share of pixels off by more than 12 codes
  };
  static Apart apart(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    Apart o;
    if (a.empty() || a.size() != b.size()) return {255, 255, 1};
    for (std::size_t p = 0; p < a.size(); p += 4) {
      int off = 0;
      for (std::size_t c = 0; c < 3; ++c) off = std::max(off, std::abs(int(a[p + c]) - int(b[p + c]))), o.mean += std::abs(int(a[p + c]) - int(b[p + c]));
      o.most = std::max(o.most, off), o.past += off > 12;
    }
    o.mean /= double(a.size() / 4 * 3), o.past /= double(a.size() / 4);
    return o;
  }
  // How far the two are apart where 9 x 9 pixels are averaged, at most, in codes: what an eye sees swim, which a ray's grain is not.
  static double broad(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    double most = 0;
    if (a.empty() || a.size() != b.size()) return 255;
    for (U y = 4; y + 4 < kHigh; y += 2)
      for (U x = 4; x + 4 < kWide; x += 2) {
        double sum = 0;
        for (U v = y - 4; v <= y + 4; ++v)
          for (U u = x - 4; u <= x + 4; ++u) {
            const std::size_t p = (std::size_t(v) * kWide + u) * 4 + 1;
            sum += int(a[p]) - int(b[p]);
          }
        most = std::max(most, std::abs(sum) / 81);
      }
    return most;
  }
  // `past`: the most pixels that may be off by more than 12 codes, where the mesh's own rays are few.
  void like_a_mesh(const Shot& s, const std::string& name, double mean, double past) {
    const auto card = draw(s, Room::Card, true, name + "-card"), mesh = draw(s, Room::Mesh, true, name + "-mesh");
    Shot bare = s;
    for (Lamp& l : bare.lamps) l.casts = false;
    const Apart off = apart(card, mesh), shadow = apart(draw(bare, Room::Card, true, name + "-bare"), mesh);
    std::printf("[sheets] %s: %d codes at most, %.3f in the mean, %.3f%% of the pixels past 12; without its shadow %.3f and %.3f%%\n", name.c_str(), off.most, off.mean, 100 * off.past, shadow.mean, 100 * shadow.past);
    EXPECT_LE(off.mean, mean) << name;
    EXPECT_LE(off.past, past) << name;
    EXPECT_GT(shadow.past, 4 * past) << name << ": no shadow falls there to speak of";
  }
  std::unique_ptr<gpu::Device> dev;
};

TEST_F(Sheets, WithoutShadowsShowWhatTheirPathsDo) {
  Shot s;
  s.lamps = {{{.5, .6, 0}, 3, .0093, false}, {{-.4, -.7, 0}, 2, .2, false}};
  for (const double turn : {0., .9})
    for (const double opacity : {1., .4}) {
      s.turn = turn, s.opacity = opacity;
      const std::string name = "plain-" + std::to_string(int(turn * 10)) + "-" + std::to_string(int(opacity * 10));
      const auto card = draw(s, Room::Card, true, name);
      const Apart off = apart(card, draw(s, Room::Card, false, name + "-paths"));
      EXPECT_GT(apart(card, draw(s, Room::None, true, name + "-none")).past, .2) << name << ": there is no card";
      std::printf("[sheets] %s: %d codes at most, %.3f in the mean\n", name.c_str(), off.most, off.mean);
      EXPECT_LE(off.mean, .05) << name;
      EXPECT_LE(off.past, .0005) << name;
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}
TEST_F(Sheets, HaveTheShadowsThatAMeshHas) {
  const std::vector<Bar> column{{{.6, 0, 1.2}, {.25, 3, .25}}};
  like_a_mesh({.bars = column}, "column", .3, .004);
  like_a_mesh({.lamps = {{{.5, .6, 0}, 4, .3}}, .bars = column}, "wide lamp", .4, .004);
  like_a_mesh({.bars = column, .turn = .9}, "turned", .3, .004);
  like_a_mesh({.lamps = {{{.5, .6, 0}, 3}, {{-.3, -.8, 0}, 2, .05}}, .bars = column}, "two lamps", .4, .006);
  EXPECT_TRUE(tk::noErrors(*dev));
}
// What is thinner than the tiles whose corners are asked: threads, and a net that a corner sees as an even grey.
TEST_F(Sheets, LoseNothingThin) {
  std::vector<Bar> threads, net;
  for (int k = 0; k < 5; ++k) threads.push_back({{-1.5 + .6 * k, 0, .5}, {.004 * (k + 1), 3, .004}});
  for (int k = 0; k < 30; ++k) net.push_back({{-1.5 + .1 * k, 0, .4}, {.02, 2, .01}});
  like_a_mesh({.bars = threads}, "threads", .3, .006);
  like_a_mesh({.bars = net}, "net", .8, .02);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The corners stand on the frame, so a camera that moves takes them across the card: the shadow must stay where it lies.
TEST_F(Sheets, StayStillUnderACameraThatMoves) {
  const std::vector<Bar> column{{{.6, 0, 1.2}, {.25, 3, .25}}};
  for (const double wide : {.0093, .12}) {
    double most = 0;
    for (int k = 0; k < 8; ++k) {
      Shot s{.lamps = {{{.5, .6, 0}, 4, wide}}, .bars = column, .turn = .5};
      s.eye[0] = .037 * k, s.eye[1] = .013 * k;
      const std::string name = (wide > .1 ? "wide-" : "sharp-") + std::to_string(k);
      most = std::max(most, broad(draw(s, Room::Card, true, name + "-card"), draw(s, Room::Mesh, true, name + "-mesh")));
    }
    std::printf("[sheets] moving, a lamp %.4f wide: %.2f codes at most over 9 x 9 pixels\n", wide, most);
    EXPECT_LE(most, 3) << wide;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::shadows::test
