// D2's tripwire (the plan's D2, its second bullet): N1 restates three things of cpp/eval/ by hand,
// and each mirrored region's recorded digest is held in tests/data/mirrors.txt. A region is the
// narrowest thing mirrored: for frame_snapshot.cpp and static_path.cpp the file; for scene.cpp the
// extent of run_geometry and the geometry case of run_step; for reads.cpp the functions D5 restates;
// for captures.cpp a warp's sources. A region is found by its own parse of the source (a function's
// extent by its signature and its braces, a case's by its label), which edits nothing under
// cpp/eval/. A digest that differs fails, naming the file, the region, both digests, the mirror that
// restates it, what to check there, and the line of tests/data/mirrors.txt to edit once N1's side has
// read the change; a region the extractor cannot find fails by name. scene-values (ci/jobs.d/n1.toml)
// runs Mirrors.*, and so does unit, with pld_scene_test. DISABLED_PrintDigests prints the table as
// the sources stand.
#include <gtest/gtest.h>

#include <blake3.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

struct Mirror {
  const char* name;   // which of N1's mirrors restates the region
  const char* where;  // and where it lives in cpp/scene/
  const char* check;  // what to check there
};
constexpr Mirror kRecordWriter{"the record writer (D2 a)", "cpp/scene/src/writer.{h,cpp}",
                               "every draw, lattice draw, card, Tier-1 draw, light, view and collapse rule "
                               "the writer restates writes what the changed Realizer writes"};
constexpr Mirror kVaries{"the analysis of what varies (D2 b, D5)", "cpp/scene/src/varies.cpp",
                         "D5's rule per channel and its four differences still cover what the change makes a step "
                         "or a read depend on"};
constexpr Mirror kMemo{"the generator memo's key and value (D2 c, D7)", "cpp/scene/src/memo.h and worker.cpp",
                       "the memo's key still holds everything the geometry step reads, and its value everything it "
                       "writes into the scene"};

struct Region {
  const char* name;     // the region's name in the table
  const char* file;     // under the source root
  const char* signature;  // a function's signature, up to its parameter list; empty: the whole file
  const char* label;      // within that function, a case label (with its colon); empty: the whole function
  const Mirror* mirror;
};
constexpr Region kRegions[] = {
    {"frame_snapshot.cpp", "cpp/eval/src/frame_snapshot.cpp", "", "", &kRecordWriter},
    {"static_path.cpp", "cpp/eval/src/static_path.cpp", "", "", &kVaries},
    {"read_dependencies", "cpp/eval/src/reads.cpp", "std::vector<std::size_t> read_dependencies(", "", &kVaries},
    {"progress_clip_varies", "cpp/eval/src/reads.cpp", "bool progress_clip_varies(", "", &kVaries},
    {"facts_through_reads", "cpp/eval/src/reads.cpp", "std::optional<std::vector<NodeFacts>> facts_through_reads(", "",
     &kVaries},
    {"read_graph", "cpp/eval/src/reads.cpp", "std::optional<ReadGraph> read_graph(", "", &kVaries},
    {"point_frames", "cpp/eval/src/reads.cpp", "std::vector<std::uint32_t> point_frames(", "", &kVaries},
    {"subtree_box(EvaluatedScene)", "cpp/eval/src/reads.cpp",
     "std::array<double, 6> subtree_box(std::uint32_t node, bool anchors, const EvaluatedScene& scene", "", &kVaries},
    {"subtree_box(StepScene)", "cpp/eval/src/reads.cpp",
     "std::array<double, 6> subtree_box(std::uint32_t node, bool anchors, const StepScene& scene", "", &kVaries},
    {"run_geometry", "cpp/eval/src/scene.cpp", "void SceneEvaluator::Impl::run_geometry(", "", &kMemo},
    {"run_step's geometry case", "cpp/eval/src/scene.cpp", "void SceneEvaluator::Impl::run_step_at(",
     "case EvalStep::Kind::Geometry:", &kMemo},
    {"warp", "cpp/eval/src/captures.cpp", "std::shared_ptr<const EvaluatedPath> warp(", "", &kMemo},
};

