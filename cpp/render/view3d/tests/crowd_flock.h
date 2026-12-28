// A table of flat pictures that go and turn, for the tests of engine.crowd: as rows, as a frame's draws, and as numbers.
#pragma once
#include <array>
#include <functional>
#include <numbers>
#include <random>
#include <ranges>

#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/crowd.h"
#include "raster_frames.h"
#include "table_build.h"

namespace palladion::render::view3d::raster_test {
namespace table = eval::test;
namespace S = schema;
using eval::RowAsk;
using eval::RowTables;
using eval::RowWork;
using D3 = std::array<double, 3>;
using D4 = std::array<double, 4>;

inline double linear_of(double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); }
inline double encoded(double v) { return v <= .0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - .055; }

struct Picture {
  U side = 64;
  std::vector<std::uint8_t> px;
  D4 at(int x, int y) const {  // light times opacity, and that
    const std::uint8_t* p = &px[4 * (std::size_t(std::clamp(y, 0, int(side) - 1)) * side + std::size_t(std::clamp(x, 0, int(side) - 1)))];
    const double a = p[3] / 255.;
    return {linear_of(p[0] / 255.) * a, linear_of(p[1] / 255.) * a, linear_of(p[2] / 255.) * a, a};
  }
  D4 read(double u, double v) const {
    const double x = u * side - .5, y = v * side - .5, fx = x - std::floor(x), fy = y - std::floor(y);
    const int i = int(std::floor(x)), j = int(std::floor(y));
    D4 out{};
    for (int k = 0; k < 4; ++k) {
      const D4 t = at(i + (k & 1), j + (k >> 1));
      for (int c = 0; c < 4; ++c) out[c] += t[c] * (k & 1 ? fx : 1 - fx) * (k & 2 ? fy : 1 - fy);
    }
    return out;
  }
};
inline Picture made(U side, const std::function<D4(double, double)>& of) {
  Picture p;
  p.side = side;
  for (U y = 0; y < side; ++y)
    for (U x = 0; x < side; ++x)
      for (const double c : of((x + .5) / side * 2 - 1, (y + .5) / side * 2 - 1)) p.px.push_back(std::uint8_t(std::lround(255 * std::clamp(c, 0., 1.))));
  return p;
}
/// A leaf with veins and a sharp edge; and a puff with nothing fine.
inline Picture leaf() {
  return made(64, [](double x, double y) {
    const double r = std::hypot(x / .95, y / .55), vein = std::abs(std::remainder(x * 3 + std::abs(y) * 2, 1.)) < .12 ? .5 : 1;
    return D4{.9 * vein, .7 * vein, .3 + .3 * x, std::clamp((1 - r) * 20, 0., 1.)};
  });
}
inline Picture puff() {
  return made(64, [](double x, double y) {
    const double r = std::hypot(x, y), a = r < 1 ? .55 * std::pow(std::cos(r * std::numbers::pi / 2), 2) : 0;
    return D4{.8 + .2 * x, .8, .8 - .2 * y, a};
  });
}

struct Shot {
  U rows = 150;
  bool moves = true;
  U steps = 4;
  Picture picture = leaf();
  double large = .35, shift = .5, spin = 1.2;   // half a side; how far a row goes in a frame, and how far it turns, radians
  double from = 4, to = 12;                      // how far away they are
  double lean = 1;                               // 0: they all face the camera
  double opacity = .9;
  std::array<float, 2> camera{};                 // how far it goes to the side and ahead in the shutter
  double solid = 0;                              // a panel over the picture's left half, so far away; 0: none
  double slide = 0;                              // px that its edge goes to the right in the shutter
  double pane = 0;                               // the crowd is parted there
  bool shown = true, light = false;              // as they are; or light: of a draw each where both, the second one beside the first
  double gives = 1;                              // times kGives, what a copy of light gives off
  D3 stand{};                                    // where the table stands
  double floor = 0;                              // they lie flat so far below the camera, up to 4 mm one over another; 0: they fly
  bool everywhere = false;                       // the batches are not used, however many there are
  bool opaque = false, mixed = false;            // plain opaque cards; or of the two draws the second one alone
  bool matte = false;                            // what is light sends that of the lamps, by colours of its own
  bool wall = false;                             // they lie edge to edge in one plane, `from` away, and go together
  // Each row is this much higher from 3/8 or 5/8 of the shutter on; 0: none. Of a leap between two of the three steps that it is known at
  // a frame can only take that it is in the middle between them, where these are.
  double leap = 0;
  bool one_sided = false, turned = false;        // they are seen from their front alone; and stand in a space that a mirror has turned over
  float specular = 1;                            // of what is `matte`
  bool other = false;                            // what they give off is by a picture of its own, half of which lets light through itself
  U ticks() const { return leap != 0 ? 200 : 1; }  // steps of the table
  U width = 160, height = 96;
  U moments = 12, places = 3;                    // of the truth, in a slice and a side of a pixel
};
constexpr float kFov = .9f;
constexpr D3 kBeside{.21, .1, .13}, kGives{.9, .7, .5};
constexpr double kOpens = .3, kLong = .5;  // of the shutter, in the table's steps

