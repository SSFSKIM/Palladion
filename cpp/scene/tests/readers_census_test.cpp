// D19's tripwire on its readers' table (the plan's D19, the traps: "the list is a fourth mirror"):
// per file of cpp/eval/src and cpp/scene/src, the count of the tokens through which a node's world
// transform, world bounds and inherited stroke scale are read, held in tests/data/readers_census.txt.
// A count that changed fails, naming the file and D19: a reader was added or removed, and it enters
// D19's table before the held count is edited (DISABLED_PrintTable prints the table as it is now).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Table = std::map<std::string, std::size_t>;

/// The tokens: the three fields, and the calls of the cpp/eval functions that take them from a node.
constexpr const char* kTokens[] = {".world",       ".bounds",      "stroke_scale",        "stroke_width(",
                                   "drawn_path(", "stroke_reach(", "drawn_half_extents("};
constexpr const char* kDirectories[] = {"cpp/eval/src", "cpp/scene/src"};

/// The file's code with its comments taken out (line comments and block comments; string literals
/// are not parsed, and none of these files holds a comment marker in one).
std::string code_of(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (std::size_t k = 0; k < text.size();) {
    if (text.compare(k, 2, "//") == 0) {
      k = text.find('\n', k);
      if (k == std::string::npos) break;
    } else if (text.compare(k, 2, "/*") == 0) {
      k = text.find("*/", k + 2);
      if (k == std::string::npos) break;
      k += 2;
    } else {
      out += text[k++];
    }
  }
  return out;
}

std::size_t count_tokens(const std::string& code) {
  std::size_t n = 0;
  for (const char* token : kTokens)
    for (std::size_t at = code.find(token); at != std::string::npos; at = code.find(token, at + 1)) ++n;
  return n;
}

Table census(const fs::path& root) {
  Table out;
  for (const char* dir : kDirectories)
    for (const auto& entry : fs::directory_iterator(root / dir)) {
      const std::string ext = entry.path().extension().string();
      if (!entry.is_regular_file() || (ext != ".cpp" && ext != ".h")) continue;
      std::ifstream in(entry.path(), std::ios::binary);
      std::stringstream text;
      text << in.rdbuf();
      out[(fs::path(dir) / entry.path().filename()).generic_string()] = count_tokens(code_of(text.str()));
    }
  return out;
}

Table read_table(const fs::path& path) {
  Table out;
  std::ifstream in(path);
  for (std::string line; std::getline(in, line);) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream row(line);
    std::string file;
    std::size_t count = 0;
    if (row >> file >> count) out[file] = count;
  }
  return out;
}

/// Each file whose count differs from the table's, named with D19; a file the table lacks counts
/// only when it holds such a token.
std::vector<std::string> differences(const Table& held, const Table& now) {
  std::vector<std::string> out;
  const std::string why =
      ": a reader of a node's world transform, world bounds or stroke scale was added or removed. It enters the "
      "plan's D19 (the readers' table) before this count is changed in tests/data/readers_census.txt";
  for (const auto& [file, count] : now) {
    const auto it = held.find(file);
    if (it == held.end()) {
      if (count) out.push_back(file + ": " + std::to_string(count) + " tokens, a file the table does not hold" + why);
    } else if (it->second != count) {
      out.push_back(file + ": " + std::to_string(count) + " tokens where the table holds " + std::to_string(it->second) +
                    why);
    }
  }
  for (const auto& [file, count] : held)
    if (!now.contains(file) && count)
      out.push_back(file + ": gone, where the table holds " + std::to_string(count) + " tokens" + why);
  return out;
}

std::string joined(const std::vector<std::string>& v) {
  std::string s;
  for (const std::string& x : v) s += x + "\n";
  return s;
}

