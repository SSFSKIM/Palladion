// Equal steps (K1.i; eval/src/equal_steps.h): zero-length absolute clips at one
// solved instant that write the same value are one write, at all three places the
// order of steps at an instant is decided: track resolution (a clip's predecessor
// and the value held after them), captures at the instant, and evaluate_in. What
// stays ambiguous is reported as before.
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <limits>

#include "palladion/eval/scene.h"
#include "palladion/eval/timing.h"
#include "palladion/eval/tracks.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

/// Steps at frame 10 on node `n`'s opacity: one zero-length beat per value, side by
/// side in a Parallel between a 10-frame and a 5-frame beat; the beats, in order.
struct Steps {
  Package s;
  std::uint32_t n = 0, run = 0, tail = 0;
  std::vector<std::uint32_t> beats;
  explicit Steps(std::size_t count, bool tween_after = false) {
    n = s.group();
    std::vector<std::uint32_t> together;
    for (std::size_t k = 0; k < count; ++k) together.push_back(beats.emplace_back(s.elastic(0)));
    run = s.frames(10);
    if (tween_after) together.push_back(run);
    tail = s.frames(5);
    s.t().root = s.seq({s.frames(10), s.par(together), tail});
  }
  /// A step to `to` (from = to, as the SDK writes a presence step) on beat k.
  std::uint32_t step(std::size_t k, S::ValueUnion to, std::uint32_t line) {
    S::ValueUnion from = to;
    return s.tween(n, P::Opacity, beats[k], std::move(from), std::move(to), S::ClipMode::Absolute, line);
  }
};

struct Resolved {
  std::optional<std::vector<Predecessor>> from;
  ir::Diagnostics d;
};
Resolved resolve(Package& s) {
  Resolved r;
  const S::ScenePackage& pkg = s.pack();
  const auto timing = solve_timing(pkg, r.d);
  EXPECT_TRUE(timing) << messages(r.d);
  if (timing) r.from = resolve_tracks(pkg, timing->intervals, r.d);
  return r;
}

double with_payload(std::uint64_t payload) {
  std::uint64_t bits;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  std::memcpy(&bits, &nan, sizeof bits);
  bits |= payload;
  double out;
  std::memcpy(&out, &bits, sizeof out);
  return out;
}

TEST(EqualSteps, EqualConstantsAreOneWrite) {
  // Held after them, and the predecessor of a clip after them: the first in clip
  // order, whichever order the steps' beats have.
  for (bool after : {false, true}) {
    Steps f(2);
    f.step(1, constant({0.4}), 41);
    f.step(0, constant({0.4}), 42);
    if (after) f.s.tween(f.n, P::Opacity, f.tail, from_current(), constant({0}));
    Resolved r = resolve(f.s);
    ASSERT_TRUE(r.from) << messages(r.d);
    EXPECT_TRUE(r.d.items().empty()) << messages(r.d);
    if (after) {
      ASSERT_EQ(r.from->size(), 1u);
      EXPECT_EQ(r.from->front().predecessor, 0);
    }
  }
}

TEST(EqualSteps, ConstantsCompareByTheirBytes) {
  const double nan_a = with_payload(1), nan_b = with_payload(2);
  for (auto [x, y] : {std::pair{-0.0, 0.0}, std::pair{nan_a, nan_b}}) {
    Steps f(2);
    f.step(0, constant({x}), 41);
    f.step(1, constant({y}), 42);
    Resolved r = resolve(f.s);
    EXPECT_FALSE(r.from);
    ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
    EXPECT_EQ(r.d.items()[0].code->code, "AMBIGUOUS_PREDECESSOR");
  }
  Steps same_nan(2);  // the same bytes, NaN or not
  same_nan.step(0, constant({nan_a}), 41);
  same_nan.step(1, constant({nan_a}), 42);
  EXPECT_TRUE(resolve(same_nan.s).from);
}

TEST(EqualSteps, TheSameExpressionNodeWithoutAReadIsOneWrite) {
  // The same node: one write. Two nodes that compute the same value are not the same
  // node (the builder shares equal nodes, so these differ in form).
  {
    Steps f(2);
    const E v = f.s.b.time() * 0.0 + 0.5;
    f.step(0, expr({v.id}), 41);
    f.step(1, expr({v.id}), 42);
    Resolved r = resolve(f.s);
    EXPECT_TRUE(r.from) << messages(r.d);
  }
  {
    Steps f(2);
    f.step(0, expr({(f.s.b.time() * 0.0 + 0.5).id}), 41);
    f.step(1, expr({f.s.b.constant(0.5).id}), 42);
    EXPECT_FALSE(resolve(f.s).from);
  }
}

TEST(EqualSteps, AnExpressionThatReadsIsNeverOneWrite) {
  // Directly, or through what it reads: two applications are not one.
  for (bool direct : {true, false}) {
    Steps f(2);
    const auto other = f.s.group();
    auto r = std::make_unique<S::ReadT>();
    r->node = other;
    r->channel = S::ReadChannel::Property;
    r->property = P::Opacity;
    f.s.pkg->composition->reads.push_back(std::move(r));
    const E read = f.s.b.read(0);
    const E v = direct ? read : (read * 0.5 + 0.25);
    f.step(0, expr({v.id}), 41);
    f.step(1, expr({v.id}), 42);
    Resolved res = resolve(f.s);
    EXPECT_FALSE(res.from) << direct;
    EXPECT_TRUE(res.d.contains("AMBIGUOUS_PREDECESSOR")) << direct << messages(res.d);
  }
}

