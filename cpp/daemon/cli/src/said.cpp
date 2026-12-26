#include "said.h"

#include <algorithm>
#include <cctype>
#include <map>

#include "json.h"

namespace palladion::daemon::cli {
namespace {

/// `text` without the numbers of the nodes it names: "node 56", "nodes 3".
std::string without_nodes(const std::string& text) {
  std::string out;
  for (std::size_t i = 0; i < text.size();) {
    std::size_t n = text.compare(i, 5, "node ") == 0 ? 5 : text.compare(i, 6, "nodes ") == 0 ? 6 : 0;
    if (n && i && std::isalnum(static_cast<unsigned char>(text[i - 1]))) n = 0;
    std::size_t end = i + n;
    while (n && end < text.size() && std::isdigit(static_cast<unsigned char>(text[end]))) ++end;
    if (n && end > i + n) {
      out += "node";
      i = end;
    } else {
      out += text[i++];
    }
  }
  return out;
}

struct Cause {
  std::string line, at;           // the first one's, and its place
  std::size_t others = 0;
  std::vector<std::string> more;  // the other places, each once
};

}  // namespace

std::vector<std::string> lines_of(const std::vector<std::string>& diagnostics) {
  std::vector<Cause> causes;
  std::map<std::string, std::size_t> known;
  for (const std::string& d : diagnostics) {
    std::string error;
    const auto v = json::parse(d, error);
    if (!v) {
      causes.push_back({d, {}, 0, {}});
      continue;
    }
    const auto str = [&](const char* k) { const auto* x = v->get(k); return x ? x->text : std::string(); };
    const std::string at = str("file").empty() ? "" : str("file") + ":" + (str("line").empty() ? "0" : str("line"));
    const std::string what = str("severity") + " " + str("code") + ": ", fix = str("fix").empty() ? "" : " (" + str("fix") + ")";
    const auto [found, first] = known.try_emplace(what + without_nodes(str("message")) + fix, causes.size());
    if (first) {
      causes.push_back({(at.empty() ? "" : at + ": ") + what + str("message") + fix, at, 0, {}});
      continue;
    }
    Cause& c = causes[found->second];
    ++c.others;
    if (at != c.at && !at.empty() && std::find(c.more.begin(), c.more.end(), at) == c.more.end()) c.more.push_back(at);
  }
  std::vector<std::string> out;
  for (const Cause& c : causes) {
    std::string line = c.line;
    if (c.others) {
      line += " [" + std::to_string(c.others) + (c.others == 1 ? " other" : " others") + " like it";
      constexpr std::size_t kNamed = 4;
      for (std::size_t k = 0; k < std::min(c.more.size(), kNamed); ++k) line += (k ? ", " : ", at ") + c.more[k];
      if (c.more.size() > kNamed) line += " and " + std::to_string(c.more.size() - kNamed) + " more lines";
      if (c.more.empty() && !c.at.empty()) line += " from the same line";
      line += "]";
    }
    out.push_back(std::move(line));
  }
  return out;
}

}  // namespace palladion::daemon::cli
