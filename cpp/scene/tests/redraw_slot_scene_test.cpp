// C3's redraw floor through the frame program (C12 N1): a redraw slot (package.fbs PathChoice) whose
// Choice is animated selects a new entry per frame, so a geometry memo must tell frames that differ in
// Choice alone apart (worker.cpp geometry_key hashes Choice for a node that chooses; cpp/eval sets that
// for a slot). Today a slot's geometry step does not enter the memo (open.cpp's list of memoised sources);
// this guards the day it does. Every frame equals production with the memos on and off, at 1 and 8 shutter steps, with
// the self-check off (so a memo hit that should have missed shows as a differing frame, not an abort),
// and in every mode of `--all-modes` with it on.
#include <array>

#include "corpus.h"
#include "palladion/ir/self_check.h"

namespace palladion::scene::test {
namespace {

using V = S::PathVerb;
using Place = std::array<double, 6>;

struct Quiet {
  bool was = ir::self_check();
  Quiet() { ir::set_self_check(false); }
  ~Quiet() { ir::set_self_check(was); }
};

std::unique_ptr<Built> slot_scene() {
  Package s;
  const auto iv = s.frames(8);
  s.t().root = iv;
  const auto g = s.group();
  s.tween(g, P::Translation, iv, constant({0, 0, 0}), constant({1, 0.5, 0}));
  const std::vector<std::vector<std::uint8_t>> data = {
      path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {0, 0, 2, 0, 1, 3}),
      path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {0, 0, 2, 0, 1, 3}),
      path_data({V::MoveTo, V::QuadTo, V::CubicTo}, {-1, 0, 0, 2, 1, 0, 1.5, -1, 2.5, -1, 3, 0.25})};
  const std::vector<Place> places = {{1, 0, 0, 1, 0, 0}, {0.5, 0.25, -0.75, 2, 1.25, -3}, {-1, 0, 0, 1, 0.125, 0}};
  S::PathChoiceT choice;
  for (std::size_t k = 0; k < data.size(); ++k)
    choice.alternates.emplace_back(s.ref(data[k]), S::Affine2d(flatbuffers::span<const double, 6>(places[k])));
  S::Path2DT p;
  p.source.Set(std::move(choice));
  S::NodeKindUnion kind;
  kind.Set(std::move(p));
  const auto n = s.add(std::move(kind), g, "Slot");
  s.base(n, P::FillOpacity, constant({1}));
  s.base(n, P::StrokeOpacity, constant({1}));
  s.base(n, P::StrokeWidth, constant({0.04}));
  s.step(n, P::Choice, iv, {s.b.param(1).id});
  // Entries A, B, A, none, C, C, A, B, then B held: every kind of change between frames.
  return build(s, [&](ir::PackageBuild& pb) {
    HandBake h;
    h.track = std::uint32_t(s.pkg->composition->tracks.size() - 1);
    h.step = s.frame;
    h.values = {1, 2, 1, 0, 3, 3, 1, 2, 2};
    add_bakes(pb, {h});
  });
}

TEST(SceneRedrawSlot, AnAnimatedChoiceEqualsProductionWithTheMemosOnAndOff) {
  const auto b = slot_scene();
  ASSERT_TRUE(b);
  {
    const Quiet quiet;
    ir::Diagnostics d;
    for (const bool memos : {true, false})
      for (const std::uint32_t steps : {1u, 8u}) {
        VerifyMode m{"slot", {steps}, VerifyMode::Order::Shuffled};
        m.memos = memos;
        const auto r = verify(b->file, m, 0, 10, d);
        ASSERT_TRUE(r) << messages(d);
        std::string why;
        for (const std::string& x : r->examples) why += "\n  " + x;
        EXPECT_TRUE(clean(*r)) << "memos " << memos << " steps " << steps << why;
      }
  }
  expect_same("slot", *b);
}

}  // namespace
}  // namespace palladion::scene::test
