// Cards that stand in the scene's light, read as pictures (shaders/view3d/sheet.slang): under lamps whose shadows cross them they show
// what a mesh in their place shows, and where no shadow falls what they show drawn path by path.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <numbers>
#include <ranges>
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
  double lean = 0;  // about z, in radians
  D3 goes{};        // within the frame
  double sends = 0;  // light of its own
};
struct Shot {
  std::vector<Lamp> lamps{{{.5, .6, 0}}};
  std::vector<Bar> bars;
  double turn = 0;               // of the card, about y
  D3 colour{.8, .55, .3};        // encoded
  double opacity = 1;
  D3 behind{.05, .06, .09};
  D3 eye{0, 0, 9};
  D3 at{}, goes{}, eye_goes{};   // the card's place; and how far it and the camera go within the frame
  double turns = 0;              // and by how much the card, about y
  bool moves() const { return goes != D3{} || eye_goes != D3{} || turns != 0 || std::ranges::any_of(bars, [](const Bar& b) { return b.goes != D3{}; }); }
  // As it stands after `t` of the frame.
  Shot after(double t) const {
    Shot o = *this;
    const auto go = [t](D3& at, D3& by) { for (int a = 0; a < 3; ++a) at[a] += t * by[a], by[a] = 0; };
    go(o.at, o.goes), go(o.eye, o.eye_goes), o.turn += t * turns, o.turns = 0;
    for (Bar& b : o.bars) go(b.at, b.goes);
    return o;
  }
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
    const U whole = frames(1);
    const Shot end = s.after(1);
    place(camera(), s.eye, end.eye, whole);
    for (const Lamp& l : s.lamps) {
      const U n = light();
      pkg->composition->nodes[n]->kind.AsLight()->casts_shadows = l.casts;
      base(n, P::Illuminance, constant({l.lux}));
      const auto q = turned(-l.turn[0], l.turn[1]);
      base(n, P::Rotation, constant({q[0], q[1], q[2], q[3]}));
      pkg->composition->nodes[n]->kind.AsLight()->angular_size = l.size;
    }
    for (std::size_t k = 0; k < s.bars.size(); ++k) box(s.bars[k], end.bars[k].at, whole);
    const auto q = turned(0, s.turn), last = turned(0, end.turn);
    const auto stand = [&](U n) {
      place(n, s.at, end.at, whole), base(n, P::Rotation, constant({q[0], q[1], q[2], q[3]}));
      if (s.turns != 0) tween(n, P::Rotation, whole, constant({q[0], q[1], q[2], q[3]}), constant({last[0], last[1], last[2], last[3]}));
    };
    const std::vector<double> colour(s.colour.begin(), s.colour.end());
    if (sheet == Card) {
      const U n = path(0, eval::test::unit_square(), S::FillRule::NonZero, S::Embedding::PlanarInWorld);
      pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
      base(n, P::FillColor, constant({s.colour[0], s.colour[1], s.colour[2]})), base(n, P::StrokeOpacity, constant({0}));
      base(n, P::FillOpacity, constant({s.opacity}));
      stand(n), base(n, P::Scale, constant({4, 2.5, 1}));
    } else if (sheet == Mesh) {
      const U n = solid({-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, {0, 1, 2, 0, 2, 3}, false);
      base(n, P::BaseColor, constant({decoded(s.colour[0]), decoded(s.colour[1]), decoded(s.colour[2])}));
      base(n, P::Roughness, constant({1})), base(n, P::Metalness, constant({0})), base(n, P::Specular, constant({0}));  // a card's light is diffuse alone
      if (s.opacity < 1) base(n, P::Opacity, constant({s.opacity}));
      stand(n), base(n, P::Scale, constant({4, 2.5, 1}));
    }
    t().root = whole;
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }

 private:
  void place(U n, const D3& at, const D3& to, U whole) {
    base(n, P::Translation, constant({at[0], at[1], at[2]}));
    if (to != at) tween(n, P::Translation, whole, constant({at[0], at[1], at[2]}), constant({to[0], to[1], to[2]}));
  }
  U solid(const std::vector<double>& p, const std::vector<U>& t, bool casts) {
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data(p, t)));
    S::SurfaceT s;
    s.source.Set(std::move(m)), s.double_sided = true, s.casts_shadows = casts;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    return add(std::move(k), 0, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
  }
  void box(const Bar& b, const D3& to, U whole) {
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? 1 : -1);
    const U n = solid(p, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5}, true);
    place(n, b.at, to, whole), base(n, P::Scale, constant({b.half[0], b.half[1], b.half[2]}));
    if (b.lean != 0) base(n, P::Rotation, constant({0, 0, std::sin(b.lean / 2), std::cos(b.lean / 2)}));
    base(n, P::BaseColor, constant({.4, .4, .4}));
    if (b.sends > 0) base(n, P::Emission, constant({b.sends, b.sends, b.sends}));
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
    if (s.moves()) ask.steps = 8, ask.film = true, ask.angle = 360;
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
  // `past`: the most pixels that may be off by more than 12 codes, where the mesh's own rays are few. Its soft edges are the coarser of the
  // two, and what is rough reflects other colours a little more strongly than what is flat paint: exact() is what holds a card to the truth.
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
  // The codes of one row of the picture as they must be, and none where a bar stands before the card: of a card that faces the camera under
  // one lamp, behind bars that go past the picture above and below. Each pixel takes the lamp's light by the part of its disc that the
  // bars leave, over the pixel; what light looks like comes from pictures of the card without bars, under a lamp of so much of its light.
  std::vector<double> exact(const Shot& s, U row) {
    const Lamp& l = s.lamps.at(0);
    std::vector<std::vector<int>> look(kLooks + 1);
    for (U k = 0; k <= kLooks; ++k) {
      Shot part = s;
      part.bars.clear(), part.lamps[0].lux = std::max(l.lux * look_at(k), 1e-6), part.lamps[0].casts = false;
      const auto got = draw(part, Room::Card, true, "look");
      for (U x = 0; x < kWide && !got.empty(); ++x) look[k].push_back(got[(std::size_t(row) * kWide + x) * 4 + 1]);
    }
    std::vector<double> out(kWide, -1);
    if (look[0].empty()) return out;
    const auto q = turned(-l.turn[0], l.turn[1]);
    const auto spun = [&](D3 v) {  // by q
      const D3 u{q[0], q[1], q[2]}, c{u[1] * v[2] - u[2] * v[1] + q[3] * v[0], u[2] * v[0] - u[0] * v[2] + q[3] * v[1], u[0] * v[1] - u[1] * v[0] + q[3] * v[2]};
      return D3{v[0] + 2 * (u[1] * c[2] - u[2] * c[1]), v[1] + 2 * (u[2] * c[0] - u[0] * c[2]), v[2] + 2 * (u[0] * c[1] - u[1] * c[0])};
    };
    const D3 to = spun({0, 0, 1}), across = spun({1, 0, 0}), up = spun({0, 1, 0});
    std::vector<double> slopes;  // how far to the side a ray goes for each unit towards the camera
    constexpr int kDisc = 48, kPixel = 16;
    for (int i = 0; i < kDisc; ++i)
      for (int j = 0; j < kDisc; ++j) {
        const double a = (i + .5) / kDisc * 2 - 1, b = (j + .5) / kDisc * 2 - 1, r = std::tan(l.size / 2);
        if (a * a + b * b < 1) slopes.push_back((to[0] + r * (a * across[0] + b * up[0])) / (to[2] + r * (a * across[2] + b * up[2])));
      }
    const double unit = kHigh / (2 * s.eye[2] * std::tan(std::numbers::pi / 8));  // pixels of one at the card
    const auto hidden = [&](double px) {
      return std::ranges::any_of(s.bars, [&](const Bar& b) {
        for (const double z : {b.at[2] - b.half[2], b.at[2] + b.half[2]})
          if (const double at = (px - kWide / 2.) / unit * (s.eye[2] - z) / s.eye[2] + s.eye[0], edge = 1.5 / unit; std::abs(at - b.at[0]) < b.half[0] + edge) return true;
        return false;
      });
    };
    for (U x = 0; x < kWide; ++x) {
      if (hidden(x + .5)) continue;
      std::size_t left = 0;
      for (int k = 0; k < kPixel; ++k) {
        const double at = (x + (k + .5) / kPixel - kWide / 2.) / unit + s.eye[0];
        for (const double w : slopes)
          left += std::ranges::none_of(s.bars, [&](const Bar& b) {
            const double u = at + w * (b.at[2] - b.half[2]) - b.at[0], v = at + w * (b.at[2] + b.half[2]) - b.at[0];
            return std::min(u, v) < b.half[0] && std::max(u, v) > -b.half[0];
          });
      }
      const double share = double(left) / double(slopes.size() * kPixel), k = std::pow(share, .5) * kLooks;
      const U low = std::min(U(k), kLooks - 1);
      const double part = (share - look_at(low)) / (look_at(low + 1) - look_at(low));
      out[x] = look[low][x] + part * (look[low + 1][x] - look[low][x]);
    }
    return out;
  }
  static constexpr U kLooks = 12;
  static double look_at(U k) { return double(k) / kLooks * k / kLooks; }  // closer together where little light shows most
  // One pixel of a sharp edge that has 16 rays, and the last of a wide lamp's light before all of it is gone, are 35 codes: 4 over nine.
  // Prints how far a row is from the exact one, and holds it to `mean` and, over nine pixels beside each other, to `broad` codes.
  void as_exact(const Shot& s, const std::string& name, const std::vector<double>& want, double mean, double broad) {
    constexpr U kRow = kHigh / 2;
    const auto got = draw(s, Room::Card, true, name + "-card");
    ASSERT_FALSE(got.empty());
    double sum = 0, most = 0, wide = 0;
    U n = 0;
    std::vector<double> off(kWide, 0);
    for (U x = 0; x < kWide; ++x)
      if (want[x] >= 0) off[x] = got[(std::size_t(kRow) * kWide + x) * 4 + 1] - want[x], sum += std::abs(off[x]), most = std::max(most, std::abs(off[x])), ++n;
    for (U x = 4; x + 4 < kWide; ++x) {
      double nine = 0;
      for (U u = x - 4; u <= x + 4; ++u) nine += off[u];
      wide = std::max(wide, std::abs(nine) / 9);
    }
    std::printf("[sheets] %s against the exact row: %.1f codes at most, %.3f in the mean, %.2f at most over nine pixels\n", name.c_str(), most, sum / n, wide);
    EXPECT_LE(sum / n, mean) << name;
    EXPECT_LE(wide, broad) << name;
  }
  // In a frame in which something moves the card's light is averaged before it is looked at, as the solids' is. So it shows what a mesh in its
  // place shows (`mean`, `past`); and what so many sharp frames show in the mean, but for what the look makes of the difference: half a shadow
  // keeps more of its colour, by up to 20 codes.
  void as_many(const Shot& s, const std::string& name, double mean, double past) {
    constexpr U kMany = 48;
    const auto got = draw(s, Room::Card, true, name + "-blurred");
    const Apart solid = apart(got, draw(s, Room::Mesh, true, name + "-mesh"));
    std::vector<double> sum(got.size());
    for (U k = 0; k < kMany; ++k) {
      const auto one = draw(s.after((k + .5) / kMany), Room::Card, true, "one");
      ASSERT_EQ(one.size(), got.size());
      for (std::size_t i = 0; i < one.size(); ++i) sum[i] += decoded(one[i] / 255.) / kMany;
    }
    std::vector<std::uint8_t> want(sum.size());
    std::ranges::transform(sum, want.begin(), [](double v) { return std::uint8_t(std::lround(255 * std::clamp(v <= .0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - .055, 0., 1.))); });
    if (const char* keep = std::getenv("PLD_KEEP"))
      if (std::FILE* f = std::fopen((std::string(keep) + "/" + name + "-many.rgba").c_str(), "wb")) std::fwrite(want.data(), 1, want.size(), f), std::fclose(f);
    const Apart off = apart(got, want);
    std::printf("[sheets] %s against a mesh: %d codes at most, %.3f in the mean, %.3f%% of the pixels past 12; against %u sharp frames: %d, %.3f, %.3f%%\n", name.c_str(), solid.most, solid.mean, 100 * solid.past,
                kMany, off.most, off.mean, 100 * off.past);
    EXPECT_LE(solid.mean, mean) << name;
    EXPECT_LE(solid.past, past) << name;
    EXPECT_LE(off.mean, .9) << name;
    EXPECT_LE(off.past, .06) << name;
  }
  void as_exact(const Shot& s, const std::string& name, double mean, double broad) { as_exact(s, name, exact(s, kHigh / 2), mean, broad); }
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
  like_a_mesh({.bars = column}, "column", 1, .008);
  like_a_mesh({.lamps = {{{.5, .6, 0}, 4, .3}}, .bars = column}, "wide lamp", 1.2, .012);
  like_a_mesh({.bars = column, .turn = .9}, "turned", 1, .006);
  like_a_mesh({.lamps = {{{.5, .6, 0}, 3}, {{-.3, -.8, 0}, 2, .05}}, .bars = column}, "two lamps", 1.2, .01);
  EXPECT_TRUE(tk::noErrors(*dev));
}
// The corners stand on the frame, so a camera that moves takes them across the card: the shadow must stay where it lies.
TEST_F(Sheets, StayStillUnderACameraThatMoves) {
  const std::vector<Bar> column{{{.6, 0, 1.2}, {.25, 9, .25}}};
  for (const double wide : {.0093, .12})
    for (int k = 0; k < 8; ++k) {
      Shot s{.lamps = {{{.5, .6, 0}, 4, wide}}, .bars = column};
      s.eye[0] = .037 * k, s.eye[1] = .013 * k;
      as_exact(s, (wide > .1 ? "wide-" : "sharp-") + std::to_string(k), .5, 4);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}
TEST_F(Sheets, HaveTheExactShadow) {
  const std::vector<Bar> column{{{.6, 0, 1.2}, {.25, 9, .25}}};
  for (const double wide : {.0093, .05, .3}) as_exact({.lamps = {{{.5, .6, 0}, 4, wide}}, .bars = column}, "column " + std::to_string(wide), .5, 4);
  // Threads from under a third of a pixel's width, and a net of them that a tile's corners see as an even grey.
  std::vector<Bar> threads, net;
  for (int k = 0; k < 5; ++k) threads.push_back({{-1.5 + .6 * k, 0, .5}, {.004 * (k + 1), 9, .004}});
  for (int k = 0; k < 30; ++k) net.push_back({{-1.5 + .1 * k, 0, .4}, {.02, 9, .01}});
  as_exact({.bars = threads}, "threads", .5, 1.5);
  as_exact({.bars = net}, "net", 1.5, 3);
  EXPECT_TRUE(tk::noErrors(*dev));
}
// Over a shutter the light is asked where each thing is at eight moments of it.
struct Moving { std::string name; Shot shot; };
std::vector<Moving> moving() {
  const std::vector<Bar> column{{{.6, 0, 1.2}, {.25, 9, .25}}};
  // A ball's worth of a thing beside it all that moves, so that the shadow on the card rests: nothing of it may change.
  std::vector<Bar> beside = column, goes = column, thin = column, window;
  beside.push_back({{-3.2, 1.8, .3}, {.1, .1, .1}, 0, {.3, 0, 0}});
  goes[0].goes = {.4, 0, 0};
  // A narrow figure that crosses the column's shadow between the two views, and meets it.
  thin.push_back({{-1.6, 0, .35}, {.03, .8, .03}, 0, {1.6, 0, 0}});
  // Through paper of half the opacity shows what is ten times as bright as white: no other picture than before anything moved.
  window = {beside.back(), {{-.9, .3, -1}, {.6, .9, .05}, 0, {}, 10}};
  return {{"beside", {.bars = beside}},
          {"window", {.bars = window, .opacity = .5}},
          {"column", {.bars = goes}},
          {"columnWide", {.lamps = {{{.5, .6, 0}, 4, .12}}, .bars = goes}},
          {"card", {.bars = column, .goes = {.4, .1, 0}}},
          {"cardNearer", {.bars = column, .goes = {0, 0, .5}}},
          {"cardTurns", {.bars = column, .turn = .5, .turns = .3}},
          {"camera", {.bars = column, .eye_goes = {.3, 0, 0}}},
          {"figure", {.bars = thin}},
          {"seeThrough", {.bars = goes, .opacity = .6}}};
}
class SheetsThatMove : public Sheets, public testing::WithParamInterface<Moving> {};
TEST_P(SheetsThatMove, AreTheMeanOfWhatIsSeen) {
  // A solid's light goes along with it, and so do the shadows on it: one that slides under a column smears its shadow, which on a card stays
  // where it is, as in the sharp frames.
  const bool slides = GetParam().name == "card";
  as_many(GetParam().shot, GetParam().name, slides ? 3 : 1, slides ? .06 : .009);
  EXPECT_TRUE(tk::noErrors(*dev));
}
INSTANTIATE_TEST_SUITE_P(Shots, SheetsThatMove, testing::ValuesIn(moving()), [](const auto& i) { return i.param.name; });
// Threads that lean every way: none of them is lost, wherever a lattice of rays has its wide strips.
TEST_F(Sheets, LoseNoThread) {
  for (const double wide : {.012, .024}) {
    int k = 0;
    for (const double lean : {.13, .32, .5, .7, .96, 1.25}) {
      const Bar thread{{-.6, 0, .5}, {wide / 2, 9, .004}, lean};
      Shot s{.bars = {thread}}, bare;
      const auto with = draw(s, Room::Card, true, "lean-" + std::to_string(k++)), without = draw(bare, Room::Card, true, "lean-bare"), none = draw(s, Room::None, true, "lean-none");
      ASSERT_FALSE(with.empty() || without.empty() || none.empty());
      // Of the rows that its shadow crosses, those in which something is darker by a tenth of what so wide a thread takes.
      int rows = 0, dark = 0;
      for (U y = 60; y < 210; ++y) {
        // Where it lies: off its thread, in the middle of the picture at 218, by 14 to the left and 10 down. Not where it leaves the card.
        const double lies = 218 - 14.4 + (double(y) - kHigh / 2. - 10.2) * std::tan(lean);
        if (lies < 106 || lies > 374) continue;
        int most = 0;
        for (U x = 100; x < 380; ++x) {
          const std::size_t p = (std::size_t(y) * kWide + x) * 4 + 1;
          bool clear = true;  // no thread itself about it
          for (int d = -4; d <= 4; ++d) clear = clear && std::abs(int(none[p + 4 * d]) - int(none[(std::size_t(y) * kWide + 100) * 4 + 1])) < 3;
          if (clear) most = std::max(most, int(without[p]) - int(with[p]));
        }
        ++rows, dark += most >= int(20 * wide / .024);
      }
      std::printf("[sheets] a thread %.3f wide that leans by %.2f: its shadow in %d of %d rows\n", wide, lean, dark, rows);
      EXPECT_GE(dark, rows * 97 / 100) << wide << " " << lean;
    }
  }
}

}  // namespace
}  // namespace palladion::render::shadows::test