TEST(ReadersCensus, EveryFileCountsWhatTheTableHolds) {
  const Table held = read_table(PLD_SCENE_CENSUS);
  ASSERT_FALSE(held.empty());
  const std::vector<std::string> d = differences(held, census(PLD_SOURCE_ROOT));
  EXPECT_TRUE(d.empty()) << joined(d);
}

TEST(ReadersCensus, AChangedCountFailsNamingTheFileAndD19) {
  const Table now = census(PLD_SOURCE_ROOT);
  ASSERT_TRUE(now.contains("cpp/scene/src/writer.cpp"));
  Table held = now;
  held["cpp/scene/src/writer.cpp"] += 1;  // a reader removed since the table was made
  std::vector<std::string> d = differences(held, now);
  ASSERT_EQ(d.size(), 1u);
  EXPECT_NE(d[0].find("cpp/scene/src/writer.cpp"), std::string::npos) << d[0];
  EXPECT_NE(d[0].find("D19"), std::string::npos) << d[0];
  held = now;
  held.erase("cpp/eval/src/scene.cpp");  // a file the table does not hold, with readers
  d = differences(held, now);
  ASSERT_EQ(d.size(), 1u);
  EXPECT_NE(d[0].find("cpp/eval/src/scene.cpp"), std::string::npos) << d[0];
  // A comment that names a field is no reader.
  EXPECT_EQ(count_tokens(code_of("x = n.world; // n.world\n/* stroke_width( */ y = n.bounds;")), 2u);
}

// -- the stroke proxy (readers.cpp stroke_node) --------------------------------------------------

/// A function's body in `code` (comments taken out): from the brace after `signature` to its match,
/// its whitespace collapsed to single spaces; empty when the signature is not found.
std::string body_of(const std::string& code, const std::string& signature) {
  const std::size_t at = code.find(signature);
  if (at == std::string::npos) return {};
  std::size_t k = code.find('{', at + signature.size());
  if (k == std::string::npos) return {};
  std::string out;
  int depth = 0;
  for (; k < code.size(); ++k) {
    const char c = code[k];
    depth += c == '{' ? 1 : c == '}' ? -1 : 0;
    const bool space = c == ' ' || c == '\n' || c == '\t' || c == '\r';
    if (!space) out += c;
    else if (!out.empty() && out.back() != ' ') out += ' ';
    if (depth == 0) break;
  }
  return out;
}

std::uint64_t fnv1a(const std::string& s) {
  std::uint64_t h = 1469598103934665603u;
  for (unsigned char c : s) h = (h ^ c) * 1099511628211u;
  return h;
}

std::string text_of(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::stringstream text;
  text << in.rdbuf();
  return code_of(text.str());
}

/// What a body reads of its node `n`: a property by name (`n[S::PropertyId::StrokeWidth]`) or a field
/// (`n.stroke_scale`); and the functions it hands `n` to.
struct NodeReads {
  std::set<std::string> values, through;
};
NodeReads node_reads(const std::string& body) {
  NodeReads out;
  static const std::regex access(R"(\bn\s*(\.\s*(\w+)|\[([^\]]*)\]))");
  for (auto it = std::sregex_iterator(body.begin(), body.end(), access); it != std::sregex_iterator(); ++it) {
    const std::smatch& m = *it;
    if (m[2].matched) {
      out.values.insert(m[2].str());
    } else {
      static const std::regex property(R"(PropertyId::(\w+))");
      std::smatch p;
      const std::string inside = m[3].str();
      out.values.insert(std::regex_search(inside, p, property) ? "property " + p[1].str() : "[" + inside + "]");
    }
  }
  static const std::regex call(R"((\w+)\s*\(([^()]*)\))");
  static const std::regex bare_n(R"((^|[^\w.])n($|[^\w]))");
  for (auto it = std::sregex_iterator(body.begin(), body.end(), call); it != std::sregex_iterator(); ++it)
    if (std::regex_search((*it)[2].str(), bare_n)) out.through.insert((*it)[1].str());
  return out;
}

