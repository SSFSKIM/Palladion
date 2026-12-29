// The light round lines that glow (cpp/render/view3d/lines_halo.h), against 2D's, whose formula is here, and one frame of a scene against another: still, drawn step by
// step, and with its shutter looked up in two views.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "lines_shot.h"
#include "palladion/render/view3d/lines_halo.h"
#include "palladion/render/view3d/lines_tiles.h"

namespace palladion::render::source::test {
namespace {

using Picture = std::vector<double>;  // linear, three a pixel

class LinesGlow : public ::testing::Test {
 protected:
  static void SetUpTestSuite() { device = gpu::testkit::open().release(); }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device) GTEST_SKIP() << "no device";
    if (device->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on Vulkan alone so far";
  }
  enum class How { Steps, Views };
  static Picture picture(const Shot& s, const std::string& name, How how = How::Steps, double* exposure = nullptr) {
    std::vector<std::uint8_t> bytes;
    drawn(s, device, bytes, {.views = how == How::Views, .exposure = exposure});
    const std::size_t pixels = std::size_t(s.shape.width) * s.shape.height, channels = bytes.size() / pixels;
    Picture out;
    for (std::size_t i = 0; i < pixels; ++i)
      for (std::size_t c = 0; c < 3; ++c) out.push_back(linear(bytes[i * channels + c] / 255.));
    if (const char* dir = std::getenv("PLD_LINES_PICTURES"))
      if (std::FILE* f = std::fopen((std::string(dir) + "/glow-" + name + (s.steps == 1 ? "" : how == How::Views ? ".views" : ".steps") + ".ppm").c_str(), "wb")) {
        std::fprintf(f, "P6\n%u %u\n255\n", s.shape.width, s.shape.height);
        for (std::size_t i = 0; i < pixels; ++i) std::fwrite(&bytes[i * channels], 1, 3, f);
        std::fclose(f);
      }
    return out;
  }
  static D3 at(const Shot& s, const Picture& p, double x, double y) {
    const std::size_t i = 3 * (std::size_t(y) * s.shape.width + std::size_t(x));
    return {p[i], p[i + 1], p[i + 2]};
  }
  /// How far apart two pictures are as they are shown, at the most, where `asks` says.
  static double apart(const Shot& s, const Picture& a, const Picture& b, const std::function<bool(double, double)>& asks = {}) {
    double most = 0;
    for (U y = 0; y < s.shape.height; ++y)
      for (U x = 0; x < s.shape.width; ++x)
        for (std::size_t c = 0; c < 3; ++c)
          if (const std::size_t i = 3 * (std::size_t(y) * s.shape.width + x) + c; !asks || asks(x + .5, y + .5)) most = std::max(most, std::fabs(srgb(a[i]) - srgb(b[i])));
    return most;
  }
  static inline gpu::Device* device = nullptr;
};

constexpr Shape kWide{320, 180};
Strand glowing(std::vector<D3> from, double px, double spreads, double bright = 1, D3 colour = {.9, .5, .15}) {
  Strand l{.from = std::move(from), .px = px, .colour = colour};
  l.glow = S::LineGlow::Own, l.spreads = spreads, l.bright = bright;
  return l;
}
Shot black(Shape shape = kWide) {
  Shot s;
  s.shape = shape, s.ground = {0, 0, 0};
  return s;
}
/// What 2D adds beside a straight line, as it is shown: two blurred pictures of it (mobject/effects.py, GLOWS).
double beside(double d, double width, double size, double bright) {
  double sum = 0;
  for (const auto& [of, weight] : {std::pair{.25, 1.575}, {1., 2.415}}) {
    const double s = of * size * std::numbers::sqrt2;
    sum += weight * .5 * (std::erf((d + width / 2) / s) - std::erf((d - width / 2) / s));
  }
  return bright * sum;
}

TEST_F(LinesGlow, LooksAsIn2D) {
  for (const bool light : {false, true})
    for (const double width : {1., 4.})
      for (const double size : {12., 40.})
        for (const double bright : {.6, 1.5}) {
          Shot s = black();
          Strand l = glowing({seen_at(kWide, -400, 90.3, 9), seen_at(kWide, 720, 90.3, 9)}, width, size, bright);
          l.light = light;
          s.strands = {l};
          double exposure = 1;
          const std::string name = std::string(light ? "light" : "shown") + "-" + std::to_string(int(width)) + "-" + std::to_string(int(size)) + (bright > 1 ? "-bright" : "");
          const Picture got = picture(s, name, How::Steps, &exposure);
          ASSERT_FALSE(HasFatalFailure());
          double most = 0;
          for (int y = 0; y < 180; ++y) {
            const double d = std::fabs(y + .5 - 90.3);
            if (d < width / 2 + 1) continue;
            D3 want, shown = l.colour;
            if (light) shown = exposure * shown;
            for (std::size_t c = 0; c < 3; ++c) want[c] = linear(beside(d, width, size, bright) * srgb(shown[c]));
            if (light) want = film(want);
            for (std::size_t c = 0; c < 3; ++c) most = std::max(most, std::fabs(srgb(std::min(want[c], 1.)) - srgb(at(s, got, 160, y)[c])));
          }
          std::printf("%-20s off by %.3f at the most\n", name.c_str(), most);
          EXPECT_LT(most, .04) << name;
        }
}

/// A line drifts by tenths of a pixel: its light goes with it, and never leaps.
TEST_F(LinesGlow, GoesWithItsLine) {
  std::vector<double> sums, tops;
  for (int k = 0; k < 10; ++k) {
    Shot s = black();
    s.strands = {glowing({seen_at(kWide, 40.2 + .37 * k, 60, 9), seen_at(kWide, 260.7 + .37 * k, 117, 9)}, 1.5, 20, 1)};
    const Picture p = picture(s, "drift" + std::to_string(k));
    ASSERT_FALSE(HasFatalFailure());
    double sum = 0;
    for (U y = 0; y < 180; ++y)
      for (U x = 0; x < 320; ++x)
        if (std::fabs((y + .5 - 60) - 57. / 220.5 * (x + .5 - 40.2 - .37 * k)) > 4) sum += p[3 * (y * 320 + x)];
    sums.push_back(sum);
  }
  const auto [least, most] = std::ranges::minmax(sums);
  std::printf("the light of a line that drifts: %.4f to %.4f\n", least, most);
  EXPECT_LT(most / least - 1, .006);
}

/// One frame is the same to the last bit however often it is drawn: the light of hundreds that lie over one another is always summed in one order.
TEST_F(LinesGlow, IsTheSameEachTime) {
  Shot s = black();
  s.steps = 8;
  Strand l = glowing({}, 1.5, 24, .3);
  l.light = true, l.covers = false;
  double r = .5;
  const auto next = [&](double from, double to) { return r = std::fmod(r * 9301.7 + .49297, 1.), from + r * (to - from); };
  for (int k = 0; k < 900; ++k) {
    const double x = next(20, 300), y = next(15, 165), z = next(7, 12);
    l.from.push_back(seen_at(kWide, x, y, z)), l.from.push_back(seen_at(kWide, x + next(-15, 15), y + next(-15, 15), z + next(-1, 1)));
    l.ids.insert(l.ids.end(), 2, k);
  }
  l.to = moved(l.from, [](D3 p) { return p + D3{.3, .1, 0}; });
  s.strands = {l};
  for (const How how : {How::Views, How::Steps}) {
    const Picture first = picture(s, "same", how);
    for (int k = 0; k < 4; ++k) {
      const Picture again = picture(s, "same", how);
      ASSERT_FALSE(HasFatalFailure());
      EXPECT_TRUE(again == first);
    }
  }
}

/// Of a line that is drawn on within the shutter the glow comes as the line does.
TEST_F(LinesGlow, OfALineThatIsDrawnOn) {
  constexpr double first = .3, more = .25;
  const auto shot = [&](double to, double grows) {
    Shot s = black();
    // Two pieces of about one length, for a share of it is counted by rows and how far the line is there goes evenly along it while the shutter is open.
    Strand l = glowing({seen_at(kWide, 30, 60, 9), seen_at(kWide, 158, 77, 9), seen_at(kWide, 286, 120, 9)}, 2, 20, 1.2, {0, 0, 0});
    l.covers = false, l.glow = S::LineGlow::Stated, l.glow_colour = {.9, .5, .15};
    l.part = {0, to}, l.grows = grows;
    if (grows > 0) s.steps = 8;
    s.strands = {l};
    return s;
  };
  Picture want;
  constexpr int many = 40;
  for (int k = 0; k < many; ++k) {
    const Picture one = picture(shot(first + more * (k + .5) / many, 0), "drawn-on-still");
    ASSERT_FALSE(HasFatalFailure());
    want.resize(one.size());
    for (std::size_t i = 0; i < one.size(); ++i) want[i] += one[i] / many;
  }
  for (const How how : {How::Steps, How::Views}) {
    const Shot s = shot(first, more);
    const double off = apart(s, picture(s, "drawn-on", how), want);
    std::printf("drawn on: off by %.3f at the most\n", off);
    EXPECT_LT(off, .03);
  }
}

/// One that thins out at one end and fades at the other glows in between by what it is there, of however many rows it is made.
TEST_F(LinesGlow, OfALineThatThinsOut) {
  const auto shot = [](U rows) {
    Shot s = black();
    Strand l = glowing({}, 6, 24, 1);
    for (U k = 0; k < rows; ++k) {
      const double t = double(k) / (rows - 1);
      l.from.push_back(seen_at(kWide, 30 + 260 * t, 60 + 60 * t, 9)), l.widths.push_back(t), l.alphas.push_back(1 - t), l.colours.push_back({1, 1, 1});
    }
    s.strands = {l};
    return s;
  };
  const Picture few = picture(shot(2), "thins-2"), many = picture(shot(65), "thins-65");
  ASSERT_FALSE(HasFatalFailure());
  const double off = apart(shot(2), few, many);
  std::printf("a line that thins out: off by %.3f at the most, %.3f in its middle\n", off, srgb(at(shot(2), many, 160, 100)[1]));
  EXPECT_LT(off, .03);
  EXPECT_GT(srgb(at(shot(2), many, 160, 100)[1]), .05);
}

/// A straight line seen from its end glows as a dot does, of however many rows it is made.
TEST_F(LinesGlow, OfALineSeenFromItsEnd) {
  const auto light = [&](U rows) {
    Shot s = black();
    Strand l = glowing({}, 12, 40, 2);
    for (U k = 0; k < rows; ++k) l.from.push_back(seen_at(kWide, 160, 90, rows > 1 ? 8 + 2. * k / (rows - 1) : 9));
    l.dots = rows == 1;
    s.strands = {l};
    return srgb(at(s, picture(s, "end-on-" + std::to_string(rows)), 170, 90)[1]);
  };
  const double dot = light(1), two = light(2), many = light(17);
  ASSERT_FALSE(HasFatalFailure());
  std::printf("a dot %.3f, a line of two rows from its end %.3f, of seventeen %.3f\n", dot, two, many);
  EXPECT_GT(dot, .05);
  EXPECT_NEAR(two, dot, .02);
  EXPECT_NEAR(many, dot, .02);
}

/// A line that goes by, before a wall and behind it.
Shot walled(bool lit) {
  Shot s = black();
  s.steps = 8, s.ground = {.02, .02, .03};
  const D3 a = seen_at(kWide, 150, 170, 7), b = seen_at(kWide, 330, 170, 7), d = seen_at(kWide, 150, 10, 7);
  s.panels = {{.at = a, .u = b - a, .v = d - a, .colour = lit ? D3{.2, .25, .3} : D3{.05, .1, .15}, .lit = lit}};
  s.strands = {glowing({seen_at(kWide, 20, 60, 9), seen_at(kWide, 300, 60, 9)}, 3, 24, 2), glowing({seen_at(kWide, 20, 130, 6), seen_at(kWide, 300, 130, 6)}, 3, 24, 2, {.2, .6, .9})};
  for (Strand& l : s.strands) l.light = lit;
  return s;
}
TEST_F(LinesGlow, IsHiddenPlaceByPlace) {
  for (const bool lit : {false, true})
    for (const How how : {How::Steps, How::Views}) {
      Shot s = walled(lit);
      if (how == How::Views) s.panels[0].goes = {.02, 0, 0};
      Shot bare = s;
      bare.strands.clear();
      const Picture got = picture(s, lit ? "wall-lit" : "wall", how), without = picture(bare, "wall-bare", how);
      ASSERT_FALSE(HasFatalFailure());
      const auto more = [&](double x, double y) { return srgb(at(s, got, x, y)[1]) - srgb(at(s, without, x, y)[1]); };
      EXPECT_GT(more(60, 66), .15);         // beside the wall
      EXPECT_NEAR(more(260, 66), 0, .004);  // on it, before the line that is behind
      EXPECT_GT(more(260, 136), .08);       // and of the one before it
      EXPECT_GT(more(60, 136), .15);
    }
}

/// What stands before it and is transparent dims it, a pane of glass and a drawing that lies in the scene; a whole one hides it; and mist takes of it as of its line.
/// What such a thing shows itself lies over it and is none of what the glow lies on.
TEST_F(LinesGlow, IsDimmedByWhatIsBeforeIt) {
  for (const bool card : {false, true})
    for (const auto& [alpha, paint] : {std::pair{.5, 0.}, {.5, .9}, {1., 0.}}) {
      Picture got[2];
      for (const How how : {How::Steps, How::Views}) {
        Shot s = black();
        s.steps = 8;
        const D3 a = seen_at(kWide, 160, 170, 6), b = seen_at(kWide, 330, 170, 6), d = seen_at(kWide, 160, 10, 6);
        s.panels = {{.at = card ? d : a, .u = b - a, .v = card ? a - d : d - a, .colour = {paint, paint, paint}, .alpha = alpha, .goes = {.02, 0, 0}, .card = card}};
        s.strands = {glowing({seen_at(kWide, 20, 90, 9), seen_at(kWide, 300, 90, 9)}, 3, 24, 2)};
        got[int(how)] = picture(s, std::string(card ? "card" : "glass") + (alpha < 1 ? paint > 0 ? "-white" : "" : "-whole"), how);
        ASSERT_FALSE(HasFatalFailure());
        const double beside = srgb(at(s, got[int(how)], 80, 97)[1]), before = srgb(at(s, got[int(how)], 230, 97)[1]);
        std::printf("%s of %.1f and %.1f, %s: %.3f of %.3f\n", card ? "card" : "glass", alpha, paint, how == How::Views ? "two views" : "steps", before, beside);
        EXPECT_GT(beside, .2);
        if (paint > 0) EXPECT_GT(before, .6);
        else if (alpha < 1) EXPECT_NEAR(before / beside, .62, .16);
        else EXPECT_LT(before, .008);
      }
      const double off = apart(black(), got[0], got[1], [](double x, double y) { return std::fabs(y - 90) > 4 && std::fabs(x - 161) > 3 && std::fabs(y - 90) < 78; });
      std::printf("steps and two views: %.3f apart\n", off);
      EXPECT_LT(off, .03);
    }
  Shot s = black();
  s.strands = {glowing({seen_at(kWide, 20, 90, 9), seen_at(kWide, 300, 90, 9)}, 3, 24, 2)};
  const Picture clear = picture(s, "clear");
  s.mist = .1, s.mist_colour = {0, 0, 0};
  const Picture misty = picture(s, "mist");
  ASSERT_FALSE(HasFatalFailure());
  const double left = at(s, misty, 160, 97)[1] / at(s, clear, 160, 97)[1];
  std::printf("behind mist: %.3f, for %.3f\n", left, std::exp(-.9));
  EXPECT_NEAR(left, std::exp(-.9), .06);
}

/// A line that lies on what it glows on has its light whole on both sides.
TEST_F(LinesGlow, IsWholeOnWhatItsLineLiesOn) {
  for (const How how : {How::Steps, How::Views}) {
    Shot s = black();
    s.steps = 8, s.ground = {0, 0, 0};
    constexpr double top = 30, bottom = 176, near = 6, far = 22;  // a floor that goes from edge to edge
    const auto on = [&](double x, double y) { return seen_at(kWide, x, y, 1 / (1 / near + (1 / far - 1 / near) * (bottom - y) / (bottom - top))); };
    const D3 a = on(-640, bottom), b = on(960, bottom), d = a + on(160, top) - on(160, bottom);
    s.panels = {{a, b - a, d - a, {.03, .03, .03}}};
    if (how == How::Views) s.panels[0].goes = {.05, 0, 0};
    s.strands = {glowing({on(20, 100), on(300, 100)}, 2, 24), glowing({on(60, 60), on(250, 170)}, 2, 24)};
    Shot high = s;  // the same light with nothing under it
    high.panels.clear();
    if (how == How::Views) high.panels = {{seen_at(kWide, 2, 6, 9), {.01, 0, 0}, {0, .01, 0}, {.1, .1, .1}, 1, {.05, 0, 0}}};
    const Picture got = picture(s, "floor", how), alone = picture(high, "floor-none", how);
    ASSERT_FALSE(HasFatalFailure());
    double most = 0;
    for (U y = 45; y < 165; ++y)
      for (U x = 20; x < 300; ++x) {
        const double want = std::min(linear(.0) + .03 + at(s, alone, x, y)[1] * .97, 1.);  // of light that is shown, over what is
        // Not on the lines themselves, half of which a view that is drawn step by step may put into the floor.
        if (std::fabs(y + .5 - 100) > 3 && std::fabs(y + .5 - 60 - (x + .5 - 60) * 110 / 190) > 4) most = std::max(most, std::fabs(srgb(want) - srgb(at(s, got, x, y)[1])));
      }
    std::printf("on a floor off by %.3f at the most\n", most);
    EXPECT_LT(most, .05);
    // And on a ball, round which it goes.
    Shot round = black();
    round.steps = 8;
    round.balls = {{{0, 0, 0}, 1.5, {.03, .03, .03}, how == How::Views ? D3{.02, 0, 0} : D3{}}};
    Strand l = glowing({}, 2, 20);
    for (U k = 0; k <= 40; ++k) {
      const double t = -1.2 + 2.4 * k / 40;
      l.from.push_back({1.51 * std::cos(.3) * std::sin(t), 1.51 * std::sin(.3), 1.51 * std::cos(.3) * std::cos(t)});
    }
    round.strands = {l};
    Shot free = round;
    free.balls.clear();
    if (how == How::Views) free.panels = high.panels;
    const Picture ball = picture(round, "ball", how), none = picture(free, "ball-none", how);
    ASSERT_FALSE(HasFatalFailure());
    for (const double dy : {-14., -9., 9., 14.}) {
      const double y = 90 - std::sin(.3) * 1.51 / (9 - 1.51 * std::cos(.3)) * 90 / std::tan(kFov / 2) + dy;
      const double want = srgb(.03 + .97 * at(round, none, 160, y)[1]), its = srgb(at(round, ball, 160, y)[1]);
      std::printf("on a ball %+.0f px beside it: %.3f, alone %.3f\n", dy, its, want);
      EXPECT_NEAR(its, want, .05) << dy;
    }
  }
}

/// In motion it is the mean of what it is at each moment: of one that goes by, that turns, that goes along itself, and of a dot.
TEST_F(LinesGlow, IsSmearedWithItsLine) {
  struct Goes {
    const char* name;
    D2 b0, c0, b1, c1;
  };
  const struct {
    Goes of;
    double width, bright, allowed;
  } them[] = {{{"by", {60, 30}, {90, 150}, {180, 30}, {210, 150}}, 2, 1.5, .02},
              {{"bright", {60, 30}, {90, 150}, {180, 30}, {210, 150}}, 4, 3, .15},  // brighter than white, which a picture of each moment shows as white: so past its ends too
              {{"turns", {80, 40}, {240, 140}, {150, 20}, {170, 160}}, 2, 1.5, .03},
              {{"along", {60, 60}, {90, 72}, {190, 112}, {220, 124}}, 3, 1, .02},
              {{"dot", {60, 50}, {60, 50}, {180, 130}, {180, 130}}, 6, 1.5, .02},
              {{"parting", {60, 40}, {84, 40}, {60, 140}, {180, 140}}, 3, 1, .05},
              {{"corner", {60, 50}, {76, 50}, {120, 130}, {104, 130}}, 4, 1, .11}};  // whose length goes through none, and its glow is taken to be that of one length
  for (const auto& [of, width, bright, allowed] : them) {
    const auto shot = [&](double from, double to) {
      Shot s = black();
      const auto line = [&](double t) {
        const auto at = [&](D2 a, D2 b) { return seen_at(kWide, a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), 9); };
        return std::vector<D3>{at(of.b0, of.b1), at(of.c0, of.c1)};
      };
      Strand l = glowing(line(from), width, 16, bright, {0, 0, 0});  // its light alone, for that is smooth from one still picture to the next
      l.covers = false, l.glow = S::LineGlow::Stated, l.glow_colour = {.9, .5, .15};
      if (from != to) l.to = line(to), s.steps = 8;
      s.strands = {l};
      return s;
    };
    Picture want;
    constexpr int many = 40;
    for (int k = 0; k < many; ++k) {
      const double t = (k + .5) / many;
      const Picture one = picture(shot(t, t), std::string("still-") + of.name);
      ASSERT_FALSE(HasFatalFailure());
      want.resize(one.size());
      for (std::size_t i = 0; i < one.size(); ++i) want[i] += one[i] / many;
    }
    if (const char* dir = std::getenv("PLD_LINES_PICTURES"))
      if (std::FILE* f = std::fopen((std::string(dir) + "/glow-mean-" + of.name + ".ppm").c_str(), "wb")) {
        std::fprintf(f, "P6\n%u %u\n255\n", kWide.width, kWide.height);
        for (const double x : want) std::fputc(int(srgb(x) * 255 + .5), f);
        std::fclose(f);
      }
    for (const How how : {How::Steps, How::Views}) {
      const Shot s = shot(0, 1);
      const double off = apart(s, picture(s, std::string("smeared-") + of.name, how), want);
      std::printf("smeared, %s: off by %.3f at the most\n", of.name, off);
      EXPECT_LT(off, allowed) << of.name;
    }
  }
}