/// The positions of `text` that are code: comments, string and character literals masked out (a
/// digit separator, a quote after a letter or digit, is code).
std::vector<bool> code_mask(const std::string& text) {
  std::vector<bool> code(text.size(), true);
  for (std::size_t k = 0; k < text.size();) {
    const auto skip_to = [&](std::size_t end) {
      end = std::min(end, text.size());
      for (std::size_t j = k; j < end; ++j) code[j] = false;
      k = end;
    };
    if (text.compare(k, 2, "//") == 0) {
      skip_to(text.find('\n', k));
    } else if (text.compare(k, 2, "/*") == 0) {
      const std::size_t e = text.find("*/", k + 2);
      skip_to(e == std::string::npos ? e : e + 2);
    } else if (text.compare(k, 2, "R\"") == 0 && (k == 0 || !std::isalnum(static_cast<unsigned char>(text[k - 1])))) {
      const std::size_t open = text.find('(', k);
      const std::string close = ")" + text.substr(k + 2, open - k - 2) + "\"";
      const std::size_t e = text.find(close, open);
      skip_to(e == std::string::npos ? e : e + close.size());
    } else if (text[k] == '"' ||
               (text[k] == '\'' && (k == 0 || !std::isalnum(static_cast<unsigned char>(text[k - 1]))))) {
      const char q = text[k];
      std::size_t j = k + 1;
      while (j < text.size() && text[j] != q) j += text[j] == '\\' ? 2 : 1;
      skip_to(j + 1);
    } else {
      ++k;
    }
  }
  return code;
}

struct Found {
  std::string text;
  std::string error;  // why it was not found
};

/// The end (one past) of the block whose '{' is at `open`, or npos.
std::size_t block_end(const std::string& t, const std::vector<bool>& code, std::size_t open) {
  int depth = 0;
  for (std::size_t k = open; k < t.size(); ++k) {
    if (!code[k]) continue;
    if (t[k] == '{') ++depth;
    else if (t[k] == '}' && --depth == 0) return k + 1;
  }
  return std::string::npos;
}

bool at_word(const std::string& t, std::size_t k, const std::string& w) {
  return t.compare(k, w.size(), w) == 0 && (k == 0 || !std::isalnum(static_cast<unsigned char>(t[k - 1])));
}

/// The region `r` of `text`: the whole text; or the one definition whose signature begins with
/// r.signature, from that line's start to its closing brace; or, within it, the case r.label from
/// the label to the next case or default label of its switch, or the switch's end.
Found extract(const std::string& text, const Region& r) {
  if (!*r.signature) return {text, ""};
  const std::vector<bool> code = code_mask(text);
  std::vector<std::pair<std::size_t, std::size_t>> defs;  // [line start, one past the closing brace)
  const std::string sig = r.signature;
  for (std::size_t at = text.find(sig); at != std::string::npos; at = text.find(sig, at + 1)) {
    if (!code[at] || (at > 0 && (std::isalnum(static_cast<unsigned char>(text[at - 1])) || text[at - 1] == '_')))
      continue;
    int parens = 0;
    std::size_t k = at;  // from the signature's start: its '(' opens the parameter list
    for (; k < text.size(); ++k) {
      if (!code[k]) continue;
      if (text[k] == '(') ++parens;
      else if (text[k] == ')') --parens;
      else if (parens == 0 && (text[k] == '{' || text[k] == ';')) break;
    }
    if (k >= text.size() || text[k] == ';') continue;  // a declaration
    const std::size_t end = block_end(text, code, k);
    if (end == std::string::npos) return {"", std::string(r.name) + ": its braces do not close in " + r.file};
    const std::size_t line = text.rfind('\n', at);
    defs.push_back({line == std::string::npos ? 0 : line + 1, end});
  }
  if (defs.size() != 1)
    return {"", std::string(r.name) + ": " + std::to_string(defs.size()) + " definitions beginning \"" + sig +
                    "\" in " + r.file + ", not one"};
  const auto [b, e] = defs[0];
  if (!*r.label) return {text.substr(b, e - b), ""};
  const std::string label = r.label;
  std::vector<std::size_t> hits;
  for (std::size_t at = text.find(label, b); at != std::string::npos && at < e; at = text.find(label, at + 1))
    if (code[at] && at_word(text, at, label)) hits.push_back(at);
  if (hits.size() != 1)
    return {"", std::string(r.name) + ": the label \"" + label + "\" appears " + std::to_string(hits.size()) +
                    " times in " + sig + "...) of " + r.file + ", not once"};
  int depth = 0;
  std::size_t k = hits[0] + label.size();
  for (; k < e; ++k) {
    if (!code[k]) continue;
    if (text[k] == '{') ++depth;
    else if (text[k] == '}' && depth-- == 0) break;
    else if (depth == 0 && (at_word(text, k, "case ") || at_word(text, k, "default:"))) break;
  }
  return {text.substr(hits[0], k - hits[0]), ""};
}

