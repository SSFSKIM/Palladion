// Lines in space and points of light (package.fbs Lines): what a package may state of them, who draws them, and what is worked
// out for their rows.
#include "palladion/eval/lines.h"

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <numbers>
#include <string>
#include <vector>

#include "palladion/eval/tables.h"
#include "table_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

/// Lines of light through a table of four points, two to a line, with a column of each kind that they may take.
struct Threads : Rows {
  enum : std::uint32_t { kAt, kLine, kWide, kTint, kLit, kFlat };
  std::uint32_t table, threads;
  Threads() {
    camera();
    table = Rows::table(4);
    constants(table, "at", Kind::Place, 3, {0, 0, 0, 1, 0, 0, 2, 0, 0, 3, 0, 0});
    constants(table, "line", Kind::Whole, 1, {0, 0, 1, 1});
    constants(table, "wide", Kind::Number, 1, {1, 2, 3, 4});
    constants(table, "tint", Kind::Color, 4, std::vector<float>(16, .5f));
    constants(table, "lit", Kind::Light, 3, std::vector<float>(12, 2.f));
    constants(table, "flat", Kind::Place, 2, std::vector<float>(8, 0.f));
    threads = lines(table, kAt);
    of_lines(threads).line = kLine;
  }
  S::LinesT& of() { return of_lines(threads); }
  S::NodeT& node() { return *pkg->composition->nodes[threads]; }
};

std::string refusal(Package& s) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  return messages(d);
}
bool has(const std::string& text, const std::string& code, const std::string& part) {
  return text.find(code) != std::string::npos && text.find(part) != std::string::npos;
}

TEST(SpaceLines, WhatIsWrongIsRefusedWithTheNodeAndTheColumn) {
  struct Case {
    std::string what;
    std::function<void(Threads&)> change;
  };
  const Case cases[] = {
      {"which is no Table", [](Threads& s) { s.of().table = s.threads; }},
      {"names no column of Table (node 2) as its place, a Place 3 wide", [](Threads& s) { s.of().place = kNone; }},
      {"takes its place from the column \"flat\", a Place 2 wide, and it is a Place 3 wide", [](Threads& s) { s.of().place = Threads::kFlat; }},
      {"takes its place from the column \"lit\", a Light 3 wide", [](Threads& s) { s.of().place = Threads::kLit; }},
      {"takes its line from the column \"wide\", a Number 1 wide, and it is a Whole 1 wide", [](Threads& s) { s.of().line = Threads::kWide; }},
      {"takes its width from the column \"line\", a Whole 1 wide, and it is a Number 1 wide", [](Threads& s) { s.of().width = Threads::kLine; }},
      {"takes its color from the column \"at\", a Place 3 wide, and it is a Color or a Light 3 or 4 wide", [](Threads& s) { s.of().color = Threads::kAt; }},
      {"takes its light from the column \"lit\", a Light 3 wide, and it is a Number 1 wide", [](Threads& s) { s.of().light = Threads::kLit; }},
      {"takes its shown from the column \"at\"", [](Threads& s) { s.of().shown = Threads::kAt; }},
      {"takes its start from the column \"line\"", [](Threads& s) { s.of().start = Threads::kLine; }},
      {"takes its end from the column \"line\"", [](Threads& s) { s.of().end = Threads::kLine; }},
      {"takes its along from column 9 of Table (node 2), which has 6", [](Threads& s) { s.of().along = 9; }},
      {"is closed and has dots", [](Threads& s) { s.of().closed = s.of().dots = true; }},
      {"has a most_smear of -1", [](Threads& s) { s.of().most_smear = -1; }},
      {"has a most_smear of nan", [](Threads& s) { s.of().most_smear = std::nan(""); }},
      {"has a most_smear of inf", [](Threads& s) { s.of().most_smear = INFINITY; }},
      {"takes its light from the column \"wide\" and is DisplayReferred", [](Threads& s) {
         s.of().light = Threads::kWide;
         s.node().domain = S::RadiometricDomain::DisplayReferred;
       }},
      {"is DisplayReferred", [](Threads& s) {  // by what it is in
         s.of().light = Threads::kWide;
         s.pkg->composition->nodes[0]->domain = S::RadiometricDomain::DisplayReferred;
       }},
  };
  for (const Case& c : cases) {
    Threads s;
    c.change(s);
    const std::string text = refusal(s);
    EXPECT_TRUE(has(text, "LINES_INVALID", c.what)) << c.what << "\n" << text;
    EXPECT_NE(text.find("Lines (node 3)"), std::string::npos) << text;
  }
}

