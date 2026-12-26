// What is painted onto surfaces (package.fbs SurfaceMark), from a package to an evaluated scene: what is refused, and by which name.
#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <vector>

#include "table_build.h"

namespace palladion::eval::test {
namespace {
using P = S::PropertyId;

/// Two meshes, one of them copied for the rows of a table, and a mark on the first.
struct Marked : Rows {
  std::uint32_t plain, rows, copies, copied, mark;
  Marked() {
    camera();
    plain = mesh(0);
    rows = Rows::table(2);
    constants(rows, "at", Kind::Place, 3, {0, 0, 0, 1, 0, 0});
    constants(rows, "tint", Kind::Color, 3, {1, 0, 0, 0, 1, 0});
    S::CopiesT c;
    c.table = rows, c.place = 0;
    S::NodeKindUnion u;
    u.Set(std::move(c));
    copies = add(std::move(u), 0, "Copies");
    copied = mesh(copies);
    mark = marks(0, {plain});
  }
  std::uint32_t marks(std::uint32_t parent, std::vector<std::uint32_t> on) {
    S::ThrownT t;
    t.size = std::make_unique<S::Vec2>(1, 1);
    S::SurfaceMarkT m;
    m.source.Set(std::move(t));
    if (!on.empty()) m.on = std::make_unique<S::ThingsT>(), m.on->only = std::move(on);
    S::NodeKindUnion k;
    k.Set(std::move(m));
    return add(std::move(k), parent, "Mark");
  }
  S::NodeT& node(std::uint32_t i) { return *pkg->composition->nodes[i]; }
  S::SurfaceMarkT& of() { return *node(mark).kind.AsSurfaceMark(); }
  S::ThrownT& thrown() { return *of().source.AsThrown(); }
};

TEST(Marks, WellFormedOnesAreRead) {
  Marked s;
  s.marks(0, {});                      // on every surface, of the copies too
  s.marks(s.copies, {});               // below what is copied: on each copy
  s.marks(0, {s.copies});
  s.thrown().near = -HUGE_VAL, s.thrown().far = HUGE_VAL;
  s.base(s.mark, P::Coat, constant({.5}));
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  EXPECT_TRUE(evaluator(*b));
}

TEST(Marks, WhatCannotBeIsRefusedByName) {
  struct Case {
    const char* what;
    std::function<void(Marked&)> change;
    const char* code;
  };
  const Case cases[] = {
      {"names none of the things", [](Marked& s) { s.of().on = std::make_unique<S::ThingsT>(); s.of().on->only = {}; s.of().on->but = {99}; }, "MARK_INVALID"},
      {"which there is not", [](Marked& s) { s.of().on->only = {99}; }, "MARK_INVALID"},
      {"blends by Screen", [](Marked& s) { s.node(s.mark).blend = S::BlendMode::Screen; }, "MARK_INVALID"},
      {"are not two lengths above 0", [](Marked& s) { s.thrown().size = std::make_unique<S::Vec2>(1, 0); }, "MARK_INVALID"},
      {"which is nowhere", [](Marked& s) { s.thrown().near = 1, s.thrown().far = 1; }, "MARK_INVALID"},
      {"do not follow one another", [](Marked& s) { s.thrown().full = 2; }, "MARK_INVALID"},
      {"which is not 0 or more", [](Marked& s) { s.of().soft = -1; }, "MARK_INVALID"},
      {"nothing of where it lies", [](Marked& s) { s.of().source.Reset(); }, "MARK_INVALID"},
      {"the timing does not have", [](Marked& s) { s.of().laid_at = std::make_unique<S::TimeAnchor>(S::TimeAnchorKind::Cue, 7); }, "MARK_INVALID"},
      {"round an axis", [](Marked& s) { s.thrown().lay = S::MarkLay::Round; }, "NOT_DRAWN_YET"},
      {"along a curve", [](Marked& s) { s.of().source.Set(S::AlongT{}); }, "NOT_DRAWN_YET"},
      {"wears a shader", [](Marked& s) { s.of().shader = 0; }, "NOT_DRAWN_YET"},
      {"nothing that is a surface", [](Marked& s) { s.of().on->only = {s.rows}; }, "NOT_DRAWN_YET"},
      {"not part of the same copy", [](Marked& s) { s.marks(s.copies, {s.plain}); }, "NOT_DRAWN_YET"},
      {"sticks to the copies of", [](Marked& s) { s.of().on->only = {s.copies}; s.tween(s.copied, P::Translation, s.frames(3), constant({0, 0, 0}), constant({1, 0, 0})); }, "NOT_DRAWN_YET"},
      {"from the row it is copied for", [](Marked& s) {
         const auto m = s.marks(s.copies, {});
         s.base(m, P::BaseColor, expr({s.b.column(s.reads(s.rows, 1, 0)).id, s.b.column(s.reads(s.rows, 1, 1)).id, s.b.column(s.reads(s.rows, 1, 2)).id}));
       }, "NOT_DRAWN_YET"},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    Marked s;
    c.change(s);
    ir::Diagnostics d;
    const auto built = ir::build_package(s.wire(), d);
    const auto open = built ? ir::parse_container(built->file, ir::Verify::Full, d) : std::nullopt;
    EXPECT_FALSE(open && SceneEvaluator::create(*open, d));
    EXPECT_NE(messages(d).find(c.what), std::string::npos) << messages(d);
    EXPECT_NE(messages(d).find(c.code), std::string::npos) << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