/// The three cpp/eval functions the proxy is handed to, by the signature of their definition in
/// cpp/eval/src/frame_snapshot.cpp, and the hash of each body as the proxy's field list was checked
/// against it (readers.cpp stroke_node's comment).
struct EvalFunction {
  const char* name;
  const char* signature;
  std::uint64_t hash;
};
constexpr EvalFunction kStrokeFunctions[] = {
    {"stroke_width", "double stroke_width(const EvaluatedNode& n)", 2988831828522637058u},
    {"stroke_reach", "double stroke_reach(const SceneEvaluator::Impl& e, const EvaluatedNode& n, std::uint32_t i)",
     18242379463853137668u},
    {"drawn_half_extents",
     "std::array<double, 2> drawn_half_extents(const SceneEvaluator::Impl& e, const EvaluatedNode& n, std::uint32_t i)",
     2823019359733423568u},
};

/// The node type the three functions read, as checked: eval::EvaluatedNode's definition (its fields in
/// order and its accessor, operator[], through which `n[S::PropertyId::StrokeWidth]` reads), pinned by the
/// hash of its code. A field moved or retyped, or the accessor changed, fails as a body does.
constexpr const char* kNodeHeader = "cpp/eval/include/palladion/eval/scene.h";
constexpr const char* kNodeSignature = "struct EvaluatedNode";
constexpr std::uint64_t kNodeHash = 12946123759830549840u;

/// The proxy's trap: the three functions' code as checked (a body changed fails, printing what it now
/// reads of a node), and what they read of a node, following the calls among them, against what
/// stroke_node copies into its node. A read through any other function fails, as it is not followed.
TEST(ReadersCensus, TheStrokeProxyCopiesWhatItsThreeEvalFunctionsReadOfANode) {
  const fs::path root = PLD_SOURCE_ROOT;
  const std::string eval = text_of(root / "cpp/eval/src/frame_snapshot.cpp");
  std::map<std::string, NodeReads> reads;
  for (const EvalFunction& f : kStrokeFunctions) {
    const std::string body = body_of(eval, f.signature);
    ASSERT_FALSE(body.empty()) << f.name << "'s definition was not found in cpp/eval/src/frame_snapshot.cpp as `"
                               << f.signature << "`: the stroke proxy (readers.cpp stroke_node) is checked again";
    reads[f.name] = node_reads(body);
    std::string now;
    for (const std::string& v : reads[f.name].values) now += " " + v;
    for (const std::string& t : reads[f.name].through) now += " through " + t;
    EXPECT_EQ(fnv1a(body), f.hash) << f.name << " changed in cpp/eval/src/frame_snapshot.cpp; it reads of a node:" << now
                                   << ". Check the stroke proxy (readers.cpp stroke_node) and its list against it, "
                                      "then set this hash to "
                                   << fnv1a(body) << "\n" << body;
  }
  const std::string node = body_of(text_of(root / kNodeHeader), kNodeSignature);
  ASSERT_FALSE(node.empty()) << "eval::EvaluatedNode's definition was not found in " << kNodeHeader;
  EXPECT_EQ(fnv1a(node), kNodeHash) << "eval::EvaluatedNode changed in " << kNodeHeader
                                    << ": check the stroke proxy (readers.cpp stroke_node, evaluated_node_shape) and "
                                       "what its accessor reads, then set this hash to "
                                    << fnv1a(node) << "\n" << node;
  std::set<std::string> read;
  for (const auto& [name, r] : reads) {
    read.insert(r.values.begin(), r.values.end());
    for (const std::string& t : r.through)
      EXPECT_TRUE(reads.contains(t)) << name << " hands the node to " << t << ", which this census does not follow";
  }
  const std::string proxy = body_of(text_of(root / "cpp/scene/src/readers.cpp"),
                                    "const eval::EvaluatedNode& stroke_node(const NodeRef& r)");
  ASSERT_FALSE(proxy.empty()) << "readers.cpp's stroke_node was not found";
  std::set<std::string> copied;
  static const std::regex field(R"(\bn\.(\w+)\s*(\[([^\]]*)\])?\s*=[^=])");
  static const std::regex property(R"(PropertyId::(\w+))");
  for (auto it = std::sregex_iterator(proxy.begin(), proxy.end(), field); it != std::sregex_iterator(); ++it) {
    std::smatch p;
    const std::string index = (*it)[3].str();
    copied.insert((*it)[1].str() == "properties" && std::regex_search(index, p, property) ? "property " + p[1].str()
                                                                                         : (*it)[1].str());
  }
  EXPECT_EQ(copied, read) << "the stroke proxy (readers.cpp stroke_node) copies other values than its three cpp/eval "
                             "functions read of a node";
  EXPECT_EQ(read, (std::set<std::string>{"property StrokeWidth", "stroke_scale"}));
}

