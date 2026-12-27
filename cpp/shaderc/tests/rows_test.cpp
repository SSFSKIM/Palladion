// What the compiler says of a type that gives the rows of a table (palladion.shader's IDataRow), and the checker's run of it.
#include <gtest/gtest.h>

#include <unistd.h>

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "palladion/shaderc/client.h"
#include "palladion/shaderc/kernels.h"

namespace {

using namespace palladion::shaderc;

/// An IDataRow R whose eval begins at line 7.
std::string maker(const std::string& body, const std::string& fields = "Points skin; float x;", const std::string& row = "float3 place; uint there;", const std::string& run = "4",
                  const std::string& outside = "") {
  return "import palladion.shader;\n" + outside + "struct R : IDataRow {\n    struct Params { " + fields + " };\n    struct Row { " + row + " };\n    static const uint run = " + run +
         ";\n    static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) {\n" + body + "\n    }\n};\n";
}
/// The ordinary body: every row put, its place from `place`.
std::string each(const std::string& place, const std::string& more = "") {
  return "for (int i = 0; i < run; ++i) { Row row = {}; const int n = int(at.run * run) + i; row.place = " + place + "; " + more + " rows.put(i, row); }";
}

std::string said(const std::vector<std::unique_ptr<wire::MessageT>>& all) {
  std::string s;
  for (const auto& m : all) s += (m->error ? "" : "advice ") + m->file + ":" + std::to_string(m->line) + ": " + m->text + "\n";
  return s;
}
std::unique_ptr<wire::ResponseT> asked(const std::string& text, bool metal = false, const std::string& type = "R") {
  wire::RequestT q;
  q.compile = std::make_unique<wire::CompileT>();
  q.compile->files.push_back(std::make_unique<wire::FileT>());
  q.compile->files[0]->path = "look.slang", q.compile->files[0]->text = text;
  q.compile->type_name = type, q.compile->rows = true, q.compile->metal = metal, q.compile->frame_height = 8;
  auto r = Client::shared().ask(q);
  EXPECT_EQ(r->ended, wire::Ended::Well);
  return r;
}
std::string compiled(const std::string& text) {
  const auto r = asked(text);
  return r->compiled ? said(r->compiled->messages) : "no answer";
}

struct Try {
  std::vector<std::uint32_t> words{std::bit_cast<std::uint32_t>(1.0f)};
  std::uint32_t points = 100, calls = 25;
  std::vector<float> least, greatest;  // of the first output
  bool lie_known = true;
};
std::string tried(const std::string& text, const Try& with = {}) {
  const auto r = asked(text);
  if (!r->compiled || r->compiled->codes.empty()) return "does not compile: " + (r->compiled ? said(r->compiled->messages) : "");
  const wire::CompiledT& c = *r->compiled;
  wire::RequestT q;
  q.check = std::make_unique<wire::CheckT>();
  q.check->examined = c.examined, q.check->point = c.point, q.check->run = c.run, q.check->says_there = c.says_there;
  q.check->type_file = "look.slang", q.check->type_line = 2, q.check->seed = 7;
  auto& stand = *q.check->stands.emplace_back(std::make_unique<wire::CheckStandT>());
  stand.calls = with.calls;
  for (const auto& f : c.fields) {
    q.check->fields.push_back(std::make_unique<wire::FieldT>(*f));
    if (f->type != 10) continue;
    auto& p = *stand.points.emplace_back(std::make_unique<wire::CheckPointsT>());
    p.count = with.points;
    if (with.lie_known) p.box = {-1, -2, 0, 1, 2, 0.5f};
  }
  for (const auto& f : c.outputs) q.check->outputs.push_back(std::make_unique<wire::FieldT>(*f)), stand.bounds.push_back(std::make_unique<wire::CheckBoundsT>());
  stand.bounds[0]->least = with.least, stand.bounds[0]->greatest = with.greatest;
  q.check->scene.push_back(std::make_unique<wire::CheckValuesT>());
  q.check->scene[0]->words = with.words;
  const auto a = Client::shared().ask(q);
  EXPECT_EQ(a->ended, wire::Ended::Well);
  return a->checked ? said(a->checked->messages) : "no answer";
}
void has(const std::string& all, const std::string& what, const std::string& text = "") { EXPECT_NE(all.find(what), all.npos) << all << text; }

const std::string kCrease = R"(import palladion.shader;
struct Crease : IDataRow {
    struct Params { Points skin; Eye eye; [Range(0, 1)] float smile; int2 first[2]; Points hair; };
    struct Row { float3 place; int kind; uint there; uint2 pair; };
    static const uint run = 32;
    static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) {
        for (int i = 0; i < run; ++i) {
            const PosedPoint q = p.skin.at(p.first[1].x + 32 * int(at.run) + i);
            const float side = dot(q.normal, -p.eye.ray(p.eye.seen(q.place).xy).towards);
            if (side < 0.1) continue;
            Row row;
            row.place = q.place + p.smile * sin(3.1416 * float(i) / float(run - 1)) * 0.01 * q.normal + 0.1 * p.hair.local(i).place;
            row.kind = -i;
            row.pair = uint2(i, at.runs);
            row.there = 1u;
            rows.put(i, row);
        }
    }
};
)";

