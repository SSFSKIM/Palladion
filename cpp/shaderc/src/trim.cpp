#include "trim.h"

#include <array>
#include <cctype>
#include <map>
#include <set>
#include <vector>

namespace palladion::shaderc {
namespace {

constexpr std::size_t kWorthIt = 1500;  // letters of code

struct Word {
  std::string_view text;  // a name or a number, or one other letter
  std::size_t at;
  bool name;
};
std::vector<Word> words_in(std::string_view code) {
  std::vector<Word> all;
  for (std::size_t i = 0; i < code.size();) {
    const auto letter = [&](std::size_t k) { return k < code.size() && (std::isalnum(static_cast<unsigned char>(code[k])) || code[k] == '_'); };
    if (std::isspace(static_cast<unsigned char>(code[i]))) {
      ++i;
      continue;
    }
    std::size_t end = i + 1;
    if (letter(i))
      while (letter(end)) ++end;
    all.push_back({code.substr(i, end - i), i, letter(i) && !std::isdigit(static_cast<unsigned char>(code[i]))});
    i = end;
  }
  return all;
}

struct Statement {
  std::size_t from, to;   // words
  std::string_view name;  // of a struct or a function that can go; else none
};
/// One after another, those of the file's own level.
std::vector<Statement> statements(const std::vector<Word>& w) {
  std::vector<Statement> all;
  for (std::size_t from = 0; from < w.size();) {
    int deep = 0;
    bool given = false, body = false;  // a `=` of its own; braces
    std::size_t to = from, call = 0;   // call: its first `(`
    for (; to < w.size(); ++to) {
      const char c = w[to].name ? 0 : w[to].text[0];
      if (!deep && c == '=') given = true;
      if (!deep && c == '(' && !call && !body) call = to;
      if (c == '{' || c == '(' || c == '[') body |= !deep && c == '{', ++deep;
      if ((c == '}' || c == ')' || c == ']') && !--deep && c == '}' && !given) break;
      if (!deep && c == ';') break;
    }
    if (to < w.size() && w[to].text == "}" && to + 1 < w.size() && w[to + 1].text == ";") ++to;
    to = to < w.size() ? to + 1 : to;
    Statement s{from, to, {}};
    std::size_t k = from;
    for (bool more = true; more && k < to;) {  // past its marks
      more = false;
      if (w[k].text == "[") {
        while (k < to && w[k].text != "]") ++k;
        ++k, more = true;
      } else {
        for (const char* m : {"public", "internal", "static", "inline"})
          if (k < to && w[k].text == m) ++k, more = true;
      }
    }
    if (body && !given && k + 1 < to) {
      static constexpr std::array others = {"import", "extension", "interface", "enum", "class", "namespace", "typealias", "typedef", "module", "implementing", "using", "cbuffer", "tbuffer", "const", "let", "var"};
      bool other = false;
      for (const char* o : others) other |= w[k].text == o;
      if (w[k].text == "struct") {
        if (w[k + 1].name) s.name = w[k + 1].text;
      } else if (!other && call > k) {
        std::size_t n = call - 1;
        if (w[n].text == ">")  // a generic's
          for (int angles = 0; n > k; --n) {
            angles += w[n].text == ">" ? 1 : w[n].text == "<" ? -1 : 0;
            if (!angles) {
              --n;
              break;
            }
          }
        bool own = n > k && w[n].name;
        for (std::size_t i = k; i < call; ++i) own = own && !w[i].text.starts_with("operator") && !w[i].text.starts_with("__");
        if (own) s.name = w[n].text;
      }
    }
    all.push_back(s);
    from = to;
  }
  return all;
}

}  // namespace

std::string trimmed(const std::string& text, const std::string& code, std::string_view type) {
  if (code.size() != text.size() || code.find('#') != code.npos) return {};
  const std::vector<Word> words = words_in(code);
  const std::vector<Statement> all = statements(words);
  std::multimap<std::string_view, std::size_t> named;
  std::vector<bool> stays(all.size());
  std::vector<std::size_t> next;
  for (std::size_t k = 0; k < all.size(); ++k)
    if (all[k].name.empty() || all[k].name == type) stays[k] = true, next.push_back(k);
    else named.emplace(all[k].name, k);
  std::set<std::string_view> seen;
  while (!next.empty()) {
    const Statement s = all[next.back()];
    next.pop_back();
    for (std::size_t i = s.from; i < s.to; ++i) {
      if (!words[i].name || !seen.insert(words[i].text).second) continue;
      for (auto [a, b] = named.equal_range(words[i].text); a != b; ++a)
        if (!stays[a->second]) stays[a->second] = true, next.push_back(a->second);
    }
  }
  std::string out = text;
  std::size_t gone = 0;
  for (std::size_t k = 0; k < all.size(); ++k) {
    if (stays[k]) continue;
    const Word& last = words[all[k].to - 1];
    for (std::size_t i = words[all[k].from].at; i < last.at + last.text.size(); ++i)
      if (out[i] != '\n') gone += !std::isspace(static_cast<unsigned char>(code[i])), out[i] = ' ';
  }
  return gone < kWorthIt ? std::string() : out;
}

}  // namespace palladion::shaderc