std::string digest(const std::string& s) {
  blake3_hasher h;
  blake3_hasher_init(&h);
  blake3_hasher_update(&h, s.data(), s.size());
  std::uint8_t out[16];
  blake3_hasher_finalize(&h, out, sizeof out);
  static const char* hex = "0123456789abcdef";
  std::string d;
  for (std::uint8_t b : out) d += hex[b >> 4], d += hex[b & 15];
  return d;
}

std::optional<std::string> slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  if (!in) return std::nullopt;
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

struct Held {
  std::string digest;
  int line = 0;
};
/// tests/data/mirrors.txt: "<region name>\t<digest>" per line.
std::map<std::string, Held> read_table(const fs::path& path) {
  std::map<std::string, Held> out;
  std::ifstream in(path);
  int n = 0;
  for (std::string line; std::getline(in, line);) {
    ++n;
    if (line.empty() || line[0] == '#') continue;
    const std::size_t tab = line.rfind('\t');
    if (tab != std::string::npos) out[line.substr(0, tab)] = {line.substr(tab + 1), n};
  }
  return out;
}

/// The failures over `regions` read from `read(file)`, against `held`.
template <class Read>
std::vector<std::string> check(const std::map<std::string, Held>& held, Read&& read) {
  std::vector<std::string> out;
  for (const Region& r : kRegions) {
    const std::optional<std::string> text = read(r.file);
    if (!text) {
      out.push_back(std::string(r.name) + ": " + r.file + " cannot be read");
      continue;
    }
    const Found f = extract(*text, r);
    if (!f.error.empty()) {
      out.push_back("the region " + f.error + ". It is mirrored by " + r.mirror->name + " (" + r.mirror->where +
                    "): find where it went, read it against the mirror, and name it again in "
                    "cpp/scene/tests/mirrors_test.cpp (kRegions)");
      continue;
    }
    const std::string now = digest(f.text);
    const auto it = held.find(r.name);
    const std::string table = "cpp/scene/tests/data/mirrors.txt";
    if (it == held.end()) {
      out.push_back(std::string(r.name) + " (" + r.file + "): no recorded digest in " + table + "; found " + now);
    } else if (it->second.digest != now) {
      out.push_back(std::string(r.file) + ", region " + r.name + ": recorded " + it->second.digest + ", found " + now +
                    ". It is mirrored by " + r.mirror->name + " in " + r.mirror->where + ": check that " +
                    r.mirror->check + ". Once N1's side has read the change (a read C12's writer organises), edit "
                    "the digest at " + table + ":" + std::to_string(it->second.line) + " (the plan's D2)");
    }
  }
  return out;
}

std::string joined(const std::vector<std::string>& v) {
  std::string s;
  for (const std::string& x : v) s += x + "\n";
  return s;
}

const fs::path kRoot = PLD_SOURCE_ROOT;

TEST(Mirrors, EveryMirroredRegionHoldsItsRecordedDigest) {
  const auto held = read_table(PLD_SCENE_MIRRORS);
  ASSERT_EQ(held.size(), std::size(kRegions));
  const auto d = check(held, [](const std::string& f) { return slurp(kRoot / f); });
  EXPECT_TRUE(d.empty()) << joined(d);
}