TEST(ShadercRows, AMakerCompilesForBothTargetsAndTellsWhatItGives) {
  const auto r = asked(kCrease, true, "Crease");
  ASSERT_TRUE(r->compiled);
  const wire::CompiledT& c = *r->compiled;
  ASSERT_EQ(said(c.messages), "");
  EXPECT_EQ(c.point, 8);
  EXPECT_EQ(c.run, 32u);
  EXPECT_TRUE(c.says_there);
  EXPECT_GT(c.operations, 32u * 20);
  const auto told = [](const auto& fields) {
    std::string s;
    for (const auto& f : fields) s += f->name + " " + std::to_string(f->type) + " " + std::to_string(f->size) + " " + std::to_string(f->elements) + "\n";
    return s;
  };
  EXPECT_EQ(told(c.fields), "skin 10 1 1\neye 11 1 1\nsmile 0 1 1\nfirst 1 2 2\nhair 10 1 1\n");
  EXPECT_EQ(told(c.outputs), "place 0 3 1\nkind 1 1 1\nthere 2 1 1\npair 2 2 1\n");
  ASSERT_EQ(c.codes.size(), 2u);
  EXPECT_NE(std::string(c.codes[1]->code.begin(), c.codes[1]->code.end()).find("[[kernel]]"), std::string::npos);
  const std::string path = ::testing::TempDir() + "pld_rows_" + std::to_string(::getpid()) + ".spv";
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(c.codes[0]->code.data()), std::streamsize(c.codes[0]->code.size()));
  EXPECT_EQ(std::system((std::string(PLD_SPIRV_VAL) + " --target-env vulkan1.3 " + path).c_str()), 0);
  std::remove(path.c_str());
}

TEST(ShadercRows, WhatMayBeWritten) {
  EXPECT_EQ(compiled(maker(each("p.skin.at(n).place", "row.there = 1u;"))), "");
  EXPECT_EQ(compiled(maker(each("p.skin.at(n).place"))), "");
  // One row to a call, and nothing read at all.
  EXPECT_EQ(compiled(maker("Row row = { float(at.run) }; rows.put(row);", "", "float x;", "1")), "");
  // `run` by what stands beside it, a walk that a row goes on from the last, and a function that is handed the rows.
  EXPECT_EQ(compiled(maker("float3 q = p.skin.at(0).place; for (int i = 0; i < run; ++i) { for (int k = 0; k < 200; ++k) q += 0.01 * sin(q.yzx); one(rows, i, q); }",
                           "Points skin; Eye eye; float4x4 m; bool3 b; uint n[5];", "float3 place;", "kLine * 2", "static const uint kLine = 16; void one(inout Rows<R.Row> rows, int i, float3 q) { rows.put(i, { q }); }")),
            "");
}

