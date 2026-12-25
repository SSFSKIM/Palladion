// The plan of whole shots, looked at in every one of its instants: names on a ball that turns, a thing that comes near,
// cuts. The same is asked of drawn pictures in python/palladion (its test of labels).
#include "palladion/names/plan.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

namespace palladion::names {
namespace {

constexpr double kPi = std::numbers::pi;

/// `n` places spread over a ball of `radius` that turns `turns` times, seen from the front; one behind is Hidden.
Shot turning(std::size_t n, double seconds, double turns, double radius = 2.4) {
  Shot s;
  s.instants = std::size_t(seconds * s.rate);
  s.area = {-6.85, -3.75, 6.85, 3.75};
  for (std::size_t k = 0; k < n; ++k) {
    const double z = 1 - 2 * (double(k) + .5) / double(n), a = 2.399963 * double(k), r = std::sqrt(1 - z * z);
    Word w{.9 + .13 * double(k * 7 % 10), .34, {{}}, {}};
    for (std::size_t t = 0; t < s.instants; ++t) {
      const double b = a + 2 * kPi * turns * double(t) / double(s.instants);
      w.places[0].at.push_back({radius * r * std::cos(b), radius * z + .3 * std::sin(b)});
      w.places[0].sight.push_back(std::sin(b) < 0 ? Sight::Seen : Sight::Hidden);
    }
    s.words.push_back(w);
  }
  s.reach.assign(s.instants, {-radius, -radius, radius, radius});
  return s;
}

struct Standing {
  std::size_t word;
  int side;
  double strength;
  Vec2 at;
  Area box;
};

std::vector<Standing> standing(const Shot& s, const Planned& p, double t) {
  std::vector<Standing> out;
  for (std::size_t w = 0; w < p.words.size(); ++w)
    for (const Piece& q : p.words[w].pieces) {
      const double k = q.shown.at(t, s.rate);
      if (!(k > .02)) continue;
      const Vec2 v = q.where(t);
      const double wide = s.words[w].width, tall = s.words[w].height;
      const double x = q.side > 0 ? v[0] : q.side < 0 ? v[0] - wide : v[0] - wide / 2;
      out.push_back({w, q.side, k, v, {x, v[1] - tall / 2, x + wide, v[1] + tall / 2}});
    }
  return out;
}

/// No two names touch, none leaves the area by more than `past`, none shows while its place was hidden for long, and in
/// margins none lies on the thing; nor does one go faster than `speed`, but where it comes on elsewhere.
void holds(const Shot& s, const Planned& p, double speed, double past = .001) {
  for (std::size_t t = 0; t < s.instants; ++t) {
    const auto all = standing(s, p, double(t));
    for (std::size_t i = 0; i < all.size(); ++i) {
      const Area& a = all[i].box;
      EXPECT_GE(a.left, s.area.left - past) << t;
      EXPECT_LE(a.right, s.area.right + past) << t;
      EXPECT_GE(a.low, s.area.low - past) << t;
      EXPECT_LE(a.high, s.area.high + past) << t;
      for (std::size_t j = 0; j < i; ++j) {
        const Area& b = all[j].box;
        EXPECT_FALSE(a.left < b.right && b.left < a.right && a.low < b.high && b.low < a.high)
            << "names " << all[i].word << " and " << all[j].word << " touch at " << t;
      }
    }
  }
  for (const Named& n : p.words)
    for (const Piece& q : n.pieces) {
      ASSERT_EQ(q.at.size(), q.shown.last - q.shown.first);
      for (std::size_t k = 1; k < q.at.size(); ++k)
        EXPECT_LE(std::hypot(q.at[k][0] - q.at[k - 1][0], q.at[k][1] - q.at[k - 1][1]) * s.rate, speed);
    }
}

TEST(Plan, NamesInMarginsOfAThingThatTurns) {
  const Shot s = turning(14, 10, 1);
  const Planned p = plan(s);
  EXPECT_FALSE(p.beside);
  holds(s, p, 1.5);
  std::size_t pieces = 0;
  for (const Named& n : p.words) {
    EXPECT_FALSE(n.pieces.empty());
    pieces += n.pieces.size();
    for (const Piece& q : n.pieces)
      for (const Vec2& v : q.at) EXPECT_GE(std::fabs(v[0]), 2.4 + s.buff - 1e-9) << "clear of the thing";
  }
  EXPECT_LE(pieces, 3 * s.words.size());
  // A name shows only where its place is seen, or was a moment ago.
  for (std::size_t t = 0; t < s.instants; ++t)
    for (const Standing& n : standing(s, p, double(t))) {
      bool seen = false;
      for (std::size_t k = t > 11 ? t - 11 : 0; k <= std::min(t + 11, s.instants - 1); ++k)
        seen = seen || s.words[n.word].places[0].sight[k] == Sight::Seen;
      EXPECT_TRUE(seen) << n.word << " at " << t;
    }
}

TEST(Plan, NoLeadersCrossInMargins) {
  const Shot s = turning(14, 10, 1);
  const Planned p = plan(s);
  int crossed = 0;
  for (std::size_t t = 0; t < s.instants; ++t) {
    const auto all = standing(s, p, double(t));
    const auto turn = [](const Vec2& o, const Vec2& u, const Vec2& v) { return (u[0] - o[0]) * (v[1] - o[1]) - (u[1] - o[1]) * (v[0] - o[0]); };
    for (std::size_t i = 0; i < all.size(); ++i)
      for (std::size_t j = 0; j < i; ++j) {
        const Vec2 a = s.words[all[i].word].places[0].at[t], b{all[i].at[0] - all[i].side * .36, all[i].at[1]};
        const Vec2 c = s.words[all[j].word].places[0].at[t], d{all[j].at[0] - all[j].side * .36, all[j].at[1]};
        crossed += turn(a, b, c) * turn(a, b, d) < 0 && turn(c, d, a) * turn(c, d, b) < 0;
      }
  }
  EXPECT_LE(crossed, int(s.instants) / 20) << "instants at which two cross, summed over the pairs";
}

TEST(Plan, AThingThatFillsTheFrameHasItsNamesBeside) {
  const Shot s = turning(10, 6, .3, 3.6);
  Shot wide = s;
  wide.reach.assign(s.instants, {-6.5, -3.6, 6.5, 3.6});
  const Planned p = plan(wide);
  EXPECT_TRUE(p.beside);
  holds(wide, p, 8, .2);
}

TEST(Plan, BesideNamesGoWithTheirPlaces) {
  Shot s = turning(8, 6, .5);
  s.stand = Stand::Beside;
  const Planned p = plan(s);
  holds(s, p, 8, .2);
  for (std::size_t w = 0; w < s.words.size(); ++w)
    for (const Piece& q : p.words[w].pieces)
      for (std::size_t k = 0; k < q.at.size(); ++k) {
        const Vec2 at = s.words[w].places[0].at[q.shown.first + k];
        EXPECT_LE(std::hypot(q.at[k][0] - at[0], q.at[k][1] - at[1]), 2);
      }
}

TEST(Plan, BesideNamesMoveOverInSight) {
  // One goes up past another on its right side, whose name has to leave its seat for one near it.
  Shot s;
  s.instants = 600, s.area = {-6.85, -3.75, 6.85, 3.75}, s.stand = Stand::Beside;
  for (int w = 0; w < 2; ++w) {
    Word word{1, .34, {{}}, {}};
    for (std::size_t t = 0; t < 600; ++t)
      word.places[0].at.push_back(w ? Vec2{2, 0} : Vec2{2.9, -2 + 2 * std::min(std::max(double(t) - 210, 0.) / 90, 1.)}), word.places[0].sight.push_back(Sight::Seen);
    s.words.push_back(word);
  }
  s.reach.assign(600, {-3, -2, 3, 2});
  const Planned p = plan(s);
  holds(s, p, 3);
  ASSERT_EQ(p.words[1].pieces.size(), 1u);
  const Piece& q = p.words[1].pieces[0];
  EXPECT_GT(std::hypot(q.at.back()[0] - q.at[0][0], q.at.back()[1] - q.at[0][1]), .3);
}

TEST(Plan, ALaterSetInTheSameMarginsKeepsClearOfTheEarlier) {
  Shot a = turning(8, 3, .3), b = turning(8, 3, .3);
  const Planned first = plan(a);
  for (Word& w : b.words)
    for (Vec2& p : w.places[0].at) p[1] += .05;
  for (std::size_t w = 0; w < first.words.size(); ++w) b.others.push_back(&first.words[w]), b.other_words.push_back(&a.words[w]);
  const Planned second = plan(b);
  std::size_t shown = 0;
  for (std::size_t t = 0; t < a.instants; ++t) {
    const auto x = standing(a, first, double(t)), y = standing(b, second, double(t));
    shown += y.size();
    for (const Standing& i : x)
      for (const Standing& j : y)
        EXPECT_FALSE(i.box.left < j.box.right && j.box.left < i.box.right && i.box.low < j.box.high && j.box.low < i.box.high)
            << "names " << i.word << " and " << j.word << " touch at " << t << ": " << i.side << " " << i.at[1] << " " << i.strength << "; " << j.side << " " << j.at[1] << " " << j.strength;
  }
  EXPECT_GT(shown, 2 * a.instants);
}

TEST(Plan, WhereALeadersEndChangesNothingFlashes) {
  for (const Stand stand : {Stand::Beside, Stand::Margins})
    for (std::size_t at = 31; at < 60; at += 3) {
      Shot s = turning(6, 1, .4);
      s.rate = 60, s.stand = stand;
      for (Word& w : s.words) w.breaks = {at, at + 17};
      for (const Named& n : plan(s).words)
        for (const Piece& p : n.pieces)
          if (p.shown.first > 0 && p.shown.last < s.instants) EXPECT_GE(p.shown.last - p.shown.first, 12u) << at;
      Shot whole = s;
      for (Word& w : whole.words) w.places[0].sight.assign(s.instants, Sight::Seen);
      for (const Named& n : plan(whole).words)
        for (const Piece& p : n.pieces) EXPECT_TRUE(p.shown.last <= at || p.shown.first >= at) << "one end of its leader for each";
    }
}

TEST(Plan, OnItsPlaceTheFirstNameStaysWhereTwoDoNotFit) {
  Shot s;
  s.instants = 90, s.area = {-6.85, -3.75, 6.85, 3.75}, s.stand = Stand::On;
  for (const double x : {0., .3, 4.}) {
    Word w{1.2, .34, {{}}, {}};
    w.places[0].at.assign(90, {x, 0}), w.places[0].sight.assign(90, Sight::Seen);
    s.words.push_back(w);
  }
  s.words[2].places[0].room.assign(90, .5);  // too small for it
  const Planned p = plan(s);
  ASSERT_EQ(p.words[0].pieces.size(), 1u);
  EXPECT_EQ(p.words[0].pieces[0].side, 0);
  EXPECT_NEAR(p.words[0].pieces[0].at[40][0], 0, 1e-9);
  EXPECT_TRUE(p.words[1].pieces.empty());
  EXPECT_TRUE(p.words[2].pieces.empty());
}

TEST(Plan, ShortGapsAndGlimpsesAreLeftOut) {
  Shot s;
  s.instants = 300, s.area = {-6.85, -3.75, 6.85, 3.75};
  Word w{1, .34, {{}}, {}};
  w.places[0].at.assign(300, {1, 1}), w.places[0].sight.assign(300, Sight::Seen);
  for (std::size_t t = 50; t < 58; ++t) w.places[0].sight[t] = Sight::Hidden;    // a spoke
  for (std::size_t t = 150; t < 300; ++t) w.places[0].sight[t] = Sight::Hidden;
  for (std::size_t t = 200; t < 212; ++t) w.places[0].sight[t] = Sight::Seen;    // through a gap
  s.words = {w};
  const Planned p = plan(s);
  ASSERT_EQ(p.words[0].pieces.size(), 1u);
  EXPECT_EQ(p.words[0].pieces[0].shown.at(54, 30), 1);
  EXPECT_EQ(p.words[0].pieces[0].shown.at(150, 30), 0) << "gone as its place goes";
  EXPECT_GT(p.words[0].pieces[0].shown.at(147, 30), 0);
  ASSERT_EQ(p.words[0].places[0].size(), 1u);
  s.keeps_hidden = true;
  const Planned kept = plan(s);
  ASSERT_EQ(kept.words[0].pieces.size(), 1u);
  EXPECT_EQ(kept.words[0].pieces[0].shown.at(299, 30), 1);
  EXPECT_EQ(kept.words[0].places[0].size(), 1u) << "and when it is seen stays known";
}

TEST(Plan, AtACutNamesChangeAtOnce) {
  Shot a = turning(8, 3, .1), b = turning(8, 3, -.1);
  for (std::size_t w = 0; w < a.words.size(); ++w) {
    Place &p = a.words[w].places[0], &q = b.words[(w + 3) % 8].places[0];
    p.at.insert(p.at.end(), q.at.begin(), q.at.end()), p.sight.insert(p.sight.end(), q.sight.begin(), q.sight.end());
  }
  a.reach.insert(a.reach.end(), b.reach.begin(), b.reach.end());
  a.instants *= 2, a.cuts = {90};
  const Planned p = plan(a);
  holds(a, p, 1.5);
  for (const Named& n : p.words)
    for (const Piece& q : n.pieces) {
      EXPECT_FALSE(q.shown.first < 90 && q.shown.last > 90);
      if (q.shown.first == 90) EXPECT_EQ(q.shown.at(90, 30), 1);
      if (q.shown.last == 90) EXPECT_EQ(q.shown.at(89.9, 30), 1);
    }
}

TEST(Plan, MoreNamesThanTheMarginsHoldLeaveTheLastOut) {
  Shot s = turning(60, 4, 0);
  for (Word& w : s.words) std::fill(w.places[0].sight.begin(), w.places[0].sight.end(), Sight::Seen);
  const Planned p = plan(s);
  holds(s, p, 1.5);
  EXPECT_FALSE(p.words[0].pieces.empty());
  std::size_t shown = 0;
  for (const Named& n : p.words) shown += !n.pieces.empty();
  EXPECT_GE(shown, 28u);
  EXPECT_LE(shown, 32u);
}

TEST(Plan, APlaceThatIsOutLeadsNothingAstray) {
  Shot s = turning(6, 6, .2);
  for (Word& w : s.words)
    for (std::size_t t = 60; t < 90; ++t) w.places[0].at[t] = {NAN, 1e30}, w.places[0].sight[t] = Sight::Out;
  holds(s, plan(s), 1.5);
  EXPECT_TRUE(plan(Shot{}).words.empty());
}

}  // namespace
}  // namespace palladion::names
