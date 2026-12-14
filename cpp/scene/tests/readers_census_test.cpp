// D19's tripwire on its readers' table (the plan's D19, the traps: "the list is a fourth mirror"):
// per file of cpp/eval/src and cpp/scene/src, the count of the tokens through which a node's world
// transform, world bounds and inherited stroke scale are read, held in tests/data/readers_census.txt.
// A count that changed fails, naming the file and D19: a reader was added or removed, and it enters
// D19's table before the held count is edited (DISABLED_PrintTable prints the table as it is now).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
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

TEST(ReadersCensus, DISABLED_PrintTable) {
  std::cout << "# D19's readers' census: per file, the tokens reading a node's world transform, world bounds or\n"
               "# stroke scale (readers_census_test.cpp). Edited only with the plan's D19 (the readers' table).\n";
  for (const auto& [file, count] : census(PLD_SOURCE_ROOT)) std::cout << file << " " << count << "\n";
}

}  // namespace