TEST(ShadercRows, AColumnHoldsNumbers) {
  const auto refused = [](const std::string& row, const std::string& what) {
    const std::string s = compiled(maker("", "float x;", row));
    EXPECT_TRUE(s.starts_with("look.slang:4: Row's field ")) << s;
    has(s, what, row);
  };
  refused("bool lit;", "\"lit\" is a bool; a column holds float, int or uint, 1 to 4 to a row; say yes and no as a uint, 1 and 0");
  refused("float3x3 turn;", "\"turn\" is a ");
  refused("float w[3];", "give several fields, a column each");
  refused("half x;", "\"x\" is a half");
  refused("double x;", "\"x\" is a double");
  refused("PosedPoint at;", "\"at\" is a ");
  refused("float there;", "`there` says which rows there are: uint there");
  refused("uint2 there;", "uint there");
  refused("[Range(0, 1)] float x;", "said in the script");
  has(compiled(maker("", "float x;", "")), "Row has no field");
}

TEST(ShadercRows, WhatItReadsIsNumbersPointsAndTheEye) {
  const auto refused = [](const std::string& fields, const std::string& what) {
    const std::string s = compiled(maker("", fields));
    EXPECT_TRUE(s.starts_with("look.slang:3: Params' field ")) << s;
    has(s, what, fields);
  };
  for (const std::string one : {"Tex2D t;", "Tex2DUint t;", "Sampler t;", "Field3<float> t;"}) refused(one, "\"t\" is a ");
  refused("Points skin[2];", "a field of its own");
  std::string many;
  for (char c = 'a'; c <= 'q'; ++c) many += std::string("Points ") + c + "; ";
  refused(many, "the points of 16 meshes at the most");
  // And nothing else reads those.
  wire::RequestT q;
  q.compile = std::make_unique<wire::CompileT>();
  q.compile->files.push_back(std::make_unique<wire::FileT>());
  q.compile->files[0]->path = "look.slang", q.compile->type_name = "E", q.compile->frame_height = 8;
  q.compile->files[0]->text = "import palladion.shader;\nstruct E : IFrameEffect {\n struct Params { Points skin; };\n static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return c; }\n};\n";
  has(said(Client::shared().ask(q)->compiled->messages), "look.slang:3: Params' field \"skin\" is a Points; only what gives rows, an IDataRow, reads that");
}

TEST(ShadercRows, WhatIsWrongIsToldAtTheLine) {
  has(compiled("import palladion.shader;\nstruct R { struct Params {}; };\n"), "R is no IDataRow");
  has(compiled(maker("", "float x;", "float x;", "0")), "a `run` of 0");
  has(compiled(maker("", "float x;", "float x;", "100000")), "a `run` of 100000; a call gives 1 to 65536 rows");
  has(compiled(maker("PldRows.put<Row>(0u, 5, {});")), "look.slang:7: uses PldRows, a name of the engine's own");
  has(compiled(maker("Points q = pldPoints(3, 7u);")), "look.slang:7: uses pldPoints");
  has(compiled(maker("rows.first = 3u;")), "look.slang:7: ");
  // A loop without a limit, and a call that a card would hang on.
  has(compiled(maker("float t = p.x; while (t < 1.0) t *= p.x; rows.put(0, {});")), "look.slang:7: ");
  has(compiled(maker("float t = p.x; for (int i = 0; i < 3000000; ++i) t = sin(t) * p.x; for (int i = 0; i < 4; ++i) rows.put(i, { float3(t), 1u });")), "operations in one call, with each loop at its limit, and one thread");
  const std::string dear = compiled(maker("float t = p.x; for (int i = 0; i < 300000; ++i) t = sin(t) * p.x; for (int i = 0; i < 4; ++i) rows.put(i, { float3(t), 1u });"));
  EXPECT_TRUE(dear.starts_with("advice look.slang:7: ")) << dear;
}

TEST(ShadercRows, ATypeSaysWhichRowsThereAreOrNothingOfIt) {
  const auto says = [](const std::string& more, const std::string& row = "float3 place; uint there;") { return asked(maker(each("p.skin.at(n).place", more), "Points skin; float x;", row))->compiled->says_there; };
  EXPECT_FALSE(says(""));
  EXPECT_FALSE(says("", "float3 place;"));
  EXPECT_FALSE(says("row.there = 0u;"));  // as a row begun with {} has it
  EXPECT_TRUE(says("row.there = 1u;"));
  EXPECT_TRUE(says("row.there = n % 3 == 0 ? 0u : 1u;"));
  EXPECT_TRUE(says("if (p.x > 0.5) row.there = 1u;"));
}