/// Two strands of two points each, with all that they may have.
struct Coat : Threads {
  Coat() {
    S::LinesT& l = of();
    l.strand = 2, l.line = kNone, l.width_in = S::LineWidth::Space, l.width = kWide, l.color = kLit, l.ground = kAt, l.casts_shadows = true;
    base(threads, P::BaseColor, constant({.4, .2, .1}));
    base(threads, P::Roughness, constant({.3}));
    base(threads, P::Specular, constant({1}));
  }
};

TEST(SpaceLines, WhatStrandsMayNotHaveIsRefusedOnce) {
  EXPECT_TRUE([] { Coat s; return build(s) != nullptr; }());
  struct Case {
    std::string what;
    std::function<void(Coat&)> change;
  };
  const Case cases[] = {
      {"strands of 1 row each", [](Coat& s) { s.of().strand = 1; }},
      {"has strands of 65537 rows each, and one can have 65536", [](Coat& s) { s.of().strand = 65537; }},
      {"has strands of 3 rows each, and Table (node 2) has 4 rows", [](Coat& s) { s.of().strand = 3; }},
      {"is of strands, and has dots", [](Coat& s) { s.of().dots = true; }},
      {"is of strands, and is closed", [](Coat& s) { s.of().closed = true; }},
      {"is of strands, and does not cover", [](Coat& s) { s.of().covers = false; }},
      {"is of strands, and takes its width in units of the frame", [](Coat& s) { s.of().width_in = S::LineWidth::Frame; }},
      {"is of strands, and names a column for which row is of which line", [](Coat& s) { s.of().line = Threads::kLine; }},
      {"is of strands, and names a column of how much light", [](Coat& s) { s.of().light = Threads::kWide; }},
      {"is of strands, and is DisplayReferred", [](Coat& s) { s.node().domain = S::RadiometricDomain::DisplayReferred; }},
      {"is of strands, and glows", [](Coat& s) { s.of().glow = S::LineGlow::Own; }},
      {"is of strands, and has an emission over 0", [](Coat& s) { s.base(s.threads, P::Emission, constant({0, 0, 1})); }},
      {"has a scale_tilt of 1.6", [](Coat& s) { s.of().scale_tilt = 1.6; }},
      {"has a scale_tilt of nan", [](Coat& s) { s.of().scale_tilt = std::nan(""); }},
      {"takes its color from the column \"tint\", a Color 4 wide, and it is a Color or a Light 3 wide", [](Coat& s) { s.of().color = Threads::kTint; }},
      {"takes its ground from the column \"flat\", a Place 2 wide", [](Coat& s) { s.of().ground = Threads::kFlat; }},
      {"names a column as its ground, what a strand grows from, and has no strands", [](Coat& s) {
         s.of().strand = 0, s.of().casts_shadows = false;
         std::erase_if(s.node().properties, [](const auto& p) { return p->id == P::BaseColor || p->id == P::Specular; });
       }},
  };
  for (const Case& c : cases) {
    Coat s;
    c.change(s);
    const std::string text = refusal(s);
    EXPECT_TRUE(has(text, "LINES_INVALID", c.what)) << c.what << "\n" << text;
    EXPECT_EQ(text.find("LINES_INVALID"), text.rfind("LINES_INVALID")) << c.what << " is said once\n" << text;
    EXPECT_EQ(text.find("NOT_DRAWN_YET"), std::string::npos) << text;
  }
}

TEST(SpaceLines, StrandsOfWhichAPartShowsAreNotDrawnYet) {
  Coat smeared;
  smeared.of().most_smear = 2;
  EXPECT_TRUE(has(refusal(smeared), "NOT_DRAWN_YET", "is of strands, and has a most_smear"));
  for (std::uint32_t S::LinesT::* const what : {&S::LinesT::shown, &S::LinesT::start, &S::LinesT::end}) {
    Coat s;
    s.of().*what = Threads::kWide;
    const std::string text = refusal(s);
    EXPECT_TRUE(has(text, "NOT_DRAWN_YET", "is of strands, and names a column for which rows show")) << text;
    EXPECT_EQ(text.find("LINES_INVALID"), std::string::npos) << text;
  }
}

