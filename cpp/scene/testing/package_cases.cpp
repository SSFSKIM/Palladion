// The key contract's cases built from packages (the plan's M2, Keys): each builds a base package
// and an edited one with cpp/eval/tests/'s kit and judges the edit as spike C judged its edits: a
// frame's key is new when the base's key set lacks it, and the frames with a new key are the same
// set under the key given as under ir::frame_key, so no frame is re-keyed by bookkeeping and no
// change is missed. Each case then checks what its edit must and must not re-key.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "palladion/ir/keys.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/testing/key_contract.h"
#include "scene_build.h"

namespace palladion::scene::testing {

namespace {

using namespace eval::test;  // the kit
using eval::E;
namespace S = palladion::schema;
using P = S::PropertyId;

/// Per frame of a package: the key given, and production's frame key.
struct Keyed {
  std::vector<std::optional<ir::Hash>> key, prod;
};

Keyed keyed(const Built& b, const KeyFn& key, std::uint32_t steps, bool every_step = false) {
  Keyed out;
  ir::Diagnostics d;
  OpenOptions options;
  options.every_step_varies = every_step;
  const auto o = OpenedScene::open(b.file, d, options);
  EXPECT_TRUE(o) << messages(d);
  if (!o) return out;
  Worker w(o);
  for (std::int64_t f = 0; f < o->duration(); ++f) {
    ir::Diagnostics x, y;
    const auto desc = w.describe(f, {steps}, x);
    const auto snap = o->evaluator().snapshot(f, {steps}, y);
    out.key.push_back(desc ? std::optional(key(*desc)) : std::nullopt);
    out.prod.push_back(snap ? ir::frame_key(std::span<const std::uint8_t>(*snap)) : std::nullopt);
  }
  return out;
}

std::string text(const std::vector<std::int64_t>& v) {
  std::string out;
  for (std::int64_t f : v) out += (out.empty() ? "" : ",") + std::to_string(f);
  return out.empty() ? "none" : out;
}

/// The frames of `edited` whose key is new to `base`, by `pick` (the key given, or production's).
std::vector<std::int64_t> new_frames(const Keyed& base, const Keyed& edited,
                                     std::vector<std::optional<ir::Hash>> Keyed::*pick) {
  std::set<ir::Hash> seen;
  for (const auto& k : base.*pick)
    if (k) seen.insert(*k);
  std::vector<std::int64_t> out;
  for (std::size_t f = 0; f < (edited.*pick).size(); ++f)
    if ((edited.*pick)[f] && !seen.count(*(edited.*pick)[f])) out.push_back(std::int64_t(f));
  return out;
}

EditPairFn& edit_pair_observer() {
  static EditPairFn fn;
  return fn;
}

/// The judgement of an edit at 1 and 8 shutter steps: the frames re-keyed are production's. Returns
/// those at 1 step, for the case's own checks.
std::vector<std::int64_t> judge(const std::string& what, Package& base, Package& edited, const KeyFn& key) {
  auto bb = build(base), be = build(edited);
  if (!bb || !be) {
    ADD_FAILURE() << what << ": a package did not build";
    return {};
  }
  if (edit_pair_observer()) edit_pair_observer()(what, bb->file, be->file);
  std::vector<std::int64_t> at1;
  for (std::uint32_t steps : {1u, 8u}) {
    const Keyed kb = keyed(*bb, key, steps), ke = keyed(*be, key, steps);
    const auto by_key = new_frames(kb, ke, &Keyed::key), by_prod = new_frames(kb, ke, &Keyed::prod);
    EXPECT_EQ(by_key, by_prod) << what << " at " << steps << " steps: re-keyed by the key " << text(by_key)
                               << ", by production " << text(by_prod);
    // Within each package, equal keys are equal production keys and back.
    for (const Keyed* k : {&kb, &ke})
      for (std::size_t a = 0; a < k->key.size(); ++a)
        for (std::size_t b = a + 1; b < k->key.size(); ++b)
          if (k->key[a] && k->key[b] && k->prod[a] && k->prod[b])
            EXPECT_EQ(*k->key[a] == *k->key[b], *k->prod[a] == *k->prod[b])
                << what << " at " << steps << " steps: frames " << a << " and " << b;
    if (steps == 1) at1 = by_key;
  }
  return at1;
}

void styled(Package& s, std::uint32_t n) {
  s.base(n, P::FillColor, constant({0.2, 0.4, 0.8}));
  s.base(n, P::FillOpacity, constant({1}));
  s.base(n, P::StrokeWidth, constant({0.05}));
  s.base(n, P::StrokeOpacity, constant({1}));
}

std::uint32_t square(Package& s, double x) {
  const auto n = s.path(0, unit_square());
  styled(s, n);
  s.base(n, P::Translation, constant({x, 0, 0}));
  s.base(n, P::Scale, constant({0.3, 0.3, 1}));
  return n;
}

/// A scene of three squares and two beats in sequence: `lead` frames, then a move of `a` over
/// `beat1` frames, then `gap` frames, then a turn of `b` over 10, then 8 to rest. `edit` changes
/// the package after (the case's edit).
struct Beats {
  std::int64_t lead = 6, beat1 = 10, gap = 6;
  double c_x = 2;                                  // c's position
  std::array<double, 3> c_color{0.2, 0.4, 0.8};  // c's fill
  std::function<void(Package&, std::uint32_t a, std::uint32_t b, std::uint32_t c)> edit;
  void make(Package& s) const {
    const auto a = square(s, -2), b = square(s, 0);
    const auto c = s.path(0, unit_square());
    s.base(c, P::FillColor, constant({c_color[0], c_color[1], c_color[2]}));
    s.base(c, P::FillOpacity, constant({1}));
    s.base(c, P::Translation, constant({c_x, 0, 0}));
    s.base(c, P::Scale, constant({0.3, 0.3, 1}));
    const auto i1 = s.frames(beat1), i2 = s.frames(10);
    s.t().root = s.seq({s.frames(lead), i1, s.frames(gap), i2, s.frames(8)});
    s.tween(a, P::Translation, i1, constant({-2, 0, 0}), constant({-2, 1, 0}));
    s.tween(b, P::Angle, i2, constant({0}), constant({1.2}));
    if (edit) edit(s, a, b, c);
  }
};

void a_hold_gives_equal_keys(const KeyFn& key) {
  Package s;
  Beats{}.make(s);
  auto b = build(s);
  ASSERT_TRUE(b);
  for (std::uint32_t steps : {1u, 8u}) {
    const Keyed k = keyed(*b, key, steps);
    ASSERT_GE(k.key.size(), 6u);
    for (std::size_t f = 1; f < 6; ++f) EXPECT_EQ(k.key[f], k.key[0]) << "frame " << f << " of the lead";
    const std::size_t rest = k.key.size() - 1;
    EXPECT_EQ(k.key[rest], k.key[rest - 5]) << "the rest";
    EXPECT_NE(k.key[8], k.key[0]) << "a frame of the move";
  }
}

void a_shifted_beat_keeps_its_keys(const KeyFn& key) {
  Package base, edited;
  Beats{}.make(base);
  Beats shifted;
  shifted.lead = 9;  // three whole frames later
  shifted.make(edited);
  EXPECT_EQ(text(judge("a shifted beat", base, edited, key)), "none");
}

void an_inserted_and_deleted_frame_rekeys_nothing_after(const KeyFn& key) {
  // A frame inserted before the first beat and one deleted from the gap after it: the second beat
  // and the rest are where they were, at the same keys.
  Package base, edited;
  Beats{}.make(base);
  Beats moved;
  moved.lead = 7;
  moved.gap = 5;
  moved.make(edited);
  judge("a frame inserted and deleted", base, edited, key);
  auto bb = build(base), be = build(edited);
  ASSERT_TRUE(bb && be);
  const Keyed kb = keyed(*bb, key, 1), ke = keyed(*be, key, 1);
  ASSERT_EQ(kb.key.size(), ke.key.size());
  for (std::size_t f = std::size_t(7 + 10 + 5); f < kb.key.size(); ++f) EXPECT_EQ(ke.key[f], kb.key[f]) << "frame " << f;
}

void a_solve_change_rekeys_what_it_changes(const KeyFn& key) {
  // An elastic beat that ends at a cue: moving the cue stretches the beat (its frames re-keyed)
  // and shifts the beat after it (kept).
  auto make = [](Package& s, std::int64_t cue) {
    const auto a = square(s, -2), b = square(s, 1);
    const auto x = s.elastic(10 * s.frame), y = s.frames(10);
    s.t().root = s.seq({s.frames(4), x, y, s.frames(6)});
    s.constrain(cue_at(s.cue("c", cue * s.frame)), start(y), 0, 0);
    s.tween(a, P::Translation, x, constant({-2, 0, 0}), constant({-2, 1.5, 0}));
    s.tween(b, P::Angle, y, constant({0}), constant({1}));
  };
  Package base, edited;
  make(base, 14);
  make(edited, 18);
  const auto re = judge("a solve change", base, edited, key);
  EXPECT_NE(text(re), "none") << "the stretched beat's frames";
  for (std::int64_t f : re) EXPECT_LT(f, 18) << "a frame of the shifted beat or after it re-keyed";
}

void a_colour_edit(const KeyFn& key) {
  Package base, edited;
  Beats{}.make(base);
  Beats e;
  e.c_color = {0.9, 0.2, 0.2};
  e.make(edited);
  const auto re = judge("a colour", base, edited, key);
  EXPECT_EQ(re.size(), 40u) << "a colour shown in every frame re-keys every frame";
}

void a_position_edit(const KeyFn& key) {
  Package base, edited;
  Beats{}.make(base);
  Beats e;
  e.c_x = 2.5;
  e.make(edited);
  EXPECT_EQ(judge("a position", base, edited, key).size(), 40u) << "a position shown in every frame re-keys every frame";
}

void a_late_animation_on_a_constant_node(const KeyFn& key) {
  // c is constant in the base; the edit moves it over the last 4 frames only: every earlier frame
  // keeps its key, whatever the frame program now evaluates for c.
  Package base, edited;
  Beats{}.make(base);
  Beats e;
  e.edit = [](Package& s, std::uint32_t, std::uint32_t, std::uint32_t c) {
    const auto last = s.frames(4);
    s.t().root = s.par({s.t().root, s.seq({s.frames(36), last})});
    s.tween(c, P::Translation, last, constant({2, 0, 0}), constant({2, 1, 0}));
  };
  e.make(edited);
  const auto re = judge("a late animation", base, edited, key);
  for (std::int64_t f : re) EXPECT_GE(f, 36) << "a frame before the late animation re-keyed";
}

void a_late_animation_among_3d_objects(const KeyFn& key) {
  // Objects that stand still and that move by turns under a camera that travels; the edit moves one of the still ones over
  // the last 4 frames, and puts another among them that shows only then: which objects go together in the engine's runs is
  // another for the whole package, and no earlier frame has another key.
  auto make = [](Package& s, bool edit) {
    const auto camera = s.camera();
    s.light();
    const auto travel = s.frames(6), rest = s.frames(10), last = s.frames(4);
    s.t().root = s.seq({travel, rest, last});
    s.tween(camera, P::Translation, travel, constant({0, 0, 9}), constant({1, 0.5, 8}));
    const auto rock = [&](double x) {
      const auto m = s.mesh(0);
      s.base(m, P::Translation, constant({x, x / 3, 0}));
      return m;
    };
    for (int k = 0; k < 90; ++k) {
      const auto m = rock(k * 0.1);
      if (k >= 40 && k % 2) s.tween(m, P::Translation, travel, constant({0, 0, 0}), constant({k * 0.1, 1, 0}));
      if (!edit || k != 10) continue;
      s.tween(m, P::Translation, last, from_current(), constant({0, 2, 0}));
      const auto late = rock(-1);
      s.base(late, P::Visible, constant({0}));
      s.tween(late, P::Visible, last, constant({1}), constant({1}));
    }
  };
  Package base, edited;
  make(base, false);
  make(edited, true);
  const auto re = judge("a late animation among 3D objects", base, edited, key);
  EXPECT_NE(text(re), "none");
  for (std::int64_t f : re) EXPECT_GE(f, 16) << "a frame before the late animation re-keyed";
}

void ranks_renumbered_without_reordering(const KeyFn& key) {
  auto make = [](Package& s, double scale) {
    const auto a = square(s, -0.1), b = square(s, 0), c = square(s, 0.1);
    s.base(a, P::ZIndex, constant({1 * scale}));
    s.base(b, P::ZIndex, constant({2 * scale}));
    s.base(c, P::PaintRank, constant({3 * scale}));
    const auto i = s.frames(10);
    s.t().root = s.seq({s.frames(4), i, s.frames(4)});
    s.tween(b, P::Translation, i, constant({0, 0, 0}), constant({0.5, 0, 0}));
  };
  Package base, edited;
  make(base, 1);
  make(edited, 7);
  EXPECT_EQ(text(judge("ranks renumbered", base, edited, key)), "none");
}

void a_constant_plot_made_to_read_a_late_tracker(const KeyFn& key) {
  // A plot y = k x^2 with k constant; the edit makes k a tracker's value, tweened over the last
  // frames only: earlier frames keep their keys.
  auto make = [](Package& s, bool reads) {
    const E x = s.b.param(0);
    E k = s.b.constant(1.0);
    std::uint32_t t = 0;
    if (reads) {
      S::NodeKindUnion tk;
      tk.Set(S::TrackerT{});
      t = s.add(std::move(tk), 0, "Tracker");
      s.base(t, P::Value, constant({1, 0}));
      auto r = std::make_unique<S::ReadT>();
      r->node = t;
      r->channel = S::ReadChannel::Property;
      r->property = P::Value;
      s.pkg->composition->reads.push_back(std::move(r));
      k = s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
    }
    const auto plot = s.curve(0, x, k * x * x, 0, 1.5);
    s.base(plot, P::StrokeWidth, constant({0.03}));
    s.base(plot, P::StrokeOpacity, constant({1}));
    const auto late = s.frames(6);
    s.t().root = s.seq({s.frames(20), late});
    if (reads) s.tween(t, P::Value, late, from_current(), constant({1.5, 0}));
  };
  Package base, edited;
  make(base, false);
  make(edited, true);
  const auto re = judge("a plot made to read a late tracker", base, edited, key);
  for (std::int64_t f : re) EXPECT_GE(f, 20) << "a frame before the tracker moves re-keyed";
}

void resident_and_every_step_give_one_key(const KeyFn& key) {
  Package s;
  Beats{}.make(s);
  auto b = build(s);
  ASSERT_TRUE(b);
  for (std::uint32_t steps : {1u, 8u}) {
    const Keyed resident = keyed(*b, key, steps), every = keyed(*b, key, steps, true);
    EXPECT_EQ(resident.key, every.key) << steps << " steps";
  }
}

}  // namespace

void set_edit_pair_observer(EditPairFn fn) { edit_pair_observer() = std::move(fn); }

std::vector<KeyCase> package_key_cases() {
  return {
      {"AHoldGivesEqualKeys", a_hold_gives_equal_keys},
      {"AShiftedBeatKeepsItsKeys", a_shifted_beat_keeps_its_keys},
      {"AFrameInsertedAndDeletedRekeysNothingAfter", an_inserted_and_deleted_frame_rekeys_nothing_after},
      {"ASolveChangeRekeysExactlyWhatItChanges", a_solve_change_rekeys_what_it_changes},
      {"AColourEdit", a_colour_edit},
      {"APositionEdit", a_position_edit},
      {"ALateAnimationOnAConstantNodeRekeysOnlyItsFrames", a_late_animation_on_a_constant_node},
      {"ALateAnimationAmong3DObjectsRekeysOnlyItsFrames", a_late_animation_among_3d_objects},
      {"RanksRenumberedWithoutReorderingKeepTheirKeys", ranks_renumbered_without_reordering},
      {"AConstantPlotMadeToReadALateTracker", a_constant_plot_made_to_read_a_late_tracker},
      {"ResidentAndEveryStepVaryingGiveOneKey", resident_and_every_step_give_one_key},
  };
}

}  // namespace palladion::scene::testing
