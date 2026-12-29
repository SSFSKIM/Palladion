// N1's corpus (the plan's D9): packages built with cpp/eval/tests/'s kit (included from where it
// is, never edited), and the comparison every fixture runs: `--all-modes` of verify.h over every
// frame and two past the end, with the self-check on in release ctest.
#pragma once
#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/reads.h"
#include "palladion/ir/self_check.h"
#include "palladion/scene/leaf4.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/verify.h"
#include "order_scene.h"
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
    const std::uint32_t iv = s.frames(length);
    roots.push_back(from == 0 ? iv : s.seq({s.frames(from), iv}));
    return iv;
  }
  /// Sets `node`'s choice at a frame.
  void choose(std::uint32_t node, std::int64_t at, double choice) {
    const std::uint32_t iv = s.frames(0);
    roots.push_back(s.seq({s.frames(at), iv}));
    s.tween(node, P::Choice, iv, constant({choice}), constant({choice}));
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
/// a group 2,000 units out, so every frame they draw in is past K5.d's switch. With `pan`, they are
/// under a view group that pans over the scene's 16 frames, in view and not past the switch. The
/// first trail sets its TrimEnd at its default, which is no trim (and no path operation).
inline std::unique_ptr<Built> trailed(std::uint32_t keep = 3,
                                      std::vector<std::pair<std::int64_t, std::int64_t>>* clips = nullptr,
                                      bool far = false, bool pan = false) {
  Package s;
  Spans span{s, {}};
  std::uint32_t parent = 0, frame = eval::kWorldFrame;  // the box reads framed at the view group, if any
  if (far || pan) {
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    frame = view;
    parent = s.group(view);
    if (far) s.base(parent, P::Translation, constant({2000, 0, 0}));
    if (pan) s.tween(view, P::Translation, span(0, 16), constant({0, 0, 0}), constant({1.5, -0.75, 0}));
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

/// Whether this build runs under the address sanitizer (the sanitize preset). The sanitize preset
/// looks for memory and undefined-behaviour faults, which a path shows on its first walk; its build
/// is Debug, where the self-check (D4) is always on and makes each description cost a full
/// evaluation per shutter step, production's snapshot and the description's oracle on top of the
/// comparison itself. So under the sanitizer a few costly cases walk each path at smaller counts or
/// with the self-check on for one walk rather than for every mode; each says what it still covers.
/// Release runs every case in full with the self-check on (PALLADION_SELF_CHECK=1, set on these
/// tests in cpp/scene/CMakeLists.txt as the release test preset also sets it) and is the evidence.
#if defined(__SANITIZE_ADDRESS__)
inline constexpr bool kSanitized = true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
inline constexpr bool kSanitized = true;
#else
inline constexpr bool kSanitized = false;
#endif
#else
inline constexpr bool kSanitized = false;
#endif

/// Whether this run is the reduced corpus: a sanitize build with PALLADION_REDUCED_CORPUS set (to
/// anything but empty or 0). Only the hosted runner's workflow sets it (ci/hosts.toml, ci_env): a
/// 2-core runner whose value is a clean environment, where these two tests took 983 and 904 s of
/// their 1,800 s bound. The gate hosts never set it and run the whole corpus, as does every release
/// build. Reduced, every case and every fixture still runs, and so does every path kind on some
/// fixture: each mode of verify, the self-check's walk at 1 and at 8 steps, each worker count, deal
/// and memo setting. What is cut is how many fixtures each of those runs on (expect_same's turns,
/// the worker grid's in AnyNumberOfWorkersInAnyOrderGiveTheSameBytes), and the larger size of the
/// two-size sparse cases (sparse_test.cpp, large). Each cut names itself in the test's output.
inline bool reduced_corpus() {
  static const bool on = [] {
    const char* v = std::getenv("PALLADION_REDUCED_CORPUS");
    return kSanitized && v && *v && std::string(v) != "0";
  }();
  return on;
}

/// A reduced case's line in the test log: what ran, and what the reduction left out.
inline void note_reduced(const std::string& what) {
  std::printf("reduced corpus (PALLADION_REDUCED_CORPUS): %s\n", what.c_str());
  std::fflush(stdout);
}

/// The self-check set to `on` for this object's life, then back to what it was.
struct SelfCheckAs {
  bool was = ir::self_check();
  explicit SelfCheckAs(bool on) { ir::set_self_check(on); }
  ~SelfCheckAs() { ir::set_self_check(was); }
  SelfCheckAs(const SelfCheckAs&) = delete;
  SelfCheckAs& operator=(const SelfCheckAs&) = delete;
};

/// For a run of verify's modes: under the sanitizer the self-check off (the comparison with
/// production, frame by frame, and the key partitions stay), elsewhere as it is.
inline bool modes_self_check() { return !kSanitized && ir::self_check(); }

/// The reduced corpus runs a 1/kReducedShare share of what it rotates.
inline constexpr std::uint32_t kReducedShare = 3;

/// A direct check's bar: ok() (no differing frame, no one-sided refusal, no class merged) and no class split: the
/// corpus's scenes split nothing, so a split here is news even where the tool lets it pass.
inline ::testing::AssertionResult clean(const VerifyResult& r) {
  if (r.ok() && r.split == 0) return ::testing::AssertionSuccess();
  return ::testing::AssertionFailure() << summary(r);
}

/// What else a binary holds each fixture of expect_same to, where it reaches the program's own parts (corpus_test.cpp).
inline void (*also_expected)(const std::string& name, const OpenedScene& o) = nullptr;

/// Every mode of `--all-modes` over frames [0, duration + 2): no differing frame, no frame refused
/// by one side only, no class split or merged (a split allowed with a view group, D18). Returns the
/// results, for a fixture's own checks. `split`: a class may be split, of a scene in which one picture has two descriptions.
inline std::vector<VerifyResult> expect_same(const std::string& name, const Built& b, bool split = false) {
  std::vector<VerifyResult> out;
  ir::Diagnostics d;
  auto e = eval::SceneEvaluator::create(*b.container, d);
  EXPECT_TRUE(e) << name << "\n" << messages(d);
  if (!e) return out;
  // The reduced corpus (reduced_corpus) takes turns over the run's calls: the walk below at 1 step
  // and at 8 in alternate calls; the first mode (in order at one step, whose result callers read as
  // results[0]) on every call, and a third of the other nine in turn, so any six calls in a row
  // walk at both step counts and run all ten modes.
  static std::uint32_t calls = 0;
  const std::uint32_t call = calls++;
  const std::uint32_t walk_steps = call % 2 ? 8u : 1u, turn = call % kReducedShare;
  // The direct-store encoder (leaf4.h) writes the Encoder's bytes for every record of the fixture:
  // every overlay and card draw of every frame, at 1 and 8 shutter steps.
  if (const auto o = OpenedScene::open(b.file, d, OpenOptions{})) {
    if (also_expected) also_expected(name, *o);
    Worker w(o);
    std::size_t records = 0;
    for (std::uint32_t steps : {1u, 8u})
      for (std::int64_t f = 0; f < e->duration() && (!reduced_corpus() || steps == walk_steps); ++f) {
        ir::Diagnostics x;
        const auto desc = w.describe(f, {steps}, x);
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
  // Under the sanitizer the walk above, over every frame at 1 and 8 steps, is the self-check's walk
  // (every description against a full evaluation per step, production's bytes and the
  // description's oracle; the paint walk against the sort-everything walk); the ten modes run
  // with it off. Release runs the ten modes with it on.
  const SelfCheckAs modes(modes_self_check());
  std::string ran, left;
  std::uint32_t index = 0;
  for (const VerifyMode& m : all_modes()) {
    const bool runs = !reduced_corpus() || index == 0 || (index - 1) % kReducedShare == turn;
    ++index;
    (runs ? ran : left) += (runs ? ran : left).empty() ? m.name : " " + m.name;
    if (!runs) continue;
    ir::Diagnostics x;
    const auto r = verify(b.file, m, 0, e->duration() + 2, x);
    EXPECT_TRUE(r) << name << " " << m.name << "\n" << messages(x);
    if (!r) continue;
    std::string why;
    for (const std::string& ex : r->examples) why += "\n  " + ex;
    EXPECT_TRUE(r->ok() && (split || r->split == 0)) << name << ": " << summary(*r) << why;
    if (r->composed_values)  // the report's tolerance row: the largest difference over its bound
      ::testing::Test::RecordProperty("composed_" + name + "_" + m.name,
                                      std::to_string(r->composed_values) + " values, largest " +
                                          std::to_string(r->largest_composed_ratio) + " of the bound at " +
                                          r->largest_composed_at);
    out.push_back(*r);
  }
  if (reduced_corpus())
    note_reduced(name + ": the walk at " + std::to_string(walk_steps) + " step(s), modes " + ran +
                 "; left out the walk at " + std::to_string(9 - walk_steps) + " step(s), modes " + left);
  return out;
}

}  // namespace palladion::scene::test
