// What lies painted on surfaces (package.fbs SurfaceMark, marks.slang), on a GPU: a mark against the picture that the same surface
// gives with it laid by its u and v, or made of what the mark is made of; by every path that shades a triangle.
#include <cmath>
#include <numbers>
#include <random>

#include "films.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/view3d/mark_tree.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;

constexpr scene::CutterPlace kHere{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};

/// Over the whole of a square, facing as it does, from its own space.
scene::Mark over(std::array<float, 3> color = {1, 1, 1}) {
  scene::Mark m;
  m.color = color;
  m.size = {2, 2}, m.near = -1, m.far = 1, m.full = .5f, m.none = .17f;
  return m;
}
scene::DrawMark laid(scene::Mark m, scene::CutterPlace into = kHere) { return {std::make_shared<const scene::Mark>(std::move(m)), {into}, false}; }

struct Is {  // a pixel
  int r, g, b;
};
Is at(const Bytes& p, U x, U y) {
  const std::size_t k = (std::size_t(y) * kWidth + x) * 4;
  return {p[k], p[k + 1], p[k + 2]};
}

/// The most that two pictures of the square are apart within its edge, where a mark as large as it is ends too and a view that has
/// moved by a hundredth of a pixel sees as much less of that; `but`: the pixels not to count.
int within(const Bytes& p, const Bytes& q, bool (*but)(U, U) = nullptr) {
  int worst = 0;
  U wx = 0, wy = 0;
  for (U y = 9; y < 55; ++y)
    for (U x = 25; x < 71; ++x) {
      if (but && but(x, y)) continue;
      const Is a = at(p, x, y), b = at(q, x, y);
      const int off = std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)});
      if (off > worst) worst = off, wx = x, wy = y;
    }
  if (worst > 2) std::printf("[marks] %d apart at %u %u: %d %d %d for %d %d %d\n", worst, wx, wy, at(p, wx, wy).r, at(p, wx, wy).g, at(p, wx, wy).b, at(q, wx, wy).r, at(q, wx, wy).g, at(q, wx, wy).b);
  return worst;
}

struct Colours : Sheets {
  ir::Hash mesh = square({0, 0, 1}, true);
  ir::Hash texels = image(16, 16, [](U x, U y) { return std::array<U, 4>{(x * 53 + y * 97) % 256, (x * 91 + 40) % 256, (y * 71 + 9) % 256, 255}; });
};
scene::Draw3 painted(const Colours& s, bool lit, bool lists) {
  scene::Draw3 d = sheet(s.mesh, lit);
  d.translucent = lists;
  return d;
}

