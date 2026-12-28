// Cards that stand in the scene's light, read as pictures (shaders/view3d/sheet.slang): under lamps whose shadows cross them they show
// what a mesh in their place shows, and where no shadow falls what they show drawn path by path.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <numbers>
#include <ostream>
#include <ranges>
#include <set>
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
  D3 turns{};                    // and by how much it turns within the frame
};
struct Bar {
  D3 at, half;
  double lean = 0;  // about z, in radians
  D3 goes{};        // within the frame
  double sends = 0;  // light of its own
};
// A bar drawn on a board of its own, or a mesh in its place: `far` metres from the picture's middle towards the first lamp, so that its shadow falls
// there and itself is seen in no picture.
struct Drawn {
  enum As { Nothing, Lit, Ink, Mesh } as = Nothing;
  S::CardShadow word = S::CardShadow::ByLight;
  double far = 7, opacity = 1, turn = .3;  // the last about y
  D3 goes{};
  double turns = 0;
  bool net = false;  // drawn as lines, a quarter of what the bar covers; and the mesh lets by as much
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
  bool notes = false;            // before its right side, turned as it is, a smaller card in the same light and one of ink
  bool ink = false;  // the one of them alone that is ink
  double glare = 0;              // of the finish
  Drawn drawn{};
  S::CardShadow word = S::CardShadow::ByLight;  // of the card's own shadow
  bool beside = false;           // in the card's plane, over its right side and past it, another in the same light
  D3 off{};                      // where in the world all of it stands
  double on = 0;                 // so many metres further the card goes on to its left, and its middle lies half of that away
  bool moves() const {
    return drawn.goes != D3{} || drawn.turns != 0 || goes != D3{} || eye_goes != D3{} || turns != 0 || std::ranges::any_of(bars, [](const Bar& b) { return b.goes != D3{}; }) || std::ranges::any_of(lamps, [](const Lamp& l) { return l.turns != D3{}; });
  }
  // As it stands after `t` of the frame.
  Shot after(double t) const {
    Shot o = *this;
    const auto go = [t](D3& at, D3& by) { for (int a = 0; a < 3; ++a) at[a] += t * by[a], by[a] = 0; };
    go(o.at, o.goes), go(o.eye, o.eye_goes), o.turn += t * turns, o.turns = 0;
    for (Bar& b : o.bars) go(b.at, b.goes);
    for (Lamp& l : o.lamps) go(l.turn, l.turns);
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
  // Towards where a lamp's light comes from.
  static D3 towards(const Lamp& l) {
    const auto q = turned(-l.turn[0], l.turn[1]);
    return {2 * (q[0] * q[2] + q[3] * q[1]), 2 * (q[1] * q[2] - q[3] * q[0]), 1 - 2 * (q[0] * q[0] + q[1] * q[1])};
  }
  std::shared_ptr<const scene::OpenedScene> open(const Shot& s, Sheet sheet) {
    pkg->composition->background = std::make_unique<S::Vec3>(s.behind[0], s.behind[1], s.behind[2]);
    const U whole = frames(1);
    const Shot end = s.after(1);
    off = s.off;
    place(camera(), s.eye, end.eye, whole);
    for (std::size_t k = 0; k < s.lamps.size(); ++k) {
      const Lamp& l = s.lamps[k];
      const U n = light();
      pkg->composition->nodes[n]->kind.AsLight()->casts_shadows = l.casts;
      base(n, P::Illuminance, constant({l.lux}));
      const auto q = turned(-l.turn[0], l.turn[1]);
      base(n, P::Rotation, constant({q[0], q[1], q[2], q[3]}));
      if (l.turns != D3{}) {
        const auto to = turned(-end.lamps[k].turn[0], end.lamps[k].turn[1]);
        tween(n, P::Rotation, whole, constant({q[0], q[1], q[2], q[3]}), constant({to[0], to[1], to[2], to[3]}));
      }
      pkg->composition->nodes[n]->kind.AsLight()->angular_size = l.size;
    }
    for (std::size_t k = 0; k < s.bars.size(); ++k) box(s.bars[k], end.bars[k].at, whole);
    const auto q = turned(0, s.turn), last = turned(0, end.turn);
    const auto turn = [&](U n) {
      base(n, P::Rotation, constant({q[0], q[1], q[2], q[3]}));
      if (s.turns != 0) tween(n, P::Rotation, whole, constant({q[0], q[1], q[2], q[3]}), constant({last[0], last[1], last[2], last[3]}));
    };
    const auto stand = [&](U n) { place(n, s.at, end.at, whole), turn(n); };
    const std::vector<double> colour(s.colour.begin(), s.colour.end());
    if (sheet == Card) {
      const U n = path(0, eval::test::unit_square(), S::FillRule::NonZero, S::Embedding::PlanarInWorld);
      pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
      base(n, P::FillColor, constant({s.colour[0], s.colour[1], s.colour[2]})), base(n, P::StrokeOpacity, constant({0}));
      base(n, P::FillOpacity, constant({s.opacity}));
      const auto middle = [&](const Shot& of) { return D3{of.at[0] - s.on / 2 * std::cos(of.turn), of.at[1], of.at[2] + s.on / 2 * std::sin(of.turn)}; };
      place(n, middle(s), middle(end), whole), turn(n), base(n, P::Scale, constant({4 + s.on / 2, 2.5, 1}));
      pkg->composition->nodes[n]->card_shadow = s.word;
      if (s.beside) {
        const U m = path(0, eval::test::unit_square(), S::FillRule::NonZero, S::Embedding::PlanarInWorld);
        pkg->composition->nodes[m]->domain = S::RadiometricDomain::SceneReferred, pkg->composition->nodes[m]->card_shadow = s.word;
        base(m, P::FillColor, constant({.3, .6, .5})), base(m, P::FillOpacity, constant({1})), base(m, P::StrokeOpacity, constant({0}));
        const auto by = [](const Shot& at) { return D3{at.at[0] + 3.3 * std::cos(at.turn), at.at[1] + .7, at.at[2] - 3.3 * std::sin(at.turn)}; };
        place(m, by(s), by(end), whole), turn(m), base(m, P::Scale, constant({1.5, 1, 1}));
      }
    } else if (sheet == Mesh) {
      const U n = solid({-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, {0, 1, 2, 0, 2, 3}, false);
      base(n, P::BaseColor, constant({decoded(s.colour[0]), decoded(s.colour[1]), decoded(s.colour[2])}));
      base(n, P::Roughness, constant({1})), base(n, P::Metalness, constant({0})), base(n, P::Specular, constant({0}));  // a card's light is diffuse alone
      if (s.opacity < 1) base(n, P::Opacity, constant({s.opacity}));
      stand(n), base(n, P::Scale, constant({4, 2.5, 1}));
    }
    for (const bool ink : {false, true}) {
      if (!s.notes && !(s.ink && ink)) continue;
      const U n = path(0, eval::test::unit_square(), S::FillRule::NonZero, S::Embedding::PlanarInWorld);
      pkg->composition->nodes[n]->domain = ink ? S::RadiometricDomain::DisplayReferred : S::RadiometricDomain::SceneReferred;
      base(n, P::FillColor, constant({.3, .6, .5})), base(n, P::FillOpacity, constant({1})), base(n, P::StrokeOpacity, constant({0}));
      base(n, P::Translation, constant({ink ? 2.3 : 1.2, 1.4, 1})), base(n, P::Scale, constant({.4, .3, 1}));
      turn(n);
    }
    if (s.drawn.as != Drawn::Nothing) draw(s, whole);
    if (s.glare > 0) base(picture_finish(), P::Glare, constant({s.glare}));
    t().root = whole;
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }

 private:
  D3 off{};
  void place(U n, D3 at, D3 to, U whole) {
    for (int a = 0; a < 3; ++a) at[a] += off[a], to[a] += off[a];
    base(n, P::Translation, constant({at[0], at[1], at[2]}));
    if (to != at) tween(n, P::Translation, whole, constant({at[0], at[1], at[2]}), constant({to[0], to[1], to[2]}));
  }
  // The bar lies aside of its board's middle.
  void draw(const Shot& s, U whole) {
    const Drawn& d = s.drawn;
    const bool mesh = d.as == Drawn::Mesh;
    const U board = mesh ? group() : group(0, S::Embedding::PlanarInWorld, d.as == Drawn::Lit ? S::RadiometricDomain::SceneReferred : S::RadiometricDomain::DisplayReferred);
    pkg->composition->nodes[board]->card_shadow = d.word;
    constexpr std::array<double, 2> kAside{.7, -.3}, kHalf{.25, .9};
    const auto stands = [&](const Shot& of) {
      const D3 to = towards(s.lamps.at(0));
      return D3{d.far * to[0] - kAside[0] * std::cos(d.turn), d.far * to[1] - kAside[1], d.far * to[2] + kAside[0] * std::sin(d.turn)};
    };
    const D3 at = stands(s);
    place(board, at, {at[0] + d.goes[0], at[1] + d.goes[1], at[2] + d.goes[2]}, whole);
    const auto q = turned(0, d.turn), last = turned(0, d.turn + d.turns);
    base(board, P::Rotation, constant({q[0], q[1], q[2], q[3]}));
    if (d.turns != 0) tween(board, P::Rotation, whole, constant({q[0], q[1], q[2], q[3]}), constant({last[0], last[1], last[2], last[3]}));
    U bar = 0;
    if (mesh) {
      const double x0 = kAside[0] - kHalf[0], x1 = kAside[0] + kHalf[0], y0 = kAside[1] - kHalf[1], y1 = kAside[1] + kHalf[1];
      bar = solid({x0, y0, 0, x1, y0, 0, x1, y1, 0, x0, y1, 0}, {0, 1, 2, 0, 2, 3}, true, board);  // about the board's origin, as what turns goes by that
      base(bar, P::BaseColor, constant({.4, .4, .4}));
      if (d.opacity < 1 || d.net) base(bar, P::Opacity, constant({d.net ? .25 * d.opacity : d.opacity}));
    } else {
      auto drawing = eval::test::unit_square();
      if (d.net) {  // .002 wide, at 256 texels a metre
        std::vector<S::PathVerb> verbs;
        std::vector<double> points;
        constexpr int kLines = 225;
        for (int k = 0; k < kLines; ++k) {
          using V = S::PathVerb;
          verbs.insert(verbs.end(), {V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close});
          const double y = -1 + (2. * k + .75) / kLines, to = y + .5 / kLines;
          points.insert(points.end(), {-1, y, 1, y, 1, to, -1, to});
        }
        drawing = eval::test::path_data(verbs, points);
      }
      bar = path(board, drawing);
      base(bar, P::FillColor, constant({.665, .665, .665})), base(bar, P::FillOpacity, constant({d.opacity})), base(bar, P::StrokeOpacity, constant({0}));
    }
    if (!mesh) base(bar, P::Translation, constant({kAside[0], kAside[1], 0})), base(bar, P::Scale, constant({kHalf[0], kHalf[1], 1}));
  }
  U solid(const std::vector<double>& p, const std::vector<U>& t, bool casts, U parent = 0) {
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data(p, t)));
    S::SurfaceT s;
    s.source.Set(std::move(m)), s.double_sided = true, s.casts_shadows = casts;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    return add(std::move(k), parent, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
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
  void TearDown() override {
    if (!dev) return;
    std::set<std::string> said;
    for (const auto& wrong : dev->errors(0).incidents)
      if (said.insert(wrong.text).second) std::printf("[sheets] %s\n", wrong.text.c_str());
    tk::drain(dev);
  }
  std::vector<std::uint8_t> draw(const Shot& s, Room::Sheet sheet, bool pictures, const std::string& name) {
    std::vector<std::uint8_t> out;
    const auto scene = Room().open(s, sheet);
    if (!scene) return out;
    sky::test::FramesAsk ask{kWide * finer, kHigh * finer, 1};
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
    EXPECT_LE(off.mean, 1) << name;
    EXPECT_LE(off.past, .06) << name;
  }
  void as_exact(const Shot& s, const std::string& name, double mean, double broad) { as_exact(s, name, exact(s, kHigh / 2), mean, broad); }
  // The mean of so many sharp frames of it, as light, three numbers a pixel.
  std::vector<double> many(const Shot& s, U count) {
    std::vector<double> sum(std::size_t(kWide) * kHigh * 3);
    for (U k = 0; k < count; ++k) {
      const auto one = as_light(draw(s.after((k + .5) / count), Room::Card, true, "one"));
      for (std::size_t i = 0; i < one.size(); ++i) sum[i] += one[i] / count;
    }
    return sum;
  }
  static std::vector<double> as_light(const std::vector<std::uint8_t>& rgba) {
    std::vector<double> out;
    for (std::size_t i = 0; i < rgba.size(); ++i)
      if (i % 4 != 3) out.push_back(decoded(rgba[i] / 255.));
    return out;
  }
  U finer = 1;  // than kWide by kHigh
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
          {"cameraTurned", {.bars = column, .turn = .5, .eye_goes = {.3, .1, -.3}}},
          {"cameraPast", {.bars = column, .eye = {3.6, 0, 6}, .eye_goes = {-.8, 0, 0}}},
          {"figure", {.bars = thin}},
          {"seeThrough", {.bars = goes, .opacity = .6}}};
}
class SheetsThatMove : public Sheets, public testing::WithParamInterface<Moving> {};
TEST_P(SheetsThatMove, AreTheMeanOfWhatIsSeen) {
  // A solid's light goes along with it, and so do the shadows on it: one that slides under a column smears its shadow, which on a card stays
  // where it is, as in the sharp frames.
  const bool slides = GetParam().name == "card";
  as_many(GetParam().shot, GetParam().name, slides ? 3 : 1.1, slides ? .06 : .009);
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
// Cards at an angle, or whose drawing changes, are drawn for the frame, those of one sort by one node: several of them, and one of ink
// among them, have each its own picture and its own light.
TEST_F(Sheets, MayBeSeveralThatAreDrawnForTheFrame) {
  const std::vector<Bar> column{{{.6, 0, 1.2}, {.25, 9, .25}}};
  like_a_mesh({.bars = column, .turn = .9, .notes = true}, "notes", 1, .006);
  as_many({.bars = column, .turn = .5, .turns = .3, .notes = true}, "notes-turn", 1, .009);
  EXPECT_TRUE(tk::noErrors(*dev));
}
// One that has gone out of the picture leaves the others as they are.
TEST_F(Sheets, MayAllBeOutOfThePicture) {
  for (const D3 goes : {D3{}, D3{0, .2, 0}}) {
    const Shot s{.at = {60, 0, 0}, .goes = goes, .ink = true};
    const auto with = draw(s, Room::Card, true, "gone"), without = draw(s, Room::None, true, "none");
    ASSERT_FALSE(with.empty() || without.empty());
    EXPECT_LE(apart(with, without).most, 1);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}
// Which pixels ask for themselves is found by many threads at once, and their order is no part of the picture.
TEST_F(Sheets, AreTheSameEachTime) {
  std::vector<Bar> net;
  for (int k = 0; k < 30; ++k) net.push_back({{-1.5 + .1 * k, 0, .4}, {.02, 9, .01}, .2});
  for (const bool moves : {false, true}) {
    const Shot s{.bars = net, .goes = {0, moves ? .2 : 0, 0}};
    const auto first = draw(s, Room::Card, true, moves ? "again-moves" : "again");
    ASSERT_FALSE(first.empty());
    for (int k = 0; k < 6; ++k) {
      const Apart off = apart(draw(s, Room::Card, true, "one"), first);
      EXPECT_EQ(off.most, 0) << (moves ? "blurred, " : "sharp, ") << k << ": " << 100 * off.mean;
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}
// A lamp that swings over the card in the frame shines on it from where it is at each moment, as strongly as at the middle.
TEST_F(Sheets, AreLitFromWhereTheLampIsThen) {
  const Shot s{.lamps = {{{0, -1.3, 0}, 4, .0093, true, {0, 2.6, 0}}}, .bars = {{{3, 1.9, .5}, {.1, .1, .1}, 0, {.3, 0, 0}}}};  // with only a lamp that moves a frame is one picture in the mean light
  const auto got = as_light(draw(s, Room::Card, true, "swing")), want = many(s, 48);
  ASSERT_EQ(got.size(), want.size());
  double a = 0, b = 0;
  for (U y = 100; y < 170; ++y)
    for (U x = 150; x < 330; ++x) a += got[3 * (y * kWide + x) + 1], b += want[3 * (y * kWide + x) + 1];
  std::printf("[sheets] under a lamp that swings: %.3f of the light of sharp frames\n", a / b);
  EXPECT_NEAR(a / b, 1, .05);
  EXPECT_TRUE(tk::noErrors(*dev));
}
// Of a card that goes by fast the trail reaches as far as the card itself does, before the first moment's middle and after the last's, and
// is lit there as it is by a lamp that casts no shadows, whose light no place is asked for.
TEST_F(Sheets, AreLitAtTheEndsOfTheirTrail) {
  Shot s{.lamps = {{{.2, .3, 0}, 2, .0093}}, .colour = {.95, .95, .95}, .behind = {0, 0, 0}, .eye = {0, 0, 20}, .at = {-9, 0, 0}, .goes = {18, 0, 0}};
  // The first and the last pixel of the middle row that something is seen in.
  const auto reach = [](const std::vector<std::uint8_t>& rgba) {
    std::array<int, 2> at{int(kWide), -1};
    for (int x = 0; x < int(kWide); ++x)
      if (rgba[(kHigh / 2 * kWide + x) * 4 + 1] > 0) at = {std::min(at[0], x), x};
    return at;
  };
  const auto got = draw(s, Room::Card, true, "trail"), from = draw(s.after(0), Room::Card, true, "trail-from"), to = draw(s.after(1), Room::Card, true, "trail-to");
  s.lamps[0].casts = false;
  const auto clear = draw(s, Room::Card, true, "trail-clear");
  ASSERT_FALSE(got.empty() || from.empty() || to.empty() || clear.empty());
  const Apart off = apart(got, clear);
  const auto lit = reach(got);
  std::printf("[sheets] a fast card's trail from %d to %d, the card from %d to %d: %d codes from one without shadows at most, %.3f in the mean\n", lit[0], lit[1], reach(from)[0], reach(to)[1], off.most, off.mean);
  // It goes 293 pixels, and the first and the last of the shutter's 64 samples are 1/128 of the frame from its ends.
  EXPECT_LE(lit[0], reach(from)[0] + 2);
  EXPECT_GE(lit[1], reach(to)[1] - 2);
  EXPECT_LE(off.most, 2);
  EXPECT_TRUE(tk::noErrors(*dev));
}
// A net's shadow all over a picture of 3840 x 2160 in which something moves: every pixel would ask at every moment, four times as many
// places as there are. Squares of them do, and no frame is refused.
TEST_F(Sheets, HaveRoomForANetOverALargePicture) {
  std::vector<Bar> net;
  for (int k = 0; k < 90; ++k) net.push_back({{-4.5 + .1 * k, 0, .4}, {.02, 9, .01}});
  net.push_back({{1.5, .9, .3}, {.05, .05, .05}, 0, {.2, 0, 0}});  // over it, or its light would be asked for once and not at each moment
  const Shot s{.bars = net, .eye = {0, 0, 5}};
  const auto small = as_light(draw(s, Room::Card, true, "net-small"));
  finer = 8;
  const auto large = draw(s, Room::Card, true, "net-large");
  finer = 1;
  ASSERT_EQ(large.size(), small.size() / 3 * 4 * 64);
  double off = 0, all = 0;
  std::vector<double> mean(small.size());
  for (std::size_t y = 0; y < kHigh * 8; ++y)
    for (std::size_t x = 0; x < kWide * 8; ++x)
      for (std::size_t c = 0; c < 3; ++c) mean[(y / 8 * kWide + x / 8) * 3 + c] += decoded(large[(y * kWide * 8 + x) * 4 + c] / 255.) / 64;
  for (std::size_t i = 0; i < mean.size(); ++i) off += std::abs(mean[i] - small[i]), all += small[i];
  std::printf("[sheets] a net over a picture of %u x %u: %.4f of the light is elsewhere than in a small one\n", kWide * 8, kHigh * 8, off / all);
  EXPECT_LT(off / all, .06);
  EXPECT_TRUE(tk::noErrors(*dev));
}
// The veil of a card in a strong light starts from that light as it is, whether the frame is sharp or not.
TEST_F(Sheets, VeilThePictureByTheirLight) {
  const Shot s{.lamps = {{{.2, .3, 0}, 1500, .0093}}, .behind = {0, 0, 0}, .at = {-7.5, 0, 0}, .goes = {.2, 0, 0}, .glare = .02};
  const auto got = as_light(draw(s, Room::Card, true, "veil")), want = many(s, 8);
  ASSERT_EQ(got.size(), want.size());
  double a = 0, b = 0;
  for (std::size_t y = 0; y < kHigh; ++y)
    for (std::size_t x = 130; x < 230; ++x)
      for (std::size_t c = 0; c < 3; ++c) a += got[3 * (y * kWide + x) + c], b += want[3 * (y * kWide + x) + c];
  std::printf("[sheets] the veil of a card in a strong light: %.3f of that of sharp frames, %.4f a pixel\n", a / b, b / (3 * kHigh * 100));
  EXPECT_GT(b / (3 * kHigh * 100), .002);
  EXPECT_NEAR(a / b, 1, .1);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// ---- What a drawing keeps off (scene::Draw3::unseen) -------------------------------------------------------------------

// On what: a floor, a mesh that stands before it, another card.
// A mesh's opaque triangles are asked by few rays, whose edges on a solid are rougher than a drawing's.
struct Falls { std::string name; Room::Sheet on; Shot shot; double mean = .15, past = .004; };
void PrintTo(const Falls& f, std::ostream* o) { *o << f.name; }
std::vector<Falls> falls() {
  const std::vector<Bar> block{{{0, 0, .8}, {1.2, .9, .25}, .4}};
  std::vector<Falls> out;
  for (const auto& [name, wide] : {std::pair{"Sharp", .0093}, {"Soft", .08}})
    for (const auto& [on, sheet, bars] : {std::tuple{"Floor", Room::Mesh, std::vector<Bar>{}}, {"Mesh", Room::Mesh, block}, {"Card", Room::Card, {}}})
      out.push_back({std::string(name) + on, sheet, {.lamps = {{{.5, .6, 0}, 4, wide}}, .bars = bars}});
  const std::vector<Bar> beside{{{-3.2, 1.8, .3}, {.1, .1, .1}, 0, {.3, 0, 0}}};
  for (const auto& [on, sheet] : {std::pair{"Floor", Room::Mesh}, {"Card", Room::Card}}) {
    Shot s{.lamps = {{{.5, .6, 0}, 4, .02}}};
    s.drawn.goes = {.6, .2, 0};
    out.push_back({std::string("Goes") + on, sheet, s});
    s.drawn.goes = {}, s.drawn.turns = 1.2;
    out.push_back({std::string("Turns") + on, sheet, s});
    s.drawn.turns = 0, s.bars = beside;
    out.push_back({std::string("RestsWhereSomethingMoves") + on, sheet, s});
    s.bars = {}, s.drawn.far = 14;
    out.push_back({std::string("BehindTheCamera") + on, sheet, s});
    s.drawn.far = 7, s.drawn.opacity = .5;
    out.push_back({std::string("HalfSeeThrough") + on, sheet, s, .03, .0005});
    s.drawn.opacity = 1, s.drawn.net = true;
    out.push_back({std::string("Net") + on, sheet, s, .02, .0005});
  }
  return out;
}
class Drawings : public Sheets, public testing::WithParamInterface<Falls> {};
TEST_P(Drawings, ThrowTheShadowOfAMeshInTheirPlace) {
  const Falls& f = GetParam();
  Shot s = f.shot;
  const auto bare = draw(s, f.on, true, f.name + "-bare");
  s.drawn.as = Drawn::Lit;
  const auto card = draw(s, f.on, true, f.name + "-drawn");
  s.drawn.as = Drawn::Mesh;
  const auto mesh = draw(s, f.on, true, f.name + "-mesh");
  const Apart off = apart(card, mesh), none = apart(bare, mesh);
  std::printf("[sheets] %s, drawn: %d codes at most, %.3f in the mean, %.3f%% of the pixels past 12; without its shadow %d, %.3f and %.3f%%\n", f.name.c_str(), off.most, off.mean, 100 * off.past, none.most, none.mean, 100 * none.past);
  EXPECT_LE(off.mean, f.mean);
  EXPECT_LE(off.past, f.past);
  EXPECT_GT(none.mean, 4 * f.mean) << "no shadow falls there to speak of";
  EXPECT_TRUE(tk::noErrors(*dev));
}
// Whoever draws what is flat: "tier0" has no picture of a card, and a map of its cover as well.
TEST_F(Sheets, ThrowTheirShadowUnderTheOldPresetToo) {
  Shot s;
  const auto of = [&](Drawn::As as) { return s.drawn.as = as, draw(s, Room::Mesh, false, "tier0-" + std::to_string(as)); };
  const auto bare = of(Drawn::Nothing), card = of(Drawn::Lit), mesh = of(Drawn::Mesh);
  const Apart off = apart(card, mesh), none = apart(bare, mesh);
  std::printf("[sheets] drawn by tier0: %.3f codes in the mean, and %.3f without its shadow\n", off.mean, none.mean);
  EXPECT_LE(off.mean, .15);
  EXPECT_GT(none.mean, .6);
  EXPECT_TRUE(tk::noErrors(*dev));
}
INSTANTIATE_TEST_SUITE_P(Shots, Drawings, testing::ValuesIn(falls()), [](const auto& i) { return i.param.name; });
TEST_F(Sheets, ThrowAShadowAsTheirAuthorSays) {
  for (const Room::Sheet on : {Room::Mesh, Room::Card}) {
    Shot s;
    const auto bare = draw(s, on, true, "word-bare");
    ASSERT_FALSE(bare.empty());
    const auto with = [&](Drawn::As as, S::CardShadow word) { return s.drawn.as = as, s.drawn.word = word, draw(s, on, true, "word"); };
    const auto lit = with(Drawn::Lit, S::CardShadow::ByLight);
    EXPECT_GT(apart(lit, bare).past, .01);
    EXPECT_EQ(apart(with(Drawn::Lit, S::CardShadow::None), bare).most, 0);
    EXPECT_EQ(apart(with(Drawn::Ink, S::CardShadow::ByLight), bare).most, 0);
    EXPECT_EQ(apart(with(Drawn::Ink, S::CardShadow::Throws), lit).most, 0);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}
// Neither on itself nor on the next one on the same board, however low the light comes, wherever in the world it hangs, and where it is so
// long that the bits of its middle's place are worth more than how far a ray starts from it.
TEST_F(Sheets, ThrowNoShadowInTheirOwnPlane) {
  for (const double low : {.6, 1.56})
    for (const auto& [off, on] : {std::pair{D3{}, 0.}, {D3{30000, -20000, 9000}, 0.}, {D3{}, 1000.}})
      for (const double turn : {.37, 1.5})
        for (const D3 goes : {D3{}, D3{.3, .1, .2}}) {
          Shot s{.lamps = {{{.1, low + turn, 0}, 4 / std::cos(low), .0093}}, .turn = turn, .goes = goes, .beside = true, .off = off, .on = on};
          const std::string name = "own-" + std::to_string(low) + "-" + std::to_string(turn) + (off[0] ? "-far" : "") + (on > 0 ? "-on-" + std::to_string(int(on)) : "") + (goes[0] ? "-goes" : "");
          const auto with = draw(s, Room::Card, true, name);
          s.word = S::CardShadow::None;
          const Apart o = apart(with, draw(s, Room::Card, true, name + "-none"));
          std::printf("[sheets] %s: %d codes at most, %.4f in the mean\n", name.c_str(), o.most, o.mean);
          EXPECT_LE(o.most, 1) << name;
        }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::shadows::test