TEST(ReadersCensus, AChangedNodeAccessorOrFieldOrderFailsTheProxysTrap) {
  // The definition as it is passes; its accessor reading another row, or two fields of one type
  // swapped (which the structured binding in readers.cpp does not see), does not.
  const std::string text = text_of(fs::path(PLD_SOURCE_ROOT) / kNodeHeader);
  const std::string node = body_of(text, kNodeSignature);
  ASSERT_FALSE(node.empty());
  EXPECT_EQ(fnv1a(node), kNodeHash);
  std::string accessor = text;
  const std::string row = "return properties[std::size_t(id)];";
  ASSERT_NE(accessor.find(row), std::string::npos);
  accessor.replace(accessor.find(row), row.size(), "return properties[std::size_t(id) + 1];");
  EXPECT_NE(fnv1a(body_of(accessor, kNodeSignature)), kNodeHash);
  std::string swapped = text;
  const std::string world = "Mat4 world{};", local = "Mat4 local{};";
  ASSERT_NE(swapped.find(world), std::string::npos);
  ASSERT_NE(swapped.find(local), std::string::npos);
  swapped.replace(swapped.find(world), world.size(), "Mat4 local_{};");
  swapped.replace(swapped.find(local), local.size(), world);
  swapped.replace(swapped.find("Mat4 local_{};"), std::string("Mat4 local_{};").size(), local);
  EXPECT_NE(fnv1a(body_of(swapped, kNodeSignature)), kNodeHash);
}

TEST(ReadersCensus, AStrokeFunctionReadingAnotherValueOfANodeFailsTheProxysTrap) {
  const std::string held = "{ return n[S::PropertyId::StrokeWidth][0] * n.stroke_scale; }";
  const std::string changed = "{ return n[S::PropertyId::StrokeWidth][0] * n.stroke_scale * n.opacity; }";
  EXPECT_NE(fnv1a(held), fnv1a(changed));
  EXPECT_EQ(node_reads(held).values, (std::set<std::string>{"property StrokeWidth", "stroke_scale"}));
  EXPECT_EQ(node_reads(changed).values, (std::set<std::string>{"opacity", "property StrokeWidth", "stroke_scale"}));
  // Handed on: `e.nodes[i]` is no read of the node, and a call with `n` among its arguments is.
  const NodeReads r = node_reads("{ const NodePrep& p = e.nodes[i]; return f32(stroke_width(n)) + g(e, n, i); }");
  EXPECT_TRUE(r.values.empty());
  EXPECT_EQ(r.through, (std::set<std::string>{"g", "stroke_width"}));
}

TEST(ReadersCensus, DISABLED_PrintTable) {
  std::cout << "# D19's readers' census: per file, the tokens reading a node's world transform, world bounds or\n"
               "# stroke scale (readers_census_test.cpp). Edited only with the plan's D19 (the readers' table).\n";
  for (const auto& [file, count] : census(PLD_SOURCE_ROOT)) std::cout << file << " " << count << "\n";
}

}  // namespace