TEST(SpaceLines, AStrandsBoxIsOfThePartOfEachThatIsThere) {
  Coat s;
  std::vector<double> out;
  s.base(s.threads, P::TrimEnd, constant({.5}));
  std::vector<std::uint32_t> readers;
  for (const std::uint32_t k : {0u, 3u}) {
    S::NodeKindUnion t;
    t.Set(S::TrackerT{});
    readers.push_back(s.add(std::move(t), 0, "Tracker"));
    auto r = std::make_unique<S::ReadT>();
    r->node = s.threads, r->channel = S::ReadChannel::AnchorBox, r->component = k;
    s.pkg->composition->reads.push_back(std::move(r));
    s.base(readers.back(), P::Value, expr({s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1)).id, s.b.constant(0).id}));
  }
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene at = e->evaluate(e->grid().frame_start(1));
  EXPECT_NEAR(at.nodes[readers[0]].properties[std::size_t(P::Value)][0], 0, 1e-9);
  EXPECT_NEAR(at.nodes[readers[1]].properties[std::size_t(P::Value)][0], 2.5, 1e-9) << "half of each strand, not of all";
}

TEST(SpaceLines, NoMoreRowsThanAreDrawn) {
  // Sampled, none there: a table that long needs no bytes for it.
  const auto made = [](std::uint32_t rows, std::uint32_t copies = 0, std::uint32_t strand = 0) {
    Rows s;
    s.camera();
    const auto t = s.table(rows);
    s.column(t, "at", Kind::Place, 3, S::ColumnSource::Sampled);
    const std::vector<std::uint32_t> one{5};
    s.samples(t, {{0, 0, 0}}, 1, &one);
    std::uint32_t over = 0;
    if (copies) {
      const auto many = s.table(copies);
      s.column(many, "at", Kind::Place, 3, S::ColumnSource::Sampled);
      s.samples(many, {{0, 0, 0}}, 1, &one);
      S::CopiesT c;
      c.table = many, c.place = 0;
      S::NodeKindUnion k;
      k.Set(std::move(c));
      over = s.add(std::move(k), 0, "Copies");
    }
    if (S::LinesT& l = s.of_lines(s.lines(t, 0, over)); strand) l.strand = strand, l.width_in = S::LineWidth::Space;
    ir::Diagnostics d;
    ir::build_package(s.wire(), d);
    return messages(d);
  };
  EXPECT_EQ(made(kMostLineRows), "");
  EXPECT_TRUE(has(made(kMostLineRows + 1), "LINES_INVALID", "for the 1048577 rows of")) << made(kMostLineRows + 1);
  EXPECT_EQ(made(kMostLineRows / 1024, 1024), "");
  EXPECT_TRUE(has(made(kMostLineRows / 1024 + 1, 1024), "LINES_INVALID", "for each of 1024 copies")) << made(kMostLineRows / 1024 + 1, 1024);
  EXPECT_EQ(made(kMostStrandRows, 0, 8), "") << "of strands four times as many";
  EXPECT_TRUE(has(made(kMostStrandRows + 8, 0, 8), "LINES_INVALID", "at most 4194304 can be"));
  EXPECT_TRUE(has(made(kMostStrandRows / 1024, 1024, 8), "NOT_DRAWN_YET", "is of strands under Copies"));
  EXPECT_TRUE(has(made(kMostStrandRows / 1024 + 8, 1024, 8), "LINES_INVALID", "for each of 1024 copies"));
}

