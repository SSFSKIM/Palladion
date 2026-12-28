// Copies each of which bends by its own row (copies.h form_values, tables.h RowForms): which of them have one form together, what a
// package may not state, and where they are.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "../src/scene_impl.h"
#include "palladion/eval/copies.h"
#include "palladion/eval/tables.h"
#include "reeds_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
const NodePrep& of(const SceneEvaluator& e, std::uint32_t i) { return impl_of(e).nodes[i]; }

TEST(CopiedForms, CopiesWhoseRowsSayTheSameHaveOne) {
  Reeds s;
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto& forms = of(*e, s.reed).forms;
  ASSERT_TRUE(forms);
  EXPECT_EQ(forms->count, 3u);
  EXPECT_EQ(forms->rows, (std::vector<std::uint32_t>{0, 1, 3}));
  EXPECT_EQ(forms->of_row, (std::vector<std::uint32_t>{0, 1, 0, 2, 1}));
  EXPECT_EQ(of(*e, s.reed).form_uses, (std::vector<RowForms::Use>{{0, 0}}));
}

// A form's number is the copy's, whichever of the things that are copied reads what.
TEST(CopiedForms, AllThatIsCopiedTogetherHasTheSameNumbers) {
  Reeds s;
  s.constants(s.table, "side", Kind::Place, 3, {0, 1, 0, 0, 1, 0, 0, 2, 0, 0, 1, 0, 0, 1, 0});
  const auto ear = sheet(s, s.reed, 1), still = sheet(s, s.reed, 1);
  for (const auto i : {ear, still}) s.base(i, P::SampleTime, constant({0}));
  auto& to = s.pkg->composition->nodes[ear]->kind.AsSurface()->bend = std::make_unique<S::ExprRefT>();
  to->outputs = {s.b.param(0).id, s.b.param(1).id, (s.b.param(2) + s.b.column(s.reads(s.table, 2, 1)) * s.b.column(s.reads(s.table, 1))).id};
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const NodePrep &a = of(*e, s.reed), &b = of(*e, ear);
  ASSERT_TRUE(a.forms);
  EXPECT_EQ(a.forms, b.forms);
  EXPECT_FALSE(of(*e, still).forms);
  EXPECT_EQ(a.forms->of_row, (std::vector<std::uint32_t>{0, 1, 2, 3, 1}));  // the third is the first to the reed, and not to its ear
  EXPECT_EQ(a.form_uses, (std::vector<RowForms::Use>{{0, 0}}));
  EXPECT_EQ(b.form_uses, (std::vector<RowForms::Use>{{1, 1}, {0, 0}}));
}

TEST(CopiedForms, ANumberThatIsWorkedOutGivesEachCopyItsOwn) {
  for (const bool number : {false, true}) {
    Reeds s;
    if (number)  // the row's own number, which no column of the table holds
      s.bend(s.b.column(s.reads(s.table, 1), s.b.column(s.reads(s.table, 1)) - s.b.column(s.reads(s.table, 1))));
    else {
      s.formula(s.table, "sway", {s.b.time() + s.b.param(0)});
      s.bend(s.b.column(s.reads(s.table, 1)) * s.b.column(s.reads(s.table, 2)));
    }
    const auto built = build(s);
    ASSERT_TRUE(built);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const auto& forms = of(*e, s.reed).forms;
    ASSERT_TRUE(forms);
    EXPECT_EQ(forms->count, 5u);
    EXPECT_TRUE(forms->rows.empty() && forms->of_row.empty());
    EXPECT_EQ(of(*e, s.reed).form_uses.size(), number ? 1u : 2u);
  }
}

TEST(CopiedForms, ABendThatReadsNoRowIsOfThemAll) {
  Reeds s;
  s.bend(s.b.constant(2));
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_FALSE(of(*e, s.reed).forms);
  EXPECT_TRUE(of(*e, s.reed).bend);
  EXPECT_NEAR(e->evaluate(0).nodes[s.reed].local_bounds.max[0], 3, 1e-6);
}

