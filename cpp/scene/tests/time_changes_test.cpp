// When a value that a table plays over the time changes (time_changes.h, the plan's D22): between two instants that the
// rule gives no change for, the evaluator's own program gives the same bits, and where a table goes from one sample to
// another the way between them counts as changing. A scene played from tables shares what stands, in every mode.
#include <algorithm>
#include <bit>
#include <cmath>
#include <random>
#include <set>

#include "palladion/eval/resources.h"
#include "corpus.h"
#include "program.h"

namespace palladion::scene::test {
namespace {

using detail::TimeChange;
using detail::TimeChanges;
using eval::ExprOp;
using eval::FrameGrid;

constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min(), kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kSecond = 705'600'000, kFrame = kSecond / 60;

struct Shot {
  eval::Builder b;
  std::uint32_t tables = 0;

  E table(E x, std::vector<double> samples, double from = 0, double to = 2) {
    eval::SampledTable t{from, to, 1, std::move(samples)};
    return b.sampled(std::make_shared<const eval::SampledTable>(std::move(t)), tables++, x);
  }
  /// Its changes, or none where it changes at every instant.
  std::optional<std::vector<TimeChange>> changes(E value) const {
    std::string error;
    const auto facts = eval::validate(b.graph, error);
    EXPECT_EQ(error, "");
    TimeChanges rule(b.graph, facts, kFrame);
    std::vector<TimeChange> out;
    if (!rule.of(std::array{value.id}, out)) return {};
    return out;
  }
  std::uint64_t at(E value, std::int64_t t) const {
    std::string error;
    const std::uint32_t outputs[] = {value.id};
    const auto program = eval::Program::compile(b.graph, outputs, 0, error);
    EXPECT_TRUE(program) << error;
    double v = 0;
    program->evaluate(eval::Point{FrameGrid::seconds(t), {}, {}}, std::span<double>(&v, 1));
    return std::bit_cast<std::uint64_t>(v);
  }
  /// Between two changes the value holds, from the first instant after the one to the last before the other. `beyond`:
  /// how far before the first and after the last is looked.
  void holds(E value, const std::vector<TimeChange>& changes, std::mt19937_64& random, std::int64_t beyond = 4 * kSecond) const {
    std::int64_t from = changes.empty() ? -beyond : changes.front().first - 1 - beyond;
    for (std::size_t k = 0; k <= changes.size(); ++k) {
      const std::int64_t to = k < changes.size() ? changes[k].first - 1 : from + beyond;
      ASSERT_LE(from, to);
      const std::uint64_t want = at(value, from);
      EXPECT_EQ(at(value, to), want) << "from " << from << " to " << to;
      for (int n = 0; n < 20; ++n) EXPECT_EQ(at(value, from + std::int64_t(random() % std::uint64_t(to - from + 1))), want);
      for (std::int64_t near = 1; near < 4 && 2 * near < to - from; ++near) {
        EXPECT_EQ(at(value, from + near), want);
        EXPECT_EQ(at(value, to - near), want);
      }
      if (k < changes.size()) from = changes[k].last;
    }
  }
};

/// 2 s at 60 frames: 0 over 30 frames, up over 30, and there.
std::vector<double> rise() {
  std::vector<double> v(121, 1.0);
  for (int k = 0; k < 60; ++k) v[std::size_t(k)] = k <= 30 ? 0 : (k - 30) / 30.0;
  return v;
}

TEST(SceneTimeChanges, ATableChangesWhereItsSamplesDo) {
  Shot s;
  const auto c = s.changes(s.table(s.b.time(), rise()));
  ASSERT_TRUE(c);
  ASSERT_EQ(c->size(), 1u);
  // The sample at frame 30 itself may be computed a hair before or after it.
  EXPECT_NEAR(double(c->front().first), double(30 * kFrame), 2);
  EXPECT_NEAR(double(c->front().last), double(60 * kFrame), 2);
}

/// A depth times a table: -0 before it goes down. Inside the domain the value there is 0, but at the last such sample's
/// own instant, where it is that sample's -0 and what follows is below it.
TEST(SceneTimeChanges, AZeroOfEitherSignHoldsWhereItsBitsDo) {
  std::mt19937_64 random(3);
  for (const double by : {-2.0, 2.0})
    for (const bool up : {false, true}) {
      Shot s;
      auto v = rise();
      for (double& x : v) x *= by;
      if (up) std::reverse(v.begin(), v.end());
      const E x = s.table(s.b.time(), v);
      const auto c = s.changes(x);
      ASSERT_TRUE(c);
      s.holds(x, *c, random);
    }
}

/// Two stretches that hold different samples have one interval between them, over which the value is on its way: every
/// instant in it is another value, and the interval counts as changing from the first to the last.
TEST(SceneTimeChanges, TheWayFromOneSampleToAnotherIsAChange) {
  Shot s;
  std::vector<double> v(121, 0.25);
  std::fill(v.begin() + 41, v.end(), 2.0);
  const E x = s.table(s.b.time(), v);
  const auto c = s.changes(x);
  ASSERT_TRUE(c);
  ASSERT_EQ(c->size(), 1u);
  EXPECT_NEAR(double(c->front().first), double(40 * kFrame), 2);
  EXPECT_NEAR(double(c->front().last), double(41 * kFrame), 2);
  std::set<std::uint64_t> values;
  for (int k = 0; k <= 16; ++k) values.insert(s.at(x, 40 * kFrame + k * kFrame / 16));
  EXPECT_EQ(values.size(), 17u);
}

/// One table read at different times of its own: an answer for each.
TEST(SceneTimeChanges, EachReaderOfATableHasItsOwnClock) {
  Shot s;
  std::mt19937_64 random(1);
  const auto table = std::make_shared<const eval::SampledTable>(eval::SampledTable{0, 2, 1, rise()});
  const E t = s.b.time();
  const auto of = [&](E x) { return s.b.sampled(table, 0, x); };
  const auto near = [&](E value, double first, double last) {
    const auto c = s.changes(value);
    ASSERT_TRUE(c);
    ASSERT_EQ(c->size(), 1u);
    EXPECT_NEAR(double(c->front().first) / kFrame, first, 1e-6);
    EXPECT_NEAR(double(c->front().last) / kFrame, last, 1e-6);
    s.holds(value, *c, random);
  };
  const E plain = of(t), late = of(t - 1.0), back = of(s.b.constant(3.0) - t), fast = of(t * 4.0), slow = of(t / 3.0 + 0.5);
  near(plain, 30, 60);
  near(late, 90, 120);
  near(back, 120, 150);
  near(fast, 7.5, 15);
  near(slow, 0, 90);
  near(-plain * 3.0 + 1.0, 30, 60);
  const auto both = s.changes(plain + back);
  ASSERT_TRUE(both);
  EXPECT_EQ(both->size(), 2u);
  s.holds(plain + back, *both, random);
}

/// Random tables of stretches and slopes, read at the time through sums, differences, products and quotients.
TEST(SceneTimeChanges, WhatHoldsHasTheSameBits) {
  std::mt19937_64 random(7);
  std::size_t found = 0;
  for (int round = 0; round < 400; ++round) {
    Shot s;
    const auto real = [&](double a, double b) { return std::uniform_real_distribution(a, b)(random); };
    std::vector<double> v;
    while (v.size() < 20 + random() % 400) {
      const bool zero = random() % 4 == 0;
      const double next = real(-3, 3);
      for (std::size_t n = random() % 3 ? 1 + random() % 60 : 1; n--;) v.push_back(!zero ? next : random() % 2 ? 0.0 : -0.0);
    }
    v.resize(std::max<std::size_t>(v.size(), 2));
    E x = s.b.time();
    for (unsigned k = 0; k < random() % 4; ++k) switch (random() % 6) {
        case 0: x = x + real(-3, 3); break;
        case 1: x = x - real(-3, 3); break;
        case 2: x = s.b.constant(real(-3, 3)) - x; break;
        case 3: x = x * real(-3, 3); break;
        case 4: x = x / real(0.3, 3); break;
        default: x = -x;
      }
    const double from = real(-5, 5);
    const E value = s.table(x, v, from, from + real(0.5, 20));
    const auto c = s.changes(value);
    ASSERT_TRUE(c) << "round " << round;
    found += c->size();
    for (std::size_t k = 0; k < c->size(); ++k) {
      EXPECT_LE((*c)[k].first, (*c)[k].last);
      if (k) EXPECT_GT((*c)[k].first, (*c)[k - 1].last);
    }
    s.holds(value, *c, random);
    if (HasFailure()) FAIL() << "round " << round;
  }
  EXPECT_GT(found, 400u);
}

TEST(SceneTimeChanges, WhatFollowsTheTimeOtherwiseChangesAtEveryInstant) {
  Shot s;
  const E t = s.b.time(), x = s.table(t, rise());
  EXPECT_FALSE(s.changes(t));
  EXPECT_FALSE(s.changes(x * t));
  EXPECT_FALSE(s.changes(s.table(sin(t), rise())));
  EXPECT_FALSE(s.changes(s.table(t * t, rise())));
  // A table read at another's value holds where that one does.
  const auto through = s.changes(s.table(x, rise()));
  ASSERT_TRUE(through);
  EXPECT_EQ(through->size(), 1u);
  EXPECT_EQ(s.changes(s.b.constant(1))->size(), 0u);
  EXPECT_EQ(s.changes(s.table(t, std::vector<double>(50, 3.0)))->size(), 0u) << "one value throughout";
  // Between samples of -0 the value is 0: other bits than at the two ends.
  EXPECT_EQ(s.changes(s.table(t, std::vector<double>(50, -0.0)))->size(), 2u);
  // Stretches too short to be worth a run.
  std::vector<double> steps;
  for (int k = 0; k < 121; ++k) steps.push_back(k / 3);
  EXPECT_EQ(s.changes(s.table(t, steps))->size(), 1u);
  // More stretches than are kept: the longest are, however alike.
  for (const int longer : {0, 5}) {
    std::vector<double> many;
    for (int k = 0; k < 1000; ++k) many.insert(many.end(), std::size_t(6 + longer * (k % 10 == 3)), k);
    const auto kept = s.changes(s.table(t, many, 0, double(many.size() - 1) / 60));
    ASSERT_TRUE(kept);
    EXPECT_EQ(kept->size(), TimeChanges::kMost - 1);
    std::int64_t held = 0;  // frames in the stretches between them
    for (std::size_t k = 1; k < kept->size(); ++k) held += (((*kept)[k].first - (*kept)[k - 1].last) * 2 / kFrame + 1) / 2;
    EXPECT_GE(held, longer ? 99 * 10 + 154 * 5 : 254 * 5);
  }
}

/// A shot worked out frame by frame and played from tables: twelve objects in a group that goes down over frames
/// [6, 10) and stands before and after, and six that a table shows from frame 8 on. The camera travels. The samples
/// before it goes down are -0, as such tables have them.
struct Played {
  static constexpr std::int64_t kFrames = 16;
  static constexpr std::uint32_t kMoved = 12, kShown = 6;
  std::unique_ptr<Built> built;
  std::shared_ptr<const OpenedScene> scene;