TEST(SpaceLines, WhatIsNotDrawnYetIsSaidByName) {
  const auto why = [](auto&& change) {
    Threads s;
    change(s);
    ir::Diagnostics d;
    ir::build_package(s.wire(), d);
    return messages(d);
  };
  EXPECT_EQ(why([](Threads&) {}), "") << "one that states no base colour is not lit";
  EXPECT_TRUE(has(why([](Threads& s) { s.of().casts_shadows = true; }), "NOT_DRAWN_YET", "cast shadows"));
  EXPECT_TRUE(has(why([](Threads& s) { s.base(s.threads, P::BaseColor, constant({0, .5, 0})); }), "NOT_DRAWN_YET", "base_color over 0"));
  EXPECT_TRUE(has(why([](Threads& s) { s.tween(s.threads, P::BaseColor, s.t().root, constant({0, 0, 0}), constant({1, 1, 1})); }), "NOT_DRAWN_YET", "base_color over 0"));
  EXPECT_TRUE(has(why([](Threads& s) {  // copies of it, each with a light of its own
                    S::CopiesT c;
                    c.table = s.table, c.place = Threads::kAt;
                    S::NodeKindUnion k;
                    k.Set(std::move(c));
                    const auto copied = s.lines(s.table, Threads::kAt, s.add(std::move(k), 0, "Copies"));
                    const E v = s.b.column(s.reads(s.table, Threads::kWide));
                    s.base(copied, P::Emission, expr({v.id, v.id, v.id}));
                  }),
                  "NOT_DRAWN_YET", "has a Emission that each copy has its own of"));
  EXPECT_EQ(why([](Threads& s) { s.base(s.threads, P::BaseColor, constant({0, 0, 0})); }), "");
  EXPECT_EQ(why([](Threads& s) {
              s.base(s.threads, P::BaseColor, constant({1, 1, 1}));
              s.node().domain = S::RadiometricDomain::DisplayReferred;
            }),
            "")
      << "no light is on a drawing";
}

TEST(SpaceLines, WhatIsTheirsIsOnNothingElse) {
  const std::pair<P, const char*> theirs[] = {{P::MotionBlur, "motion_blur"}, {P::GlowColor, "glow_color"}, {P::GlowSize, "glow_size"}, {P::GlowStrength, "glow_strength"}};
  for (const auto& [id, name] : theirs) {
    Threads s;
    s.base(s.mesh(0), id, constant(id == P::GlowColor ? std::vector<double>{1, 1, 1} : std::vector<double>{.5}));
    const std::string text = refusal(s);
    EXPECT_TRUE(has(text, "PACKAGE_INVALID", name)) << text;
  }
  Threads own;
  own.of().glow = S::LineGlow::Stated;
  own.base(own.threads, P::MotionBlur, constant({.5}));
  own.base(own.threads, P::GlowColor, constant({1, .5, 0}));
  own.base(own.threads, P::GlowSize, constant({.3}));
  own.base(own.threads, P::TrimEnd, constant({.5}));
  EXPECT_TRUE(build(own));
}

TEST(SpaceLines, TheyNeedACameraAndTheFrameLoop) {
  Rows without;
  const auto t = without.table(2);
  without.constants(t, "at", Kind::Place, 3, {0, 0, 0, 1, 0, 0});
  without.lines(t, 0);
  const auto alone = build(without);
  ASSERT_TRUE(alone);
  ir::Diagnostics why;
  EXPECT_FALSE(SceneEvaluator::create(*alone->container, why));
  EXPECT_NE(messages(why).find("no Camera"), std::string::npos) << messages(why);

  Threads s;
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  EXPECT_TRUE(e->draws_3d());
  ir::Diagnostics d;
  EXPECT_FALSE(e->snapshot(0, {1}, d));
  EXPECT_TRUE(has(messages(d), "LINES_INVALID", "holds no Lines")) << messages(d);
}

TEST(SpaceLines, NoPictureOf2DContentHoldsThem) {
  // A group that shows as one is a picture of what is in it, which has no place for them among solids.
  Threads s;
  const auto g = s.group();
  s.base(g, P::LayerOpacity, constant({.5}));
  s.lines(s.table, Threads::kAt, g);
  const std::string text = refusal(s);
  EXPECT_NE(text.find("holds 3D content, "), std::string::npos) << text;
}

