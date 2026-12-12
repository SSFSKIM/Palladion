// N1's corpus (the plan's D9): packages built with cpp/eval/tests/'s kit (included from where it
// is, never edited), and the comparison every fixture runs: `--all-modes` of verify.h over every
// frame and two past the end, with the self-check on in release ctest.
#pragma once
#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/reads.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/verify.h"
#include "scene_build.h"

namespace palladion::scene::test {

using namespace eval::test;  // the kit: Package, build, constant, expr, ...
using eval::E;
namespace S = palladion::schema;
using P = S::PropertyId;
using C = S::ReadChannel;

/// An interval of `length` frames from frame `from` (0 length: a zero-length step), each a root of
/// the scene's parallel root, which `finish` closes with a last interval of `total` frames.
struct Spans {
  Package& s;
  std::vector<std::uint32_t> roots;
  std::uint32_t operator()(std::int64_t from, std::int64_t length) {
    const std::uint32_t iv = length == 0 ? s.elastic(0) : s.frames(length);
    roots.push_back(from == 0 ? iv : s.seq({s.frames(from), iv}));
    return iv;
  }
  void finish(std::int64_t total) {
    roots.push_back(s.frames(total));
    s.t().root = s.par(roots);
  }
};

inline E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation,
              bool captured = false, std::uint32_t frame = eval::kWorldFrame) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  r->captured = captured;
  r->frame = frame;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

inline std::uint32_t tracker(Package& s, std::uint32_t parent = 0) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  return s.add(std::move(k), parent, "Tracker");
}

inline void styled(Package& s, std::uint32_t n, double width = 0.05, double fill = 1) {
  s.base(n, P::FillColor, constant({0.2, 0.4, 0.8}));
  s.base(n, P::FillOpacity, constant({fill}));
  s.base(n, P::StrokeColor, constant({0.9, 0.9, 0.9}));
  s.base(n, P::StrokeWidth, constant({width}));
  s.base(n, P::StrokeOpacity, constant({1}));
}

/// C3 V7's trail as the SDK writes it (python/palladion/plot/trail.py): StepTrails whose hidden
/// holder, a Tracker, is the first trail's child, stepped over two clips with a gap between them
/// (frames [1, 6) and [9, 12) of 16), every sample moving on. One trail keeps every segment and one
/// keeps `keep`; a square is placed at their boxes (box reads, so each trail's window is kept).
/// `clips`, when given, takes the clips' frames. With `far`, the trails are under a view group, in
/// a group 2,000 units out, so every frame they draw in is past K5.d's switch. The first trail sets
/// its TrimEnd at its default, which is no trim (and no path operation).
inline std::unique_ptr<Built> trailed(std::uint32_t keep = 3,
                                      std::vector<std::pair<std::int64_t, std::int64_t>>* clips = nullptr,
                                      bool far = false) {
  Package s;
  Spans span{s, {}};
  std::uint32_t parent = 0, frame = eval::kWorldFrame;  // the box reads framed at the view group, if any
  if (far) {
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    frame = view;
    parent = s.group(view);
    s.base(parent, P::Translation, constant({2000, 0, 0}));
  }
  auto trail = [&](std::uint32_t k) {
    S::StepTrailT st;
    st.keep = k;
    S::Path2DT path;
    path.source.Set(std::move(st));
    S::NodeKindUnion u;
    u.Set(std::move(path));
    const std::uint32_t n = s.add(std::move(u), parent, "TracedPath");
    styled(s, n, 0.04, 0);
    return n;
  };
  const std::uint32_t all = trail(0), last = trail(keep);
  s.base(all, P::TrimEnd, constant({1}));
  const std::uint32_t holder = tracker(s, all);
  s.base(holder, P::Value, constant({0.25, -0.5}));
  const E progress = s.b.param(0), x = s.b.param(1), y = s.b.param(2), dt = s.b.param(4);
  for (const auto& [from, length] : {std::pair<std::int64_t, std::int64_t>{1, 5}, {9, 3}}) {
    s.step(holder, P::Value, span(from, length), {(x + dt + 0.125 * progress).id, (0.5 * y + progress).id});
    if (clips) clips->emplace_back(from, from + length);
  }
  for (std::uint32_t t = 0; t < s.pkg->composition->tracks.size(); ++t)  // the trails name the holder's track
    if (s.pkg->composition->tracks[t]->node == holder)
      for (std::uint32_t n : {all, last}) s.pkg->composition->nodes[n]->kind.AsPath2D()->source.AsStepTrail()->track = t;
  const auto dot = s.path(0, unit_square());
  styled(s, dot, 0.02);
  s.base(dot, P::Scale, constant({0.1, 0.1, 1}));
  s.base(dot, P::Translation,
         expr({read(s, last, C::AnchorBox, 3, P::Translation, false, frame).id,
               read(s, all, C::AnchorBox, 4, P::Translation, false, frame).id, s.b.constant(0).id}));
  span.finish(16);
  return build(s);
}

/// A direct check's bar: ok() (no differing frame, no one-sided refusal, no class split or merged)
/// and no frame past K5.d's switch, which ok() leaves to its caller.
inline ::testing::AssertionResult clean(const VerifyResult& r) {
  if (r.ok() && r.refused_past_switch == 0) return ::testing::AssertionSuccess();
  return ::testing::AssertionFailure() << summary(r);
}

/// Every mode of `--all-modes` over frames [0, duration + 2): no differing frame, no frame refused
/// by one side only, no class split or merged, and no frame past K5.d's switch unless the fixture
/// says it crosses the switch (`past_switch`). Returns the results, for a fixture's own checks.
inline std::vector<VerifyResult> expect_same(const std::string& name, const Built& b,
                                             std::vector<double> inputs = {}, bool past_switch = false) {
  std::vector<VerifyResult> out;
  ir::Diagnostics d;
  auto e = eval::SceneEvaluator::create(*b.container, d, inputs);
  EXPECT_TRUE(e) << name << "\n" << messages(d);
  if (!e) return out;
  for (const VerifyMode& m : all_modes()) {
    ir::Diagnostics x;
    const auto r = verify(b.file, m, 0, e->duration() + 2, x, inputs);
    EXPECT_TRUE(r) << name << " " << m.name << "\n" << messages(x);
    if (!r) continue;
    std::string why;
    for (const std::string& ex : r->examples) why += "\n  " + ex;
    EXPECT_TRUE(r->ok()) << name << ": " << summary(*r) << why;
    if (!past_switch) EXPECT_EQ(r->refused_past_switch, 0u) << name << ": " << summary(*r);
    out.push_back(*r);
  }
  return out;
}

}  // namespace palladion::scene::test