/// A scene at rest looks the same when something far off begins to move: its shutter is looked up in two views from then on.
TEST_F(LinesGlow, DoesNotLeapWhenSomethingMoves) {
  for (const bool light : {false, true}) {
    Shot s = walled(light);
    s.steps = 1;
    const D3 a = seen_at(kWide, 6, 170, 9), b = seen_at(kWide, 12, 170, 9), d = seen_at(kWide, 6, 160, 9);
    s.panels.push_back({.at = a, .u = b - a, .v = d - a, .colour = {.3, .3, .3}});
    const Picture still = picture(s, light ? "rest-light" : "rest");
    s.steps = 8, s.panels[1].goes = {.02, 0, 0};
    for (const How how : {How::Steps, How::Views}) {
      const Picture goes = picture(s, light ? "rest-light" : "rest", how);
      ASSERT_FALSE(HasFatalFailure());
      const double off = apart(s, still, goes, [](double x, double y) { return x > 24 && std::fabs(x - 150) > 2 && std::fabs(y - 10) > 2 && std::fabs(y - 170) > 2; });
      std::printf("%s, %s: off by %.3f\n", light ? "light" : "shown", how == How::Views ? "two views" : "steps", off);
      EXPECT_LT(off, .02);
    }
  }
}

/// A line that goes by over what is all but black hides its own light as evenly as over nothing: not by when a trace of light is behind it.
TEST_F(LinesGlow, IsHiddenEvenlyOverAllButBlack) {
  for (const bool light : {false, true}) {
    const auto shot = [&](double trace) {
      Shot s = black();
      Strand l = glowing({seen_at(kWide, 30, 60, 9), seen_at(kWide, 290, 90, 9)}, 9, 16, 1.5);
      l.light = light, l.to = {seen_at(kWide, 30, 78, 9), seen_at(kWide, 290, 108, 9)};
      const D3 a = seen_at(kWide, 60, 170, 11), b = seen_at(kWide, 160, 170, 11), d = seen_at(kWide, 60, 10, 11), goes = seen_at(kWide, 150, 170, 11) - a;
      s.strands = {l}, s.steps = 8, s.panels = {{.at = a, .u = b - a, .v = d - a, .colour = {trace, trace, trace}, .goes = goes, .lit = true}};
      return s;
    };
    const Picture none = picture(shot(0), light ? "black-light" : "black", How::Views), some = picture(shot(3e-4), light ? "trace-light" : "trace", How::Views);
    ASSERT_FALSE(HasFatalFailure());
    const double off = apart(shot(0), none, some);
    std::printf("over a trace of light, %s: off by %.3f\n", light ? "light" : "shown", off);
    EXPECT_LT(off, .02);
  }
}