struct Flock : table::Rows {
  U table, copies;
  Flock(const Shot& s, double half_w, double half_h) {
    using eval::test::Kind;
    table = table::Rows::table(s.rows);
    const U across = std::max(U(std::ceil(std::sqrt(s.rows * half_w / half_h))), 1u);  // of a wall
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> u(-1, 1);
    column(table, "place", Kind::Place, 3, S::ColumnSource::Sampled);
    column(table, "turn", Kind::Turn, 4, S::ColumnSource::Sampled);
    std::vector<float> size, tint;
    for (U r = 0; r < s.rows; ++r) {
      size.push_back(float(s.large * (s.wall ? 1 : 1 + .5 * u(rng))));
      for (int k = 0; k < 3; ++k) tint.push_back(float(.55 + .45 * u(rng)));
    }
    constants(table, "size", Kind::Number, 1, size);
    constants(table, "tint", Kind::Color, 3, tint);
    std::vector<double> at, turn, at2, turn2;
    for (U r = 0; r < s.rows; ++r) {
      const double z = s.wall ? s.from : s.from + (s.to - s.from) * (.5 + .5 * u(rng));
      double p[3] = {1.1 * half_w * z * u(rng), 1.1 * half_h * z * u(rng), -z};
      if (s.floor > 0) p[1] = -s.floor + .002 * (1 + u(rng));
      if (s.wall) p[0] = 2 * s.large * (r % across - .5 * (across - 1)), p[1] = 2 * s.large * (r / across - .5 * ((s.rows - 1) / across));
      for (const double& x : p) at.push_back(x), at2.push_back(x + (s.wall ? &x == p ? s.shift : &x == p + 1 ? s.shift * .37 : 0 : s.moves && !(s.floor > 0 && &x == p + 1) ? s.shift * z / s.to * u(rng) : 0));
      double q[4], n = 0;
      for (double& x : q) x = &x == q + 3 ? u(rng) + 1.5 : s.lean * u(rng), n += x * x;
      for (double& x : q) x /= std::sqrt(n);
      if (s.wall) q[0] = q[1] = q[2] = 0, q[3] = 1;
      if (s.floor > 0) {  // on its back, turned about the upright
        const double b = std::numbers::pi / 2 * u(rng), half = std::sqrt(.5);
        q[0] = -std::cos(b) * half, q[1] = std::sin(b) * half, q[2] = std::sin(b) * half, q[3] = std::cos(b) * half;
      }
      // By a turn about an axis of its own.
      double w[4], m = 0;
      for (int k = 0; k < 3; ++k) w[k] = s.floor > 0 ? k == 1 : u(rng), m += w[k] * w[k];
      const double a = s.moves && !s.wall ? s.spin * u(rng) / 2 : 0;
      for (int k = 0; k < 3; ++k) w[k] *= std::sin(a) / std::sqrt(m);
      w[3] = std::cos(a);
      const double r2[4] = {w[3] * q[0] + w[0] * q[3] + w[1] * q[2] - w[2] * q[1], w[3] * q[1] - w[0] * q[2] + w[1] * q[3] + w[2] * q[0],
                            w[3] * q[2] + w[0] * q[1] - w[1] * q[0] + w[2] * q[3], w[3] * q[3] - w[0] * q[0] - w[1] * q[1] - w[2] * q[2]};
      turn.insert(turn.end(), q, q + 4), turn2.insert(turn2.end(), r2, r2 + 4);
    }
    std::vector<double> leaps;
    for (U r = 0; s.leap != 0 && r < s.rows; ++r) leaps.push_back(kOpens + kLong * (u(rng) < 0 ? .375 : .625));
    for (U k = 0; k <= s.ticks(); ++k) {
      const double f = double(k) / s.ticks();
      std::vector<double> a = at, q = turn;
      for (std::size_t i = 0; i < a.size(); ++i) a[i] += f * (at2[i] - at[i]) + (s.leap != 0 && i % 3 == 1 && f > leaps[i / 3] ? s.leap : 0);
      for (std::size_t i = 0; i < q.size(); i += 4) {
        double n = 0;
        for (std::size_t j = i; j < i + 4; ++j) q[j] += f * (turn2[j] - turn[j]), n += q[j] * q[j];
        for (std::size_t j = i; s.leap != 0 && j < i + 4; ++j) q[j] /= std::sqrt(n);
      }
      samples(table, {a, q});
    }
    S::CopiesT c;
    c.table = table, c.place = 0, c.turn = 1, c.size = 2;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    copies = add(std::move(k), 0, "Copies");
    camera();
    mesh(copies);
  }
};

/// Such a table opened, and its draws at the times that a frame is described at: `when` 0 where the shutter opens and 1 where it closes.
struct Flocked {
  decltype(table::build(std::declval<Flock&>())) built;  // which the tables read from
  std::shared_ptr<const RowTables> tables;
  U table = 0;
  std::shared_ptr<const RowAsk> ask, kept;
  ir::Hash square, image, other;

