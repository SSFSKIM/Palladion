// An outline that is a sum and a switch between sources (package.fbs LinearPath, PathSwitch) through the frame program:
// every frame equals the evaluator's in every mode, the memos on and off, with the drawing not chosen moving all the while.
#include "corpus.h"
#include "palladion/ir/self_check.h"

namespace palladion::scene::test {
namespace {

using V = S::PathVerb;
using C = S::ReadChannel;

struct Quiet {
  bool was = ir::self_check();
  Quiet() { ir::set_self_check(false); }
  ~Quiet() { ir::set_self_check(was); }
};

E value_of(Package& s, std::uint32_t node, std::uint32_t component) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = C::Property;
  r->property = P::Value;
  r->component = component;
  r->frame = eval::kWorldFrame;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

enum class Trim { None, Fixed, Moving };

/// Under a moving group: a sum that follows a mark; a switch of a resource, a sum and a curve, each of which another mark
/// or time moves, whose choice steps through them all and none.
std::unique_ptr<Built> scene(Trim trim, bool dash) {
  Package s;
  const auto iv = s.frames(9);
  s.t().root = iv;
  const auto g = s.group();
  s.tween(g, P::Translation, iv, constant({0, 0, 0}), constant({1, 0.5, 0}));
  s.tween(g, P::Scale, iv, constant({1, 1, 1}), constant({3, 2, 1}));
  std::vector<std::uint32_t> marks;
  for (int k = 0; k < 2; ++k) {
    S::NodeKindUnion kind;
    kind.Set(S::TrackerT{});
    marks.push_back(s.add(std::move(kind), 0, "Tracker"));
    s.base(marks.back(), P::Value, constant({0, 0}));
    s.tween(marks.back(), P::Value, iv, constant({0, 0}), constant({1.0 + k, 0.5}));
  }
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto verbs = eval::test::path_verbs({V::MoveTo, V::CubicTo, V::CubicTo, V::Close}, {2});
  const auto outline = eval::test::linear_data(7, {0, 1, 2, 2, 2, 1, 0.5, 0, -1, -1, 0, 2, 2, 1});
  const auto weights = eval::test::linear_data(7, {0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7}, true);
  const auto sum = [&](const E& x, const E& y) { return s.linear(verbs, {{outline, {one, zero, zero, one}}, {weights, {x, y}}}); };
  const auto shown = [&](std::uint32_t n) {
    s.base(n, P::FillOpacity, constant({1}));
    s.base(n, P::StrokeOpacity, constant({1}));
    s.base(n, P::StrokeWidth, constant({0.04}));
    if (dash) {
      auto d = std::make_unique<S::DashT>();
      d->count = 5;
      s.pkg->composition->nodes[n]->kind.AsPath2D()->dash = std::move(d);
    }
    if (trim == Trim::None) return;
    s.base(n, P::TrimStart, constant({trim == Trim::Moving ? 0.0 : 0.1}));
    s.base(n, P::TrimEnd, constant({0.8}));
    if (trim != Trim::Moving) return;
    s.tween(n, P::TrimEnd, iv, constant({1}), constant({0.2}));  // whole at the first shutter step alone
  };
  S::PathSourceUnion alone;
  alone.Set(sum(value_of(s, marks[0], 0), value_of(s, marks[0], 1)));
  shown(s.path2d(g, std::move(alone), "Sum"));

  std::vector<S::PathSourceUnion> k(4);
  S::PathResourceT r;
  r.data = std::make_unique<S::ResourceRef>(s.ref(eval::test::unit_square()));
  k[0].Set(std::move(r));
  k[1].Set(sum(value_of(s, marks[1], 0), zero));
  k[2].Set(sum(s.b.time(), zero));
  S::ParametricCurveT c;
  const E t = s.b.param(0), a = value_of(s, marks[1], 1);
  c.x = (t + a).id, c.y = sin(3.0 * t).id, c.t_min = 0, c.t_max = 3;
  k[3].Set(std::move(c));
  const auto n = s.path_switch(g, std::move(k));
  shown(n);
  s.step(n, P::Choice, iv, {s.b.param(1).id});  // its samples replaced below
  std::uint32_t track = 0;
  while (s.pkg->composition->tracks[track]->node != n || s.pkg->composition->tracks[track]->property != P::Choice) ++track;
  return build(s, [&, track](ir::PackageBuild& pb) {
    HandBake h;
    h.track = track;
    h.step = s.frame;
    h.values = {1, 2, 2, 3, 3, 0, 4, 4, 1, 1};
    add_bakes(pb, {h});
  });
}

TEST(SceneLinearPath, EveryFrameIsTheEvaluatorsInEveryMode) {
  for (const Trim trim : {Trim::None, Trim::Fixed, Trim::Moving})
    for (const bool dash : {false, true}) {
      const auto b = scene(trim, dash);
      ASSERT_TRUE(b);
      const std::string name = "linear-" + std::to_string(int(trim)) + (dash ? "-dash" : "");
      {
        const Quiet quiet;
        ir::Diagnostics d;
        for (const bool memos : {true, false})
          for (const std::uint32_t steps : {1u, 8u}) {
            VerifyMode m{name, {steps}, VerifyMode::Order::Shuffled};
            m.memos = memos;
            const auto r = verify(b->file, m, 0, 10, d);
            ASSERT_TRUE(r) << messages(d);
            std::string why;
            for (const std::string& x : r->examples) why += "\n  " + x;
            EXPECT_TRUE(clean(*r)) << name << " memos " << memos << " steps " << steps << why;
          }
      }
      expect_same(name, *b);
    }
}

}  // namespace
}  // namespace palladion::scene::test