/// Counted in units of space it is as wide as that is there.
TEST_F(LinesGlow, OfSpaceIsAsWideAsThatIs) {
  const double each = 180 / 2. / std::tan(kFov / 2) / 9;  // px of a unit, 9 away
  Shot frame = black(), space = black();
  frame.strands = {glowing({seen_at(kWide, 40, 60, 9), seen_at(kWide, 280, 120, 9)}, 3, 30)};
  space.strands = frame.strands;
  space.strands[0].thick = true, space.strands[0].px = 3 / each, space.strands[0].spreads = 30 / each;
  const double off = apart(frame, picture(frame, "of-the-frame"), picture(space, "of-space"));
  std::printf("of space, off by %.3f\n", off);
  EXPECT_LT(off, .012);
  // One that goes into the depth narrows as it does.
  space.strands[0].from = {seen_at(kWide, 40, 150, 5), seen_at(kWide, 280, 40, 40)};
  picture(space, "into-the-depth");
}

/// A line that sends nothing itself may glow all the same, in a colour of its own.
TEST_F(LinesGlow, OfALineThatSendsNothing) {
  Shot s = black();
  Strand l = glowing({seen_at(kWide, 40, 60, 9), seen_at(kWide, 280, 120, 9)}, 2, 24, 1, {0, 0, 0});
  l.light = true, l.covers = false, l.glow = S::LineGlow::Stated, l.glow_colour = {.2, .8, 2};
  s.strands = {l};
  const Picture p = picture(s, "alone");
  ASSERT_FALSE(HasFatalFailure());
  EXPECT_GT(srgb(at(s, p, 160, 96)[2]), .25);
  EXPECT_GT(at(s, p, 160, 96)[2], at(s, p, 160, 96)[0]);
}