TEST(MarksGpu, AMarkIsThePictureLaidByUAndV) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Colours s;
  for (const Path& path : paths(*dev))
    for (const bool lit : {true, false}) {
      SCOPED_TRACE(std::string(path.name) + (lit ? "" : ", as it is written"));
      scene::Draw3 want = painted(s, lit, path.lists), got = want;
      want.maps.push_back(on(Kind::Color, s.texels));
      if (lit) want.material.metalness = 0, want.material.roughness = .5f;  // paint's
      // It is of rough metal, and red.
      got.material.base_color = {.8f, .1f, .1f, 1};
      auto m = over();
      m.image = on(Kind::Color, s.texels);
      got.marks = {laid(m)};
      const Bytes a = films.picture(s, {got}, path.how), b = films.picture(s, {want}, path.how);
      EXPECT_LE(within(a, b), path.lists ? 2 : 1);
      EXPECT_GT(most(a, films.picture(s, {painted(s, lit, path.lists)}, path.how)), 60) << "it does not show";
      // On a surface that wears a picture itself.
      got.maps.push_back(on(Kind::Color, s.plain(10, 200, 30)));
      EXPECT_LE(within(films.picture(s, {got}, path.how), b), path.lists ? 2 : 1);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Half of it there: the surface's own numbers mix with the mark's. Two, one over the other, are each over what is below.
TEST(MarksGpu, ByHowMuchIsThereItMixesWithWhatIsBelow) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Colours s;
  for (const Path& path : paths(*dev)) {
    SCOPED_TRACE(path.name);
    scene::Draw3 bare = painted(s, true, path.lists);
    bare.material = {{.7f, .3f, .1f, 1}, .4f, .9f, {}};
    const auto mixed = [&](std::array<float, 3> color, float metal, float rough) {
      scene::Draw3 d = bare;
      d.material = {{color[0], color[1], color[2], 1}, metal, rough, {}};
      return films.picture(s, {d}, path.how);
    };
    auto m = over({.1f, .5f, .9f});
    m.opacity = .5f;
    scene::Draw3 one = bare;
    one.marks = {laid(m)};
    EXPECT_LE(most(films.picture(s, {one}, path.how), mixed({.4f, .4f, .5f}, .2f, .7f)), 1);
    auto top = over({1, 1, 0});
    top.opacity = .25f, top.metalness = 1;
    one.marks.push_back(laid(top));
    EXPECT_LE(most(films.picture(s, {one}, path.how), mixed({.55f, .55f, .375f}, .4f, .65f)), 1);
    // A sheer one changes only what it states.
    auto sheer = over();
    sheer.sheer = true, sheer.colors = sheer.metals = sheer.glows = sheer.coats = sheer.coat_roughens = false, sheer.roughness = .2f;
    one.marks = {laid(sheer)};
    EXPECT_LE(most(films.picture(s, {one}, path.how), mixed({.7f, .3f, .1f}, .4f, .2f)), 1);
    // One that multiplies, and the light of its own that one has.
    auto stain = over({.5f, .5f, 1});
    stain.sheer = stain.multiplies = true, stain.metals = stain.roughens = stain.glows = stain.coats = stain.coat_roughens = false;
    one.marks = {laid(stain)};
    EXPECT_LE(most(films.picture(s, {one}, path.how), mixed({.35f, .15f, .1f}, .4f, .9f)), 1);
    auto glows = over({0, 0, 0});
    glows.emission = {.2f, .4f, .1f};
    scene::Draw3 lamp = bare;
    lamp.material = {{0, 0, 0, 1}, 0, .5f, {.2f, .4f, .1f}};
    one.marks = {laid(glows)};
    EXPECT_LE(most(films.picture(s, {one}, path.how), films.picture(s, {lamp}, path.how)), 1);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// It ends at its edge, or fades there; and shade takes from all the light that leaves.
TEST(MarksGpu, ItEndsWhereItsEdgeIs) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Colours s;
  for (const Path& path : paths(*dev)) {
    SCOPED_TRACE(path.name);
    const scene::Draw3 bare = painted(s, false, path.lists);  // white, as it is written
    auto m = over({0, 0, 0});
    m.size = {1, 1};  // of 48 pixels the middle 24, from x 36 to 60 and y 20 to 44
    scene::Draw3 d = bare;
    d.marks = {laid(m)};
    const Bytes hard = films.picture(s, {d}, path.how), without = films.picture(s, {bare}, path.how);
    for (U y = 10; y < 54; ++y)
      for (U x = 26; x < 70; ++x) {
        const bool in = x > 36 && x < 59 && y > 20 && y < 43, out = x < 35 || x > 60 || y < 19 || y > 44;
        if (in) ASSERT_LE(at(hard, x, y).g, 1) << x << " " << y;
        if (out) ASSERT_LE(std::abs(at(hard, x, y).g - at(without, x, y).g), 1) << x << " " << y;
      }
    // One that is narrower than a pixel darkens by as much as it is wide, wherever in a pixel it lies.
    auto thread = m;
    thread.size = {.01f, 1};
    for (const double off : {0., .004, .017, .031}) {
      d.marks = {laid(thread, {1, 0, 0, 0, 1, 0, 0, 0, 1, off, 0, 0})};
      const Bytes fine = films.picture(s, {d}, path.how);
      double dark = 0;
      for (U x = 26; x < 70; ++x) dark += 1 - std::pow((at(fine, x, 32).g / 255. + .055) / 1.055, 2.4);
      EXPECT_NEAR(dark, .24, .03) << off;
    }
    m.soft = .25f;  // six pixels inwards
    d.marks = {laid(m)};
    const Bytes soft = films.picture(s, {d}, path.how);
    EXPECT_LE(at(soft, 48, 32).g, 1);
    EXPECT_GT(at(soft, 38, 32).g, at(soft, 40, 32).g);
    EXPECT_GT(at(soft, 40, 32).g, at(soft, 43, 32).g);
    auto shade = over({.25f, .25f, .25f});
    shade.multiplies = shade.shades = true;
    scene::Draw3 lit = painted(s, true, path.lists), dark = lit;
    dark.marks = {laid(shade)};
    const int before = at(films.picture(s, {lit}, path.how), 48, 32).g, after = at(films.picture(s, {dark}, path.how), 48, 32).g;
    EXPECT_LT(after, before * 3 / 4);
    EXPECT_GT(after, before / 4);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Which side it lies on. A sheet's two are told apart; a body's outward one alone has it, by which way that looks.
TEST(MarksGpu, ItLiesOnTheSideThatItFaces) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Colours s;
  // From behind: its x and its z run the other way.
  constexpr scene::CutterPlace kBehind{-1, 0, 0, 0, 1, 0, 0, 0, -1, 0, 0, 0};
  const auto leaned = [](double angle) {  // about y
    const double c = std::cos(angle), n = std::sin(angle);
    return scene::CutterPlace{c, 0, n, 0, 1, 0, -n, 0, c, 0, 0, 0};
  };
  for (const Path& path : paths(*dev)) {
    SCOPED_TRACE(path.name);
    const auto dark = [&](schema::MarkSides sides, const scene::CutterPlace& into, bool sheet_) {
      auto m = over({0, 0, 0});
      m.sides = sides;
      scene::Draw3 d = painted(s, false, path.lists);
      d.sheet = sheet_, d.marks = {laid(m, into)};
      return 1 - at(films.picture(s, {d}, path.how), 48, 32).g / 255.;
    };
    using Sides = schema::MarkSides;
    for (const bool sheet_ : {true, false}) EXPECT_GT(dark(Sides::Front, kHere, sheet_), .99);
    EXPECT_LT(dark(Sides::Back, kHere, true), .01);
    EXPECT_GT(dark(Sides::Both, kHere, true), .99);
    EXPECT_LT(dark(Sides::Front, kBehind, true), .01);
    EXPECT_GT(dark(Sides::Back, kBehind, true), .99);
    EXPECT_LT(dark(Sides::Front, kBehind, false), .01);
    // Whole up to 60 degrees, none from 80 on.
    EXPECT_GT(dark(Sides::Front, leaned(.9), true), .99);
    const double part = dark(Sides::Front, leaned(1.25), true);
    EXPECT_GT(part, .05);
    EXPECT_LT(part, .95);
    EXPECT_LT(dark(Sides::Front, leaned(1.45), true), .01);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Over the seam of two things: as on one.
TEST(MarksGpu, ItRunsOnOverASeam) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Colours s;
  auto m = over();
  m.image = on(Kind::Color, s.texels);
  for (const Path& path : paths(*dev)) {
    SCOPED_TRACE(path.name);
    scene::Draw3 whole = painted(s, true, path.lists);
    whole.marks = {laid(m)};
    std::vector<scene::Draw3> halves;
    for (const float side : {-1.f, 1.f}) {
      scene::Draw3 d = painted(s, true, path.lists);
      scene::Mat4 to{.75f, 0, 0, 0, 0, 1.5f, 0, 0, 0, 0, 1.5f, 0, .75f * side, 0, 0, 1};
      d.model = {to};
      d.marks = {laid(m, {.5, 0, 0, 0, 1, 0, 0, 0, 1, .5 * side, 0, 0})};
      halves.push_back(d);
    }
    const Bytes a = films.picture(s, halves, path.how), b = films.picture(s, {whole}, path.how);
    // Where the two meet a pixel sees both. And where a square's two triangles do, each is asked at the place in it that is nearest to
    // the pixel's middle, half a pixel aside at the most, and the halves' lie elsewhere than the whole's.
    const auto met = [](U x, U y) {
      const double u = x + .5, v = y + .5;
      return x == 47 || x == 48 || std::abs(80 - u - v) < 1.5 || std::abs(104 - 2 * u - v) < 2.5 || std::abs(152 - 2 * u - v) < 2.5;
    };
    EXPECT_LE(within(a, b, met), path.lists ? 2 : 1);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// On glass paint is whole, and hides what is behind; what only fades takes its paint along.
TEST(MarksGpu, OnGlassItHidesWhatIsBehind) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Colours s;
  auto m = over({.1f, .5f, .9f});
  scene::Draw3 behind = painted(s, true, false), opaque = behind, pane = behind;
  behind.material = {{.9f, .1f, .1f, 1}, 0, 1, {}};
  behind.model[0].at[2] = -1;
  opaque.material = {{.1f, .5f, .9f, 1}, 0, .5f, {}};
  pane.material.base_color = {1, 1, 1, .3f};
  pane.translucent = pane.glass = true, pane.marks = {laid(m)};
  const Bytes want = films.picture(s, {behind, opaque}, {});
  EXPECT_LE(most(films.picture(s, {behind, pane}, {}), want), 2);
  // Paint that is half there, on glass that hardly is: as a sheet of its own before the glass, by what of each is seen.
  auto thin = m;
  thin.opacity = .5f;
  scene::Draw3 clear = pane, alone = pane, sheet = opaque;
  clear.material.base_color = {1, .2f, .1f, .1f}, clear.marks = {laid(thin)};
  alone.material.base_color = clear.material.base_color, alone.marks.clear();
  sheet.translucent = sheet.glass = true, sheet.material.base_color[3] = .5f, sheet.model[0].at[2] = .001;
  EXPECT_LE(most(films.picture(s, {behind, clear}, {}), films.picture(s, {behind, alone, sheet}, {})), 3);
  // Fading by a half, with all that is on it.
  scene::Draw3 fading = pane, half = opaque;
  fading.glass = false, half.translucent = true;
  fading.material.base_color[3] = half.material.base_color[3] = .5f;
  EXPECT_LE(most(films.picture(s, {behind, fading}, {}), films.picture(s, {behind, half}, {})), 2);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Hundreds, of every size and turn and some of them long or without an edge, thirty of them in one heap: found by their places they give the
// picture to the bit that asking each gives, whatever lies over what.
TEST(MarksGpu, ManyAreFoundWhereTheyAre) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Colours s;
  std::mt19937 rng(7);
  const auto any = [&](double a, double b) { return a + (b - a) * double(rng()) / 4294967296.; };
  std::vector<scene::DrawMark> marks;
  // Under Metal's shader checks asking each of 400 is longer than a commit may be.
  const int many = dev->validationState().shader ? 100 : 400;
  for (int k = 0; k < many; ++k) {
    auto m = over({float(any(0, 1)), float(any(0, 1)), float(any(0, 1))});
    const double size = std::exp(any(std::log(.01), std::log(k % 40 ? .25 : 1.5)));
    m.size = {float(size), float(size * any(.2, 1))}, m.soft = k % 3 ? 0 : m.size[1] / 4, m.opacity = float(any(.3, 1)), m.roughness = float(any(.1, .9));
    m.full = .3f, m.none = .05f;
    if (k % 5 == 0) m.near = -HUGE_VALF, m.far = HUGE_VALF;
    if (k % 7 == 0) m.multiplies = m.sheer = true, m.metals = m.roughens = m.glows = m.coats = m.coat_roughens = false;
    if (k % 11 == 0) m.image = on(Kind::Color, s.texels);
    if (k == 60 || k == 250) m.size = {0, 0}, m.image.reset(), m.opacity = .1f;  // everywhere
    const double x = k % 13 ? any(-1, 1) : any(-.02, .02), y = k % 13 ? any(-1, 1) : any(-.02, .02);
    // Turned about its own axis, which leans, and wider in its own space where it is stretched: from the square's space to the mark's.
    const double a = any(0, 6.28), lean = any(-.9, .9), by = k % 4 ? 1 : any(.5, 3), c = std::cos(a), n = std::sin(a), p = std::cos(lean), q = std::sin(lean);
    const double rows[3][3] = {{by * c * p, by * n, -by * c * q}, {-n * p, c, n * q}, {q, 0, p}};
    scene::CutterPlace into{};
    for (std::size_t r = 0; r < 3; ++r) {
      for (std::size_t o = 0; o < 3; ++o) into[3 * o + r] = rows[r][o];
      into[9 + r] = -(rows[r][0] * x + rows[r][1] * y);
    }
    marks.push_back({std::make_shared<const scene::Mark>(std::move(m)), {into}, k % 6 == 0});
  }
  const auto turns = marks_in_turn;
  for (const Path& path : paths(*dev))
    for (const bool roomy : {true, false}) {
      SCOPED_TRACE(path.name);
      scene::Draw3 d = painted(s, true, path.lists);
      d.sheet = true, d.marks = marks;
      marks_in_turn = 1u << 20;
      const Bytes each = films.picture(s, {d}, path.how);
      marks_in_turn = turns;
      if (roomy) d.marks_room = {-1, -1, 0, 1, 1, 0};
      // One more that is nowhere near: another frame, so nothing is taken from the first.
      d.marks.push_back(laid(over({1, 0, 0}), {1, 0, 0, 0, 1, 0, 0, 0, 1, roomy ? 50. : 70., 0, 0}));
      EXPECT_EQ(most(films.picture(s, {d}, path.how), each), 0);
      EXPECT_GT(most(each, films.picture(s, {painted(s, true, path.lists)}, path.how)), 100) << "nothing shows";
    }
  marks_in_turn = turns;
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