  Played() {
    Package s;
    Spans span{s, {}};
    const auto camera = s.camera();
    s.tween(camera, P::Translation, span(0, kFrames), constant({0.1, -0.2, 9}), constant({1.3, 0.7, 7.9}));
    s.light();
    const auto play = [&](const std::vector<double>& v) {
      auto bytes = eval::test::sampled_function(0, double(v.size() - 1) / 60, 1, v);
      const auto table = eval::sampled_table(bytes);
      return s.b.sampled(std::make_shared<const eval::SampledTable>(*table), s.resource(std::move(bytes)), s.b.time());
    };
    std::vector<double> down, shows;
    for (int f = 0; f <= kFrames; ++f) down.push_back(-0.3 * std::clamp(f - 6, 0, 4)), shows.push_back(f >= 8);
    const auto rocks = [&](std::uint32_t parent, std::uint32_t n) {
      for (std::uint32_t k = 0; k < n; ++k) s.base(s.mesh(parent), P::Translation, constant({k / 3.0, parent / 7.0, -1}));
    };
    const auto falls = s.group(), shown = s.group();
    s.base(falls, P::Translation, expr({s.b.constant(0).id, s.b.constant(0).id, play(down).id}));
    s.base(shown, P::Visible, expr({play(shows).id}));
    rocks(falls, kMoved);
    rocks(shown, kShown);
    span.finish(kFrames);
    built = build(s, {}, true);
    if (!built) return;
    ir::Diagnostics d;
    scene = OpenedScene::open(built->file, d);
    EXPECT_TRUE(scene) << messages(d);
  }
};

TEST(SceneTimeChanges, WhatATablePlaysIsSharedWhereItStands) {
  const Played y;
  ASSERT_TRUE(y.scene);
  Worker a(y.scene), b(y.scene);
  const auto runs = [&](Worker& w, std::int64_t f, std::uint32_t steps) {
    ir::Diagnostics d;
    std::vector<const Run3*> out;
    const auto got = w.describe(f, {steps}, d);
    EXPECT_TRUE(got) << messages(d);
    for (const Scene3::Placed& p : got->scene3->runs) out.push_back(p.run->serial ? p.run.get() : nullptr);
    return out;
  };
  for (const std::uint32_t steps : {1u, 8u}) {
    const auto before = runs(a, 2, steps);
    ASSERT_FALSE(before.empty());
    EXPECT_NE(before.front(), nullptr);
    for (const std::int64_t f : {1, 5}) EXPECT_EQ(runs(b, f, steps), before) << "frame " << f;
    for (const std::int64_t f : {7, 8, 9}) EXPECT_EQ(runs(b, f, steps).front(), nullptr) << "on its way in frame " << f;
    const auto after = runs(a, 12, steps);
    EXPECT_NE(after.front(), nullptr);
    EXPECT_NE(after.front(), before.front());
    for (const std::int64_t f : {11, 15}) EXPECT_EQ(runs(b, f, steps), after) << "frame " << f;
  }
}

TEST(SceneTimeChanges, AShotPlayedFromTablesIsProductionsInEveryMode) {
  const Played y;
  ASSERT_TRUE(y.scene);
  expect_same("a shot played from tables", *y.built);
}

}  // namespace
}  // namespace palladion::scene::test