TEST(SpaceLines, WhatIsKeptIsWhichThereAre) {
  // Two instants at which a table has other rows keep other values, of a column that is the same at both and of a formula
  // too: a row that is not there has none.
  Threads s;
  s.column(s.table, "seen", Kind::Number, 1, S::ColumnSource::Sampled);
  s.formula(s.table, "way", {s.b.param(0), s.b.param(0), s.b.param(0)}, Kind::Place);
  const std::vector<std::uint32_t> first{0, 1}, then{2, 3};
  s.samples(s.table, {{1, 1}}, 1, &first);
  s.samples(s.table, {{1, 1}}, 1, &then);
  s.samples(s.table, {{0, 0}}, 1, &then);
  const auto built = build(s);
  ASSERT_TRUE(built && built->container);
  const ir::Container& c = *built->container;
  const PackageResources resources{[&c](std::uint32_t i) { return c.resource(i); }, std::uint32_t(c.resources.size())};
  const Graph graph = package_graph(*c.package(), resources);
  std::string error;
  auto open = RowTables::open(*c.package(), graph, resources, error);
  ASSERT_TRUE(open) << error;
  const auto tables = std::make_shared<const RowTables>(std::move(*open));
  const auto hash = [&](std::uint32_t column, std::int64_t sample) {
    RowWorking w(tables, std::make_shared<const RowAsk>(tables->keeping(s.table, std::vector<std::uint32_t>{column})));
    w.step({sample * kStep, {}});
    return w.done().hash;
  };
  for (const std::uint32_t column : {std::uint32_t(Threads::kWide), 7u}) {
    EXPECT_NE(hash(column, 0), hash(column, 1)) << column;
    EXPECT_EQ(hash(column, 1), hash(column, 2)) << column << ": of the same rows, whatever another column has";
  }
}

TEST(SpaceLines, TheirBoxIsOfWhatIsThereOfThem) {
  // Four points along x, turned a quarter to y and moved: two lines of two, or one of all, as the table's `line` says.
  const auto box = [](auto&& change) {
    Threads s;
    s.base(s.threads, P::Angle, constant({std::numbers::pi / 2}));
    s.base(s.threads, P::Translation, constant({0, 10, 0}));
    change(s);
    std::vector<std::uint32_t> readers;
    for (const std::uint32_t k : {1u, 4u}) {
      S::NodeKindUnion t;
      t.Set(S::TrackerT{});
      readers.push_back(s.add(std::move(t), 0, "Tracker"));
      auto r = std::make_unique<S::ReadT>();
      r->node = s.threads, r->channel = S::ReadChannel::AnchorBox, r->component = k;
      s.pkg->composition->reads.push_back(std::move(r));
      s.base(readers.back(), P::Value, expr({s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1)).id, s.b.constant(0).id}));
    }
    const auto built = build(s);
    EXPECT_TRUE(built);
    std::array<double, 2> out{};
    const auto e = built ? evaluator(*built) : std::nullopt;
    EXPECT_TRUE(e);
    if (!e) return out;
    const EvaluatedScene at = e->evaluate(e->grid().frame_start(1));
    for (std::size_t k = 0; k < 2; ++k) out[k] = at.nodes[readers[k]].properties[std::size_t(P::Value)][0];
    return out;
  };
  const auto near = [](std::array<double, 2> got, double low, double high) { return std::abs(got[0] - low) + std::abs(got[1] - high) < 1e-6; };
  EXPECT_TRUE(near(box([](Threads&) {}), 10, 13));
  EXPECT_TRUE(near(box([](Threads& s) { s.base(s.threads, P::TrimStart, constant({.5})), s.base(s.threads, P::TrimEnd, constant({.75})); }), 10.5, 12.75))
      << "of each line by itself";
  EXPECT_TRUE(near(box([](Threads& s) { s.of().line = kNone, s.base(s.threads, P::TrimEnd, constant({.5})); }), 10, 11.5));
  EXPECT_TRUE(near(box([](Threads& s) {  // shares of their own, which are not even
                     s.constants(s.table, "far", Kind::Number, 1, {0, .8f, .9f, 1});
                     s.of().line = kNone, s.of().along = 6;
                     s.base(s.threads, P::TrimEnd, constant({.4}));
                   }),
                   10, 10.5));
  EXPECT_TRUE(near(box([](Threads& s) {  // no row but the first two, by a formula of the row
                     s.formula(s.table, "seen", {s.b.op(ExprOp::Select, s.b.op(ExprOp::Lt, s.b.param(0), s.b.constant(1.5)), s.b.constant(1), s.b.constant(0))});
                     s.of().shown = 6;
                   }),
                   10, 11));
  EXPECT_TRUE(near(box([](Threads& s) {
                     s.formula(s.table, "way", {s.b.param(0) * s.b.param(0), s.b.constant(0), s.b.constant(0)}, Kind::Place);
                     s.of().place = 6;
                   }),
                   10, 19));
  EXPECT_TRUE(near(box([](Threads& s) { s.base(s.threads, P::TrimEnd, constant({0})); }), 0, 0)) << "nothing of them is there";
}

}  // namespace
}  // namespace palladion::eval::test