// The tripwire's own test, on a source written here: an edit outside a region passes, one inside
// fails with its message, and a region the extractor cannot find fails by name.
const char* kSource = R"src(// a file
int other(int a) { return a; }
void Impl::run_step(const Scene& s, int i) const {
  switch (kind(i)) {
    case Kind::Property: {
      if (x) { y(); }
      break;
    }
    case Kind::Geometry:
      run_geometry(s, i, "}{", '}');  // a brace in a string, a char and a comment }
      break;
    default:
      break;
  }
}
void Impl::run_geometry(const Scene& s, int i);
void Impl::run_geometry(const Scene& s,
                        int i) {
  /* { */ if (i) { s.go(1'000); }
}
)src";
constexpr Region kGeometry{"geometry", "x.cpp", "void Impl::run_geometry(", "", &kMemo};
constexpr Region kCase{"case", "x.cpp", "void Impl::run_step(", "case Kind::Geometry:", &kMemo};

TEST(Mirrors, ARegionIsItsFunctionOrItsCase) {
  const Found g = extract(kSource, kGeometry);
  ASSERT_TRUE(g.error.empty()) << g.error;
  EXPECT_EQ(g.text, "void Impl::run_geometry(const Scene& s,\n                        int i) {\n  /* { */ if (i) { "
                    "s.go(1'000); }\n}");
  const Found c = extract(kSource, kCase);
  ASSERT_TRUE(c.error.empty()) << c.error;
  EXPECT_EQ(c.text, "case Kind::Geometry:\n      run_geometry(s, i, \"}{\", '}');  // a brace in a string, a char and "
                    "a comment }\n      break;\n    ");
}

TEST(Mirrors, AnEditOutsideARegionPassesAndOneInsideFails) {
  const std::string base = kSource;
  const auto edited = [&](const std::string& from, const std::string& to) {
    std::string s = base;
    const std::size_t at = s.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    return s.replace(at, from.size(), to);
  };
  for (const Region* r : {&kGeometry, &kCase}) {
    const std::string held = digest(extract(base, *r).text);
    // Outside: another function, another case of the switch, the declaration.
    for (const std::string& s : {edited("return a;", "return a + 1;"), edited("{ y(); }", "{ y(); z(); }"),
                                 edited("int i);", "int j);")})
      EXPECT_EQ(digest(extract(s, *r).text), held) << r->name;
  }
  const std::string inside_g = edited("s.go(1'000)", "s.go(2'000)");
  EXPECT_NE(digest(extract(inside_g, kGeometry).text), digest(extract(base, kGeometry).text));
  const std::string inside_c = edited("run_geometry(s, i,", "run_geometry(s, i + 1,");
  EXPECT_NE(digest(extract(inside_c, kCase).text), digest(extract(base, kCase).text));
}

TEST(Mirrors, ADifferenceAndAMissingRegionFailByName) {
  // The real table against the real sources with one region changed: its message names it all.
  auto held = read_table(PLD_SCENE_MIRRORS);
  ASSERT_TRUE(held.contains("run_geometry"));
  held["run_geometry"].digest = "0";
  auto d = check(held, [](const std::string& f) { return slurp(kRoot / f); });
  ASSERT_EQ(d.size(), 1u) << joined(d);
  for (const char* part : {"cpp/eval/src/scene.cpp", "region run_geometry", "recorded 0, found ",
                           "the generator memo's key and value", "cpp/scene/src/memo.h",
                           "cpp/scene/tests/data/mirrors.txt:", "D2"})
    EXPECT_NE(d[0].find(part), std::string::npos) << part << "\n" << d[0];
  // A source whose function was renamed: the region is not found, by name.
  d = check(read_table(PLD_SCENE_MIRRORS), [](const std::string& f) -> std::optional<std::string> {
    auto s = slurp(kRoot / f);
    if (s && f == "cpp/eval/src/reads.cpp") {
      for (std::size_t at = s->find("bool progress_clip_varies("); at != std::string::npos;
           at = s->find("bool progress_clip_varies(", at + 1))
        s->replace(at, 26, "bool progress_clip_changes(");
    }
    return s;
  });
  ASSERT_EQ(d.size(), 1u) << joined(d);
  EXPECT_NE(d[0].find("the region progress_clip_varies: 0 definitions"), std::string::npos) << d[0];
  EXPECT_NE(d[0].find("cpp/eval/src/reads.cpp"), std::string::npos) << d[0];
}

TEST(Mirrors, DISABLED_PrintDigests) {
  std::cout << "# D2's tripwire (mirrors_test.cpp): per mirrored region of cpp/eval/, its recorded digest. Edited only\n"
               "# after N1's side has read the change to the region (the plan's D2).\n";
  for (const Region& r : kRegions) {
    const auto text = slurp(kRoot / r.file);
    const Found f = text ? extract(*text, r) : Found{"", "unreadable"};
    std::cout << r.name << "\t" << (f.error.empty() ? digest(f.text) : "NOT FOUND: " + f.error) << "\n";
  }
}

}  // namespace