TEST(EqualSteps, ThreeEqualStepsAreOneWriteAndOneThatDiffersIsNot) {
  Steps three(3);
  for (std::size_t k = 0; k < 3; ++k) three.step(k, constant({0.4}), 41 + std::uint32_t(k));
  EXPECT_TRUE(resolve(three.s).from);

  // Two equal and one different: ambiguous, the message naming the first and the one
  // that differs, in the words of a tie of two.
  for (std::size_t odd : {0, 1, 2}) {
    Steps f(3);
    for (std::size_t k = 0; k < 3; ++k) f.step(k, constant({k == odd ? 0.9 : 0.4}), 41 + std::uint32_t(k));
    Resolved r = resolve(f.s);
    EXPECT_FALSE(r.from) << odd;
    ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
    const std::string& m = r.d.items()[0].message;
    EXPECT_NE(m.find("set the property at the same instant, so the value held from frame 10 has two latest writers"),
              std::string::npos)
        << m;
    const std::uint32_t named = odd == 0 ? 42 : 41 + std::uint32_t(odd);
    EXPECT_NE(m.find("scene.py:41 "), std::string::npos) << m;
    EXPECT_NE(m.find("scene.py:" + std::to_string(named) + " "), std::string::npos) << m;
    EXPECT_EQ(r.d.items()[0].line, named);
  }
}

TEST(EqualSteps, OnlyEqualStepsBeforeAClipFromTheCurrentValueAreOnePredecessor) {
  for (bool equal : {true, false}) {
    Steps f(2);
    f.step(0, constant({0.4}), 41);
    f.step(1, constant({equal ? 0.4 : 0.6}), 42);
    f.s.tween(f.n, P::Opacity, f.tail, from_current(), constant({0}), S::ClipMode::Absolute, 43);
    Resolved r = resolve(f.s);
    EXPECT_EQ(bool(r.from), equal) << messages(r.d);
    if (!equal) {
      ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
      EXPECT_EQ(r.d.items()[0].line, 43u);
      EXPECT_NE(r.d.items()[0].message.find("both end last before it and neither comes first"), std::string::npos);
    }
  }
}

TEST(EqualSteps, EqualClipsOfPositiveLengthAreNoSteps) {
  // Two equal tweens over one span conflict; the clip after them still names the tie.
  Package s;
  const auto n = s.group();
  const auto x = s.frames(10), y = s.frames(10), after = s.frames(5);
  s.t().root = s.seq({s.par({x, y}), after});
  s.tween(n, P::Opacity, x, constant({0}), constant({1}), S::ClipMode::Absolute, 41);
  s.tween(n, P::Opacity, y, constant({0}), constant({1}), S::ClipMode::Absolute, 42);
  s.tween(n, P::Opacity, after, from_current(), constant({0}), S::ClipMode::Absolute, 43);
  Resolved r = resolve(s);
  EXPECT_FALSE(r.from);
  EXPECT_TRUE(r.d.contains("PROPERTY_CONFLICT")) << messages(r.d);
  EXPECT_TRUE(r.d.contains("AMBIGUOUS_PREDECESSOR")) << messages(r.d);
}

TEST(EqualSteps, ACaptureOfEqualStepsIsNotAmbiguous) {
  // A capture at the instant reads the steps (state 2) under a tween starting there:
  // equal steps build; two equal and one different do not.
  for (bool odd : {false, true}) {
    Steps f(3, true);
    for (std::size_t k = 0; k < 3; ++k) f.step(k, constant({odd && k == 2 ? 0.6 : 0.2}), 41 + std::uint32_t(k));
    f.s.tween(f.n, P::Opacity, f.run, constant({1}), constant({0}));
    const auto b = f.s.group();
    auto r = std::make_unique<S::ReadT>();
    r->node = f.n;
    r->channel = S::ReadChannel::Property;
    r->property = P::Opacity;
    r->captured = true;
    f.s.pkg->composition->reads.push_back(std::move(r));
    S::ProgressClipT pc;
    pc.value = std::make_unique<S::ExprRefT>();
    pc.value->outputs.push_back((f.s.b.read(0) * f.s.b.param(0)).id);
    S::ClipContentUnion u;
    u.Set(std::move(pc));
    f.s.clip(b, P::Opacity, f.run, std::move(u));
    ir::Diagnostics d;
    const bool built = bool(ir::build_package(f.s.wire(), d));
    EXPECT_EQ(built, !odd) << messages(d);
    if (odd) EXPECT_TRUE(d.contains("AMBIGUOUS_PREDECESSOR")) << messages(d);
  }
}

TEST(EqualSteps, EvaluateInReportsOnlyATieOfStepsThatDiffer) {
  // Steps at 10 under a tween starting there: frames show the tween, so the package
  // builds whatever the steps; the state with the steps applied holds them.
  for (int odd : {-1, 0, 2}) {
    Steps f(3, true);
    for (int k = 0; k < 3; ++k) f.step(std::size_t(k), constant({k == odd ? 0.6 : 0.2}), 41 + std::uint32_t(k));
    f.s.tween(f.n, P::Opacity, f.run, constant({1}), constant({0}));
    auto built = build(f.s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    ir::Diagnostics d;
    const EvaluatedScene x = e->evaluate_in(10 * f.s.frame, InstantState::StepsApplied, d);
    EXPECT_EQ(d.items().size(), odd < 0 ? 0u : 1u) << odd << messages(d);
    if (odd < 0) EXPECT_DOUBLE_EQ(x.nodes[f.n][P::Opacity][0], 0.2);
  }
}

}  // namespace
}  // namespace palladion::eval::test