TEST_F(LinesGlow, OfCopies) {
  Shot s = black(), each = black();
  Strand l = glowing({{-1, -.3, 0}, {1, .3, 0}}, 2, 20);
  s.strands = {l};
  s.copies = {{{-2, 1, 0}, .5, 1}, {{2, -1, 1}, 1.5, .7}, {{0, 0, -2}, 0, 1.2}};
  for (const Copy& c : s.copies) {
    Strand own = l;
    own.from = moved(l.from, [&](D3 p) { return c.at + c.size * D3{p[0] * std::cos(c.turn) - p[1] * std::sin(c.turn), p[0] * std::sin(c.turn) + p[1] * std::cos(c.turn), p[2]}; });
    each.strands.push_back(own);
  }
  EXPECT_LT(apart(s, picture(s, "copies"), picture(each, "copies-each")), .012);
}

/// One that is there for half of the shutter has half of its light.
TEST_F(LinesGlow, ThatComesInTheShutter) {
  Shot s = black();
  s.steps = 8;
  s.strands = {glowing({seen_at(kWide, 40, 60, 9), seen_at(kWide, 280, 120, 9)}, 2, 24)};
  const Picture whole = picture(s, "whole");
  s.strands[0].during = {.5, 1};
  for (const How how : {How::Steps, How::Views}) {
    const Picture half = picture(s, "half", how);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_NEAR(at(s, half, 160, 104)[0] / at(s, whole, 160, 104)[0], .5, .04);
  }
}

