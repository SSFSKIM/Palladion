// N1's corpus (the plan's D9): packages built with cpp/eval/tests/'s kit (included from where it
// is, never edited), and the comparison every fixture runs: `--all-modes` of verify.h over every
// frame and two past the end, with the self-check on in release ctest.
#pragma once
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "palladion/eval/reads.h"
#include "palladion/scene/leaf4.h"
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
  // The direct-store encoder (leaf4.h) writes the Encoder's bytes for every record of the fixture:
  // every overlay and card draw of every frame, at 1 and 8 shutter steps.
  if (const auto o = OpenedScene::open(b.file, d, OpenOptions{inputs})) {
    Worker w(o);
    std::size_t records = 0;
    for (std::uint32_t steps : {1u, 8u})
      for (std::int64_t f = 0; f < e->duration(); ++f) {
        ir::Diagnostics x;
        const auto desc = w.describe(f, steps, x);
        if (!desc) continue;
        auto check = [&](const Draw2& r) {
          std::uint8_t buf[kRecordMax];
          const std::size_t n = encode_draw2(r, buf);
          ++records;
          EXPECT_EQ(Bytes(buf, buf + n), draw2_encoding(r)) << name << ": frame " << f << ", entity " << r.entity;
        };
        for (const auto& step : desc->overlay)
          for (const Draw2* r : step->draws) check(*r);
        for (const Card& c : desc->scene3->cards)
          if (c.content)
            for (const Draw2& r : c.content->draws) check(r);
      }
    ::testing::Test::RecordProperty("encoded_records_" + name, std::to_string(records));
  }
  for (const VerifyMode& m : all_modes()) {
    ir::Diagnostics x;
    const auto r = verify(b.file, m, 0, e->duration() + 2, x, inputs);
    EXPECT_TRUE(r) << name << " " << m.name << "\n" << messages(x);
    if (!r) continue;
    std::string why;
    for (const std::string& ex : r->examples) why += "\n  " + ex;
    EXPECT_TRUE(r->ok()) << name << ": " << summary(*r) << why;
    if (!past_switch) EXPECT_EQ(r->refused_past_switch, 0u) << name << ": " << summary(*r);
    if (r->composed_values)  // the report's tolerance row: the largest difference over its bound
      ::testing::Test::RecordProperty("composed_" + name + "_" + m.name,
                                      std::to_string(r->composed_values) + " values, largest " +
                                          std::to_string(r->largest_composed_ratio) + " of the bound at " +
                                          r->largest_composed_at);
    out.push_back(*r);
  }
  return out;
}

}  // namespace palladion::scene::test