// The box of what is copied holds every form; the copies' box is that round them all.
TEST(CopiedForms, ABoxHoldsEveryForm) {
  Reeds s;
  const auto of_all = s.group();
  auto r = std::make_unique<S::ReadT>();
  r->node = s.copies, r->channel = S::ReadChannel::PointsBox, r->component = 3;
  s.pkg->composition->reads.push_back(std::move(r));
  s.base(of_all, P::Translation, expr({s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1)).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto at = e->evaluate(0);
  EXPECT_NEAR(at.nodes[s.reed].local_bounds.max[0], 4, 1e-6);
  EXPECT_GE(at.nodes[of_all][P::Translation][0], 7 - 1e-6);  // the row at x = 3 leans by 3
  EXPECT_LE(at.nodes[of_all][P::Translation][0], 8 + 1e-6);
}

TEST(CopiedForms, WhatIsNotDrawnYetIsRefusedByName) {
  struct Case {
    const char* what;
    std::function<void(Reeds&)> change;
    const char* code = "NOT_DRAWN_YET";
  };
  const Case cases[] = {
      {"asks a table for a row that it works out from the place of a point", [](Reeds& s) { s.bend(s.b.column(s.reads(s.table, 1), floor(s.b.param(1) * s.b.column(s.reads(s.table, 1))))); }},
      {"reads 65 numbers of each copy's row", [](Reeds& s) {
         E all = s.b.constant(0);
         for (int k = 0; k < 65; ++k) {
           s.constants(s.table, "c" + std::to_string(k), Kind::Number, 1, {1, 2, 3, 4, 5});
           all = all + s.b.column(s.reads(s.table, 2 + std::uint32_t(k)));
         }
         s.bend(all);
       }},
      {"of the row of", [](Reeds& s) {
         const auto other = s.Rows::table(1);
         s.constants(other, "grey", Kind::Number, 1, {1});
         s.bend(s.b.column(s.reads(other, 0)));
       }, "COPIES_INVALID"},
      {"and none is here: name the row", [](Reeds& s) {
         const E lean = s.b.column(s.reads(s.table, 1));
         const auto alone = sheet(s, 0, 1);
         s.base(alone, P::SampleTime, constant({0}));
         auto& to = s.pkg->composition->nodes[alone]->kind.AsSurface()->bend = std::make_unique<S::ExprRefT>();
         to->outputs = {lean.id, s.b.param(1).id, s.b.param(2).id};
       }, "TABLE_INVALID"},
      {"is a formula's surface or posed by a rig", [](Reeds& s) {
         S::ParametricSurfaceT p;
         p.x = s.b.param(0).id, p.y = s.b.param(1).id, p.z = s.b.constant(0).id, p.u_max = p.v_max = 1, p.u_samples = p.v_samples = 4;
         s.surface().source.Set(std::move(p));
         std::erase_if(s.pkg->composition->nodes[s.reed]->properties, [](const auto& of) { return of->id == P::SampleTime; });
       }},
      {"something reads the box round all of the copies", [](Reeds& s) {
         s.formula(s.table, "sway", {s.b.time() + s.b.param(0)});
         s.bend(s.b.column(s.reads(s.table, 2)));
         auto r = std::make_unique<S::ReadT>();
         r->node = s.copies, r->channel = S::ReadChannel::PointsBox;
         s.pkg->composition->reads.push_back(std::move(r));
         s.base(s.group(), P::Translation, expr({s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1)).id, s.b.constant(0).id, s.b.constant(0).id}));
       }, "EVAL_UNSUPPORTED"},
  };
  for (const Case& c : cases) {
    Reeds s;
    c.change(s);
    ir::Diagnostics d;
    const auto built = ir::build_package(s.wire(), d);
    const auto open = built ? ir::parse_container(built->file, ir::Verify::Full, d) : std::nullopt;
    EXPECT_FALSE(open && SceneEvaluator::create(*open, d)) << c.what;
    EXPECT_NE(messages(d).find(c.what), std::string::npos) << c.what << ": " << messages(d);
    EXPECT_NE(messages(d).find(c.code), std::string::npos) << c.what << ": " << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
