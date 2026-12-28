#include "said.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <regex>
#include <set>
#include <vector>

#include "modules.h"

namespace palladion::shaderc {
namespace {

std::string on_one_line(std::string s) {
  static const std::regex blanks("\\s+");
  s = std::regex_replace(s, blanks, " ");
  while (!s.empty() && s.back() == ' ') s.pop_back();
  return s.starts_with(' ') ? s.substr(1) : s;
}

std::string joined(const std::vector<std::string>& all) {
  std::string s;
  for (const std::string& one : all) s += (s.empty() ? "" : ", ") + one;
  return s;
}

/// Whether an author imports it. The others are the engine's own.
bool published(const EngineModule& m) { return !m.path.starts_with("palladion/graph/"); }

/// The lines of a module, one after another.
class Lines {
 public:
  explicit Lines(std::string_view text) : text_(text) {}
  bool next(std::string& line) {
    if (at_ >= text_.size()) return false;
    const std::size_t end = std::min(text_.find('\n', at_), text_.size());
    line = text_.substr(at_, end - at_), at_ = end + 1;
    return true;
  }

 private:
  std::string_view text_;
  std::size_t at_ = 0;
};

struct Struct {
  std::vector<std::string> has;     // its public fields as declared, and its functions
  std::set<std::string> own;        // the names it keeps for the engine
};

/// What a struct of the engine's modules shows. The modules are written one member a line, four blanks in, with "For the engine" before what is
/// public for the engine's sake alone.
std::optional<Struct> shown_by(const std::string& name) {
  static const std::regex field("^    public ((?:const )?[\\w<>, ]+?) (\\w+(?:, \\w+)*);.*"), property("^    public property (\\w+ \\w+) .*"), function("^    (?:\\[\\w+\\] )?public (?:static )?[\\w<>]+ (\\w+)\\(.*"),
      kept("^    internal [\\w<>]+ (\\w+(?:, \\w+)*);.*"), word("\\w+");
  for (const EngineModule& m : modules()) {
    if (!published(m)) continue;
    const std::string opening = "public struct " + name + " {\n";
    const std::string_view whole = m.text;
    std::size_t from = whole.starts_with(opening) ? 0 : whole.find("\n" + opening);
    if (from == whole.npos) continue;
    from = whole.find('{', from) + 2;
    Lines lines(whole.substr(from, std::min(whole.find("\n}", from), whole.size()) - from));
    Struct s;
    bool engines = false;
    for (std::string line; lines.next(line);) {
      std::smatch found;
      const std::size_t first = line.find_first_not_of(' ');
      if (first == line.npos || line.compare(first, 2, "//") == 0) {
        engines = first != line.npos && (engines || line.find("For the engine", first) != line.npos);
        continue;
      }
      const bool skipped = engines || line.find("// for the engine") != line.npos;
      if (first == 4 && line[4] != '}') engines = false;
      if (std::regex_match(line, found, kept)) {
        const std::string names = found[1];
        for (std::sregex_iterator i(names.begin(), names.end(), word), end; i != end; ++i) s.own.insert(i->str());
      }
      if (skipped) continue;
      std::string one;
      if (std::regex_match(line, found, field)) one = found[1].str() + " " + found[2].str();
      else if (std::regex_match(line, found, property)) one = found[1];
      else if (std::regex_match(line, found, function)) one = found[1].str() + "()";
      if (!one.empty() && std::ranges::find(s.has, one) == s.has.end()) s.has.push_back(one);
    }
    return s;
  }
  return {};
}

/// The functions of the modules that make one, as they are declared.
std::vector<std::string> makers(const std::string& name) {
  std::vector<std::string> all;
  const std::regex maker("^public " + name + " (\\w+\\([^)]*\\)).*");
  for (const EngineModule& m : modules()) {
    if (!published(m)) continue;
    Lines lines(m.text);
    bool engines = false;
    for (std::string line; lines.next(line);) {
      if (line.starts_with("//")) {
        engines |= line.find("For the engine") != line.npos;
        continue;
      }
      if (std::smatch found; !engines && std::regex_match(line, found, maker)) all.push_back(found[1]);
      engines = false;
    }
  }
  return all;
}

const char* article(const std::string& name) { return std::string_view("AEIOU").find(name[0]) == std::string_view::npos ? "a " : "an "; }

}  // namespace

std::string spelled(std::string text) {
  static const std::regex vector("\\bvector<(\\w+), ?(\\d)>"), matrix("\\bmatrix<(\\w+), ?(\\d), ?(\\d)>"), one("\\b(float|int|uint|bool|half|double)1\\b"), sampler("\\bDescriptorHandle<SamplerState>"),
      texture("\\bDescriptorHandle<Texture2D<float4>>"), numbers("\\bDescriptorHandle<Texture2D<uint>>");
  text = std::regex_replace(std::regex_replace(std::regex_replace(text, vector, "$1$2"), matrix, "$1$2x$3"), one, "$1");
  return std::regex_replace(std::regex_replace(std::regex_replace(text, sampler, "Sampler"), texture, "Tex2D"), numbers, "Tex2DUint");
}

std::string offered(const std::string& text) {
  static const std::regex wanted("\\bexpected an expression of type '(\\w+)'"), named("\\b[A-Z]\\w+\\b"), hidden("^'(\\w+)' is not accessible");
  std::string says;
  std::string rest = text;
  if (std::smatch found; std::regex_search(text, found, wanted)) {
    if (const auto by = shown_by(found[1]) ? makers(found[1]) : std::vector<std::string>(); !by.empty()) says += "; " + (article(found[1]) + found[1].str()) + " is made by " + joined(by);
    rest = found.suffix();
  }
  std::set<std::string> had;
  const auto tell = [&](const std::string& name) {
    if (!had.insert(name).second) return;
    if (const auto s = shown_by(name); s && !s->has.empty()) says += "; " + (article(name) + name) + " has " + joined(s->has);
  };
  if (std::smatch found; std::regex_search(text, found, hidden)) {
    static const std::regex any("\npublic struct (\\w+) \\{");
    for (const EngineModule& m : modules()) {
      const std::string whole(m.text);
      for (std::sregex_iterator i(whole.begin(), whole.end(), any), end; i != end; ++i)
        if (const auto s = shown_by((*i)[1]); s && s->own.contains(found[1])) tell((*i)[1]);
    }
    return says;
  }
  static const std::regex product("^no overload for '\\*' .*float\\dx\\d");
  if (std::regex_search(text, product)) says += "; a product with a matrix is mul(a, b)";
  // The function or the member that was asked for is no type.
  static const std::regex asked("^(no overload for )?'[^']*' ");
  rest = std::regex_replace(rest, asked, "");
  for (std::sregex_iterator i(rest.begin(), rest.end(), named), end; i != end; ++i) tell(i->str());
  return says;
}

std::string declared_at(std::string_view text, std::uint32_t line) {
  std::size_t at = 0;
  for (std::uint32_t k = 1; k < line; ++k) {
    at = text.find('\n', at);
    if (at == text.npos) return {};
    ++at;
  }
  const std::size_t end = text.find_first_of("{;", at);
  if (end == text.npos || end - at > 600) return {};
  static const std::regex marks("^((public|static|\\[\\w+\\]) )+");
  return std::regex_replace(on_one_line(std::string(text.substr(at, end - at))), marks, "");
}

}  // namespace palladion::shaderc
