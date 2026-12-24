// When a value that reads the time changes (time_changes.h, the plan's D22): between two instants that the rule gives no
// change for, the evaluator's own program gives the same bits, and where a table goes from one sample to another the way
// between them counts as changing. A scene played from tables, or by ramps and comparisons, shares what stands, in every
// mode.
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

using eval::TimeChange;
using eval::TimeChanges;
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
  /// how far on either side of the first and the last is looked.
  void holds(E value, const std::vector<TimeChange>& changes, std::mt19937_64& random, std::int64_t beyond = 4 * kSecond) const {
    std::int64_t low = 0, high = 0;
    for (const TimeChange& c : changes) {
      EXPECT_LE(c.first, c.last);
      for (const std::int64_t end : {c.first, c.last})
        if (end != kMin && end != kMax) low = std::min(low, end), high = std::max(high, end);
    }
    low -= beyond, high += beyond;
    for (std::size_t k = 0; k <= changes.size(); ++k) {
      if (k > 0 && k < changes.size()) ASSERT_GT(changes[k].first, changes[k - 1].last);
      if ((k > 0 && changes[k - 1].last == kMax) || (k < changes.size() && changes[k].first == kMin)) continue;
      const std::int64_t from = k ? changes[k - 1].last : low, to = k < changes.size() ? changes[k].first - 1 : high;
      ASSERT_LE(from, to);
      const std::uint64_t want = at(value, from);
      EXPECT_EQ(at(value, to), want) << "from " << from << " to " << to;
      for (int n = 0; n < 20; ++n) EXPECT_EQ(at(value, from + std::int64_t(random() % std::uint64_t(to - from + 1))), want);
      for (std::int64_t near = 1; near < 4 && 2 * near < to - from; ++near) {
        EXPECT_EQ(at(value, from + near), want);
        EXPECT_EQ(at(value, to - near), want);
      }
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

/// 0 until `from` seconds and 1 from `rise` seconds after, as authors write it.
E ramp(E t, double from, double rise) {
  eval::Builder& b = *t.b;
  return min(max((t - from) / rise, b.constant(0)), b.constant(1));
}

TEST(SceneTimeChanges, ARampHoldsBeforeItsStartAndAfterItsEnd) {
  Shot s;
  std::mt19937_64 random(11);
  const E t = s.b.time(), one = s.b.constant(1);
  const auto spans = [&](E value, std::vector<std::pair<double, double>> want) {
    const auto c = s.changes(value);
    ASSERT_TRUE(c);
    ASSERT_EQ(c->size(), want.size());
    for (std::size_t k = 0; k < want.size(); ++k) {
      EXPECT_NEAR(double((*c)[k].first) / kSecond, want[k].first, 1e-8);
      EXPECT_NEAR(double((*c)[k].last) / kSecond, want[k].second, 1e-8);
    }
    s.holds(value, *c, random);
  };
  const E up = ramp(t, 1.5, 0.25);
  spans(up, {{1.5, 1.75}});
  spans(max(min((s.b.constant(1.5) - t) / 0.25, one), s.b.constant(0)), {{1.25, 1.5}});
  spans(max(s.b.constant(0), min(one, (t - 1.5) * -4.0)), {{1.25, 1.5}});
  spans(up * up * (s.b.constant(3) - up * 2.0), {{1.5, 1.75}});
  spans(up - ramp(t, 3, 0.5), {{1.5, 1.75}, {3, 3.5}});
  spans((up + ramp(t, 1.7, 1.0)) * -3.0 + 0.1, {{1.5, 2.7}});
  // A table read through a clamp: where the clamp or the table holds.
  spans(s.table(min(max(t - 1.0, s.b.constant(0.25)), s.b.constant(0.9)), rise()), {{1.5, 1.9}});
  // One end alone.
  const auto after = s.changes(max(t - 2.0, s.b.constant(0)));
  ASSERT_TRUE(after);
  ASSERT_EQ(after->size(), 1u);
  EXPECT_NEAR(double(after->front().first) / kSecond, 2, 1e-8);
  EXPECT_EQ(after->front().last, kMax);
  const auto before = s.changes(min(t, s.b.constant(2)));
  ASSERT_TRUE(before);
  ASSERT_EQ(before->size(), 1u);
  EXPECT_EQ(before->front().first, kMin);
  // A clamp that never lets go, and a ramp of another reader's own that does not end.
  EXPECT_EQ(s.changes(max(min(t, one), s.b.constant(2)))->size(), 0u);
  EXPECT_FALSE(s.changes(max(sin(t), s.b.constant(0))));
}

TEST(SceneTimeChanges, AComparisonChangesAtOneInstant) {
  Shot s;
  std::mt19937_64 random(12);
  const E t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
  const auto at = [&](E value, std::vector<double> want) {
    const auto c = s.changes(value);
    ASSERT_TRUE(c);
    ASSERT_EQ(c->size(), want.size());
    for (std::size_t k = 0; k < want.size(); ++k) {
      const TimeChange& x = (*c)[k];
      EXPECT_NEAR(double(x.first) / kSecond, want[k], 1e-8);
      EXPECT_EQ(x.first, x.last);
      EXPECT_NE(s.at(value, x.first - 1), s.at(value, x.first));
    }
    s.holds(value, *c, random);
  };
  const auto both = [&](E a, E b) { return s.b.op(ExprOp::And, a, b); };
  at(select(lt(t, s.b.constant(1.25)), one, zero), {1.25});
  at(select(s.b.op(ExprOp::Not, lt(t * -2.0, s.b.constant(-3))), one, zero), {1.5});
  at(select(both(s.b.op(ExprOp::Le, s.b.constant(1.25), t), lt(t, s.b.constant(4.5))), one, zero), {1.25, 4.5});
  // Of a ramp: where it passes the number.
  at(select(lt(s.b.constant(0.9), ramp(t, 1, 0.5)), one, zero), {1.45});
}

TEST(SceneTimeChanges, AStretchOfFourFramesCountsWhereverItLies) {
  // Its ends round otherwise at each place, by a Flick.
  for (int frame = 0; frame < 400; ++frame) {
    Shot s;
    const double from = frame / 60.0 + 20 / 60.0, to = from + 4 / 60.0;
    const E t = s.b.time();
    const auto c = s.changes(select(lt(t, s.b.constant(from)), t, select(lt(t, s.b.constant(to)), s.b.constant(5), t)));
    ASSERT_TRUE(c) << frame;
    EXPECT_EQ(c->size(), 2u) << frame;
  }
}

TEST(SceneTimeChanges, AChoiceChangesWhereWhatItTakesDoes) {
  Shot s;
  std::mt19937_64 random(13);
  const E t = s.b.time(), zero = s.b.constant(0);
  const E late = select(lt(t, s.b.constant(1.5)), zero, sin(t));
  auto c = s.changes(late);
  ASSERT_TRUE(c);
  ASSERT_EQ(c->size(), 1u);
  EXPECT_NEAR(double(c->front().first) / kSecond, 1.5, 1e-8);
  EXPECT_EQ(c->front().last, kMax);
  s.holds(late, *c, random);
  // The other branch's changes are not its own: a wave between 1 and 2 s.
  const E inside = s.b.op(ExprOp::And, lt(s.b.constant(1), t), lt(t, s.b.constant(2)));
  const E wave = select(inside, sin(t * 9.0), ramp(t, 1.2, 0.5));
  c = s.changes(wave);
  ASSERT_TRUE(c);
  ASSERT_EQ(c->size(), 1u);
  EXPECT_NEAR(double(c->front().first) / kSecond, 1, 1e-8);
  EXPECT_NEAR(double(c->front().last) / kSecond, 2, 1e-8);
  s.holds(wave, *c, random);
  // A choice this rule cannot make for the time alone: either branch counts.
  const E other = select(lt(sin(t), zero), sin(t), zero);
  EXPECT_FALSE(s.changes(other));
}

/// Expressions put together at random from what the rule knows, each held to the evaluator's own bits.
TEST(SceneTimeChanges, WhatIsPutTogetherHoldsWhereItSays) {
  std::mt19937_64 random(29);
  std::size_t held = 0, parts = 0;
  for (int round = 0; round < 1500; ++round) {
    Shot s;
    const auto real = [&](double a, double b) { return std::uniform_real_distribution(a, b)(random); };
    const auto number = [&] {
      const double some[] = {0.0, -0.0, 1.0, -1.0, 0.5, real(-3, 3)};
      return s.b.constant(some[random() % 6]);
    };
    std::vector<E> numbers{s.b.time() * real(-2, 2) + real(-1, 1), s.b.time()}, truths;
    const auto any = [&](const std::vector<E>& of) { return of[random() % of.size()]; };
    for (unsigned k = 0, n = 3 + unsigned(random() % 12); k < n; ++k) {
      const E x = any(numbers);
      const bool first = random() % 2;
      const auto two = [&](ExprOp op, E y) { return first ? s.b.op(op, y, x) : s.b.op(op, x, y); };
      switch (random() % 12) {
        case 0: numbers.push_back(two(ExprOp::Add, number())); break;
        case 1: numbers.push_back(two(ExprOp::Sub, number())); break;
        case 2: numbers.push_back(two(ExprOp::Mul, number())); break;
        case 3: numbers.push_back(x / real(0.2, 3)); break;
        case 4: numbers.push_back(-x); break;
        case 5:
        case 6: numbers.push_back(two(ExprOp::Min, number())); break;
        case 7:
        case 8: numbers.push_back(two(ExprOp::Max, number())); break;
        case 9: truths.push_back(two(random() % 2 ? ExprOp::Lt : ExprOp::Le, number())); break;
        case 10: {
          std::vector<double> v;
          for (unsigned m = 2 + unsigned(random() % 20); m--;) v.insert(v.end(), 1 + random() % 9, real(-1, 1));
          numbers.push_back(s.table(x, v, -1, real(-0.5, 2)));
          break;
        }
        default: numbers.push_back(any(numbers) * x + any(numbers));
      }
      if (!truths.empty() && random() % 3 == 0) {
        E c = any(truths);
        if (random() % 2) c = s.b.op(random() % 2 ? ExprOp::And : ExprOp::Or, c, any(truths));
        if (random() % 4 == 0) c = s.b.op(ExprOp::Not, c);
        numbers.push_back(select(c, any(numbers), any(numbers)));
      }
    }
    const E value = numbers.back();
    if (const auto c = s.changes(value)) {
      ++held;
      parts += c->size();
      s.holds(value, *c, random, 3 * kSecond);
    }
    if (HasFailure()) FAIL() << "round " << round;
  }
  EXPECT_GT(held, 700u);
  EXPECT_GT(parts, 700u);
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

/// Twelve objects in a group that goes down over frames [6, 10) and stands before and after, and six that show from frame
/// 8 on, while the camera travels: worked out frame by frame and played from tables, whose samples before it goes down are
/// -0, as such tables have them, or written as a ramp of the time and a comparison with it.
struct Played {
  static constexpr std::int64_t kFrames = 16;
  static constexpr std::uint32_t kMoved = 12, kShown = 6;
  std::unique_ptr<Built> built;
  std::shared_ptr<const OpenedScene> scene;

  explicit Played(bool from_tables) {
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
    const E t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
    const E lower = from_tables ? play(down) : ramp(t, 6 / 60.0, 4 / 60.0) * -1.2;
    const E there = from_tables ? play(shows) : select(s.b.op(ExprOp::Le, s.b.constant(8 / 60.0), t), one, zero);
    s.base(falls, P::Translation, expr({zero.id, zero.id, lower.id}));
    s.base(shown, P::Visible, expr({there.id}));
    rocks(falls, kMoved);
    rocks(shown, kShown);
    span.finish(kFrames);
    built = build(s);
    if (!built) return;
    ir::Diagnostics d;
    scene = OpenedScene::open(built->file, d);
    EXPECT_TRUE(scene) << messages(d);
  }
};

/// Played from tables, and written.
class SceneTimeChangesShot : public testing::TestWithParam<bool> {};
INSTANTIATE_TEST_SUITE_P(Either, SceneTimeChangesShot, testing::Bool());

TEST_P(SceneTimeChangesShot, WhatStandsIsShared) {
  const Played y(GetParam());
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

TEST_P(SceneTimeChangesShot, IsProductionsInEveryMode) {
  const Played y(GetParam());
  ASSERT_TRUE(y.scene);
  expect_same(GetParam() ? "a shot played from tables" : "a shot of ramps and comparisons", *y.built);
}

/// A formula's surface is drawn from its leaves, the time one of them, by the GPU in binary32: a frame's record names the
/// frame's own time, where the formula's value stands too.
TEST(SceneTimeChanges, ASurfaceThatReadsTheTimeIsEachFramesOwn) {
  Package s;
  Spans span{s, {}};
  const auto camera = s.camera();
  s.tween(camera, P::Translation, span(0, 16), constant({0.1, -0.2, 9}), constant({1.3, 0.7, 7.9}));
  s.light();
  const E u = s.b.param(0), v = s.b.param(1), t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
  for (int k = 0; k < 4; ++k) {
    s.surface(0, u + 2.0 * k, v, u * v * ramp(t, (3 + k) / 60.0, 2 / 60.0));
    s.surface(0, u + 2.0 * k, v + 2.0, u * select(lt(t, s.b.constant((3 + k) / 60.0)), zero, one));
  }
  span.finish(16);
  const auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("surfaces that read the time", *built);
  ir::Diagnostics d;
  const auto scene = OpenedScene::open(built->file, d);
  ASSERT_TRUE(scene) << messages(d);
  Worker forth(scene), back(scene);
  std::set<ir::Hash> digests;
  for (std::int64_t f = 0; f < 16; ++f) digests.insert(forth.describe(f, {1}, d)->digest);
  EXPECT_EQ(digests.size(), 16u);
  for (std::int64_t f = 16; f-- > 0;) EXPECT_TRUE(digests.contains(back.describe(f, {1}, d)->digest)) << "frame " << f;
}

/// What a surface's formula reads of a table at one place for all of it is in its record as a value, which holds where the
/// table does: such surfaces are shared, alone or with a ramp in the same value, and one with the time besides is not.
TEST(SceneTimeChanges, ASurfaceThatATablePlaysIsSharedWhereItStands) {
  for (const bool besides : {false, true}) {
    Package s;
    Spans span{s, {}};
    const auto camera = s.camera();
    s.tween(camera, P::Translation, span(0, 16), constant({0.1, -0.2, 9}), constant({1.3, 0.7, 7.9}));
    s.light();
    std::vector<double> v;
    for (int f = 0; f <= 16; ++f) v.push_back(1.0 + std::clamp(f - 6, 0, 4) / 3.0);
    auto bytes = eval::test::sampled_function(0, 16 / 60.0, 1, v);
    const auto table = std::make_shared<const eval::SampledTable>(*eval::sampled_table(bytes));
    const E u = s.b.param(0), w = s.b.param(1), t = s.b.time();
    const E height = s.b.sampled(table, s.resource(std::move(bytes)), t), up = ramp(t, 6 / 60.0, 2 / 60.0);
    for (int k = 0; k < 6; ++k)
      s.surface(0, u + 2.0 * k, w, besides ? u * height + up : u * w * (k % 2 ? height : height * (up + 1.0)));
    span.finish(16);
    const auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(besides ? "surfaces played from a table, the time besides" : "surfaces played from a table", *built);
    ir::Diagnostics d;
    const auto scene = OpenedScene::open(built->file, d);
    ASSERT_TRUE(scene) << messages(d);
    Worker one(scene), other(scene);
    for (const auto& [f, g] : {std::pair{1, 5}, {11, 15}}) {
      const auto a = one.describe(f, {1}, d), b = other.describe(g, {1}, d);
      ASSERT_EQ(a->scene3->runs.size(), 1u);
      EXPECT_EQ(a->scene3->runs[0].run->serial != 0, !besides);
      EXPECT_EQ(a->scene3->runs[0].run == b->scene3->runs[0].run, !besides);
    }
    EXPECT_EQ(one.describe(8, {1}, d)->scene3->runs[0].run->serial, 0u) << "on its way";
  }
}

/// A curve is sampled from what its formula encloses as well as from its values, and a comparison of a clock that rounds
/// encloses both its answers at an instant where the two are equal. Curves that turn at a frame's own instant.
TEST(SceneTimeChanges, ACurveThatTurnsAtAFramesInstantIsProductions) {
  Package s;
  Spans span{s, {}};
  const E u = s.b.param(0), t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
  for (int k = 0; k < 4; ++k) {
    const double at = FrameGrid::seconds((4 + 2 * k) * kFrame);
    const std::pair<E, double> clocks[] = {{t * 3.1, at * 3.1}, {t / 0.7, at / 0.7}, {t + 0.1, at + 0.1}, {(t - 0.013) / 0.05, (at - 0.013) / 0.05}};
    for (const auto& [clock, turns] : clocks) {
      const E c = s.b.constant(turns);
      s.curve(0, u, sin(u * 6.0) * select(lt(clock, c), zero, one), 0, 1);
      s.curve(0, u, sin(u * 6.0) * select(lt(c, clock), one, zero), 0, 1);
      s.curve(0, u, sin(u * 6.0) * min(clock, c), 0, 1);
      s.curve(0, u, sin(u * 6.0) * max(clock, c), 0, 1);
      s.curve(0, u, select(lt(u * turns, max(clock, c) * 0.5), sin(u * 6.0), one), 0, 1);
    }
  }
  span.finish(16);
  const auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("curves that turn at a frame", *built);
}

}  // namespace
}  // namespace palladion::scene::test