  Flocked(const Shot& s, Meshes& meshes) {
    const double half_h = std::tan(double(kFov) / 2), half_w = half_h * s.width / s.height;
    Flock flock(s, half_w, half_h);
    built = table::build(flock), table = flock.table;
    if (!built) return;
    const ir::Container& container = *built->container;
    const eval::PackageResources from{[&container](U i) { return container.resource(i); }, U(container.resources.size())};
    std::string why;
    auto opened = RowTables::open(*container.package(), eval::package_graph(*container.package(), from), from, why);
    EXPECT_TRUE(opened) << why;
    if (!opened) return;
    tables = std::make_shared<const RowTables>(std::move(*opened));
    ask = std::make_shared<const RowAsk>(tables->placing(*container.package()->composition()->nodes()->Get(flock.copies)->kind_as_Copies(), 1));
    kept = std::make_shared<const RowAsk>(tables->keeping(flock.table, std::array{3u}));
    const auto keep = [&](const flatbuffers::FlatBufferBuilder& fb) {
      const std::span<const std::uint8_t> b(fb.GetBufferPointer(), fb.GetSize());
      const auto h = ir::blake3(b);
      meshes.bytes[h].assign(b.begin(), b.end());
      return h;
    };
    const std::vector<double> p{-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, uv{0, 0, 1, 0, 1, 1, 0, 1};
    const std::vector<U> index{0, 1, 2, 0, 2, 3};
    flatbuffers::FlatBufferBuilder fb, im;
    fb.Finish(S::CreateMeshDataDirect(fb, &p, nullptr, &uv, &index));
    square = keep(fb);
    im.Finish(S::CreateImageDataDirect(im, s.picture.side, s.picture.side, &s.picture.px));
    image = keep(im);
    const Picture glow = made(64, [](double x, double y) { return D4{.5 + .5 * x, .6, .5 - .5 * y, x > 0 ? 1. : .3}; });
    flatbuffers::FlatBufferBuilder of;
    of.Finish(S::CreateImageDataDirect(of, glow.side, glow.side, &glow.px));
    other = keep(of);
  }
  /// The draws of `s`, those that are shown and those that are light; where they stand is said by the rows alone.
  std::vector<scene::Draw3> draws(const Shot& s, std::span<const float> when) const {
    std::vector<RowTables::Instant> at;
    for (const float t : when) at.push_back({std::int64_t(std::llround(double(table::kStep) * s.ticks() * (s.moves ? kOpens + kLong * double(t) : kOpens))), {}});
    if (!s.moves) at.resize(1);
    const auto work = std::make_shared<const RowWork>(RowTables::work(tables, ask, at));
    const auto looks = std::make_shared<const RowWork>(RowTables::work(tables, kept, std::span(at).first(1)));
    std::vector<scene::Draw3> out;
    for (int which = 0; which < 2; ++which) {
      if (!(which ? s.light : s.shown)) continue;
      scene::Draw3& d = out.emplace_back();
      d.mesh = square;
      scene::Pose p{scene::Mat4{s.turned ? -1.f : 1.f, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
      for (int j = 0; j < 3; ++j) p.at[j] = ask->placing->origin[j] + s.stand[j] + (which && s.shown ? kBeside[j] : 0);
      for (std::size_t k = 0; k < at.size(); ++k) d.model.push_back(p);
      auto copied = std::make_shared<scene::Copied>();
      copied->places = work, copied->child = 0, copied->looks = looks;
      copied->below = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
      if (!which) copied->own[0] = 0;
      d.copied = copied;
      d.domain = which ? S::RadiometricDomain::SceneReferred : S::RadiometricDomain::DisplayReferred;
      d.material = {{1, 1, 1, float(s.opacity)}, 0, 1, {}};
      if (which) d.material = {{0, 0, 0, float(s.opacity)}, 0, 1, {float(s.gives * kGives[0]), float(s.gives * kGives[1]), float(s.gives * kGives[2])}};
      d.translucent = true, d.double_sided = !s.one_sided;
      scene::SurfaceMap m;
      m.kind = S::SurfaceMapKind::Color, m.alpha = true, m.image = image, m.to_image = {1, 0, 0, -1, 0, 1};
      d.maps.push_back(m);
      if (which) m.kind = S::SurfaceMapKind::Emission, m.alpha = false, m.image = s.other ? other : image, d.maps.push_back(m);
      if (which && s.matte) d.material = {{1, 1, 1, float(s.opacity)}, .3f, .4f, {}}, d.material.specular = s.specular, copied->own[0] = 0, d.maps.resize(1);
      if (s.opaque || (s.mixed && which)) d.translucent = false, d.maps.clear(), d.material.base_color[3] = 1;
      d.entity = U(10 + which);
    }
    return out;
  }
};

}  // namespace palladion::render::view3d::raster_test