/// Who has no glow pays for none: the light round lines is made and laid only where one glows.
TEST_F(LinesGlow, IsMadeWhereALineGlowsAlone) {
  using Counts = std::map<std::string, int>;
  const auto counts = [&](const Shot& s, bool views) {
    const auto made = std::make_shared<Counts>();
    const char* const kinds[] = {view3d::kLinesHalo, view3d::kHaloAsks, view3d::kLinesDrawn, view3d::kLinesDrawnGlow};
    std::vector<std::uint8_t> out;
    drawn(s, device, out,
          {.views = views,
           .registry =
               [&](const graph::RegistrySnapshot& base) {
                 graph::Registry r(base);
                 std::string why;
                 for (const std::string kind : kinds) {
                   if (!r.implementation(kind, kind)) continue;
                   graph::Implementation i = *r.implementation(kind, kind);
                   i.id = i.group = kind + ".counted";
                   i.exec.plan = [=, plan = i.exec.plan](std::span<const graph::NodeShape> nodes, const graph::PlanContext& pc) { return ++(*made)[kind], plan(nodes, pc); };
                   EXPECT_TRUE(r.add_implementation(std::move(i), &why)) << why;
                 }
                 return r.freeze(&why);
               },
           .preset =
               [&](S::PresetT& p) {
                 for (auto& line : p.class_preferences)
                   if (std::ranges::contains(kinds, line->node)) line->implementations = {line->node + ".counted"};
               }});
    return *made;
  };
  Shot s = walled(false);
  for (const bool glows : {true, false}) {
    if (!glows)
      for (Strand& l : s.strands) l.glow = S::LineGlow::None;
    s.steps = 8, s.panels[0].goes = {.02, 0, 0};
    const Counts views = counts(s, true), steps = counts(s, false);
    s.steps = 1;
    const Counts still = counts(s, false);
    ASSERT_FALSE(HasFatalFailure());
    if (glows) {
      EXPECT_EQ(views, (Counts{{view3d::kLinesHalo, 1}, {view3d::kHaloAsks, 1}, {view3d::kLinesDrawnGlow, 1}}));
      EXPECT_EQ(steps, (Counts{{view3d::kLinesHalo, 1}}));
      EXPECT_EQ(still, steps);
    } else {
      EXPECT_EQ(views, (Counts{{view3d::kLinesDrawn, 1}}));
      EXPECT_TRUE(steps.empty() && still.empty());
    }
  }
}