TEST(ShadercRows, AMakerIsTriedBeforeAGpuSeesIt) {
  EXPECT_EQ(tried(maker(each("p.skin.at(n).place", "row.there = 1u;"))), "");
  EXPECT_EQ(tried(maker(each("p.skin.at(n).place"))), "");
  // No finite number; a value on no path set.
  has(tried(maker(each("p.skin.at(n).place / (p.x - 1.0)"))), "look.slang:7: gives what is no finite number, from ");
  has(tried(maker(each("sqrt(p.skin.at(n).place)"))), "look.slang:7: gives what is no finite number, from ");
  has(tried(maker("for (int i = 0; i < run; ++i) { Row row; if (p.x > 5.0) row.place = 1.0; row.there = 1u; rows.put(i, row); }")), "look.slang:7: ");
  // Past the points there are.
  const std::string past = tried(maker(each("p.skin.at(n + 1).place")));
  has(past, "advice look.slang:7: asks for point 100 of `skin`, whose last is 99, and is given the last one: hold the number there yourself");
  has(tried(maker(each("p.skin.local(n - 2).place"))), "asks for point -2 of `skin`, whose last is 99, and is given the first one");
  EXPECT_EQ(tried(maker(each("p.skin.at(min(n + 1, int(p.skin.count) - 1)).place"))), "");
  // Whole numbers a column cannot hold.
  has(tried(maker("for (int i = 0; i < run; ++i) rows.put(i, { 16777217 + i });", "Points skin; float x;", "int n;")), "look.slang:7: gives `n` the whole number 1677721");
  EXPECT_EQ(tried(maker("for (int i = 0; i < run; ++i) rows.put(i, { -16777216 });", "Points skin; float x;", "int n;")), "");
  // A row that is none of the call's.
  has(tried(maker("for (int i = 0; i <= run; ++i) rows.put(i, { float3(0.0), 1u });")), "puts row 4 of a call, which gives rows 0 to 3");
}

TEST(ShadercRows, ARowLeftOutIsADesignOrAMistake) {
  const auto rows = [](const std::string& when, const std::string& row) {
    return maker("for (int i = 0; i < run; ++i) { if (" + when + ") continue; Row row = {}; row.place = p.skin.at(i).place; rows.put(i, row); }", "Points skin; float x;", row);
  };
  has(tried(rows("i == 2", "float3 place;")), "look.slang:2: leaves out 1 of the 4 rows of a call, the first of them 2, and its Row does not say which are there: give it a `uint there;`");
  EXPECT_EQ(tried(rows("i == 2", "float3 place; uint there;")), "");
  EXPECT_EQ(tried(rows("true", "float3 place; uint there;")), "");
  // A row that is said not to be there needs nothing else; one that is there needs all.
  const auto put = [](const std::string& there) { return maker("for (int i = 0; i < run; ++i) { Row row; row.there = " + there + "; if (i != 2) row.place = p.skin.at(i).place; rows.put(i, row); }"); };
  EXPECT_EQ(tried(put("i == 2 ? 0u : 1u")), "");
  has(tried(put("1u")), "look.slang:7: ");
  // What takes itself out altogether.
  has(tried(maker(each("p.skin.at(n).place", "row.there = p.x > 5.0 ? 1u : 0u;"))), "puts rows and says of none of them that it is there");
}

TEST(ShadercRows, HowOftenAValueIsHeldToItsBoundsIsTold) {
  Try with;
  with.least = {-1, -2, 0}, with.greatest = {1, 2, 0.5f};
  EXPECT_EQ(tried(maker(each("p.skin.at(n).place")), with), "");
  const std::string s = tried(maker(each("p.skin.at(n).place + float3(0.0, 0.0, 0.4)")), with);
  has(s, "gives `place` past what the script says it lies between in ");
  has(s, ".z is ");
  has(s, "where 0.5 is its greatest");
  EXPECT_TRUE(s.starts_with("advice look.slang:2: ")) << s;
  with.lie_known = false;  // where they lie is a guess, and nothing to be told
  EXPECT_EQ(tried(maker(each("p.skin.at(n).place + float3(0.0, 0.0, 9.0)")), with), "");
}

}  // namespace