/// To look at: a neon arc over a floor, a helix, rain, and a way round a globe.
TEST_F(LinesGlow, Pictures) {
  if (!std::getenv("PLD_LINES_PICTURES")) GTEST_SKIP() << "they are to be looked at";
  const Shape shape{1280, 720};
  const double px = 720 / 180.;
  {
    Shot s = black(shape);
    s.ground = {.01, .012, .02};
    const auto on = [&](double x, double y) { return seen_at(shape, x, y, 1 / (1 / 6. + (1 / 30. - 1 / 6.) * (720 - y) / 460)); };
    const D3 a = on(-2560, 720), b = on(3840, 720), d = a + on(640, 260) - on(640, 720);
    s.panels = {{a, b - a, d - a, {.03, .035, .045}}};
    Strand l = glowing({}, 5, 20 * px, 1, {1, .16, .3});
    l.light = true, l.colour = {3, .5, .9};
    const D3 left = on(420, 560), right = on(900, 500);
    for (U k = 0; k <= 60; ++k) {
      const double t = k / 60.;
      l.from.push_back(mix(left, right, t) + D3{0, 5.4 * t * (1 - t), 0});
    }
    Strand ground = glowing({on(200, 640), on(1100, 600), on(1000, 420)}, 4, 14 * px, 1, {.2, .7, 1});
    s.strands = {l, ground};
    picture(s, "arc");
    s.steps = 8, s.panels[0].goes = {.02, 0, 0};
    picture(s, "arc", How::Views);
  }
  for (const double bright : {0., 1., 3.}) {  // a wave and a straight one, to be laid beside the blurred picture of them that 2D adds
    Shot s = black(shape);
    const D3 blue{linear(.184), linear(.608), 1};
    Strand wave = glowing({}, 4, .148 * 90, bright, blue), line = glowing({seen_at(shape, 840, 80, 9), seen_at(shape, 1200, 240, 9)}, 4, .148 * 90, bright, blue);
    for (U k = 0; k <= 400; ++k) {
      const double t = k / 400.;
      wave.from.push_back(seen_at(shape, 120 + 1040 * t, 360 + 180 * std::sin(2 * kPi * 2.2 * t) * std::cos(1.3 * t), 9));
    }
    if (bright == 0) wave.glow = line.glow = S::LineGlow::None;
    s.strands = {wave, line};
    picture(s, "wave" + std::to_string(int(bright)));
  }
  {
    Shot s = black(shape);
    s.ground = {.02, .02, .035};
    Strand l = glowing({}, 4, 16 * px, 1, {.25, .8, 1});
    for (U k = 0; k <= 600; ++k) {
      const double t = k / 600., a = 2 * kPi * 6 * t;
      l.from.push_back({-4 + 8 * t, 1.3 * std::sin(a), 1.3 * std::cos(a)});
    }
    s.strands = {l};
    picture(s, "helix");
  }
  {
    Shot s = black(shape);
    s.ground = {.015, .02, .03}, s.steps = 8;
    Strand l = glowing({}, 1.2, 5 * px, 3, {.6, .75, 1});
    std::srand(4);
    const auto any = [] { return std::rand() / double(RAND_MAX); };
    for (U k = 0; k < 1500; ++k) {
      const D3 p{-9 + 18 * any(), -5 + 10 * any(), -8 + 12 * any()}, by{.03, -.45, 0};
      l.ids.push_back(k), l.ids.push_back(k);
      l.from.push_back(p), l.from.push_back(p + D3{.01, -.12, 0});
      l.to.push_back(p + by), l.to.push_back(p + by + D3{.01, -.12, 0});
    }
    s.strands = {l};
    picture(s, "rain", How::Views);
  }
  {
    Shot s = black(shape);
    s.ground = {.01, .01, .02}, s.balls = {{{0, 0, 0}, 1.9, {.05, .09, .16}}};
    Strand l = glowing({}, 4, 14 * px, 1, {1, .6, .15});
    for (U k = 0; k <= 160; ++k) {
      const double a = 2 * kPi * k / 160 * 1.6, r = 1.93 + .5 * k / 160;
      const D3 p{r * std::sin(a), 0, r * std::cos(a)};
      l.from.push_back({p[0] * .94 - .34 * p[1], .34 * p[0] + .94 * p[1] + .25 * p[2], p[2]});
    }
    s.strands = {l};
    picture(s, "globe");
  }
}

}  // namespace
}  // namespace palladion::render::source::test
