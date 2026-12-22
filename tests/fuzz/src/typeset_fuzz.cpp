// One typeset request through the C interface. The input's first byte is the kind, the rest its
// text: 0 a LaTeX math body, 1 text, 2 a Tex paragraph, 3 text wrapped at 5 em, and for 4 a layout
// tree, one node a line: "<parent index> <CSS declarations>", with "|<math>" after them for a leaf.
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "palladion_typeset.h"

namespace {

PldTsStr str(std::string_view s) { return {s.data(), s.size()}; }

void set(const PldTsRequest& r) {
  PldTsResults* out = nullptr;
  // Bad input is the request's error; the whole call fails only by a panic outside the requests, or a
  // library other than the header's, with which nothing here would be tested.
  if (const std::int32_t status = pld_typeset_batch(&r, 1, &out); status != PLD_TS_OK || !out || out->result_count != 1) {
    std::fprintf(stderr, "defect: the call returned %d\n", status);
    std::abort();
  }
  // A caught panic is a bug in the library, and it is what the author would be told.
  if (out->results[0].status == PLD_TS_ERR_INTERNAL) {
    const PldTsStr m = out->results[0].message;
    std::fprintf(stderr, "defect: PLD_TS_ERR_INTERNAL: %.*s\n", int(m.len), m.ptr);
    std::abort();
  }
  pld_typeset_free(out);
}

void layout(std::string_view s) {
  std::deque<PldTsRequest> leaves;
  std::vector<PldTsLayoutNode> nodes;
  while (!s.empty() && nodes.size() < 256) {
    const std::string_view line = s.substr(0, s.find('\n'));
    s.remove_prefix(std::min(s.size(), line.size() + 1));
    const std::size_t space = line.find(' ');
    const std::string_view rest = space == line.npos ? std::string_view{} : line.substr(space + 1);
    PldTsLayoutNode n{};
    n.parent = nodes.empty() ? PLD_TS_NONE : std::uint32_t(std::strtoul(std::string(line.substr(0, space)).c_str(), nullptr, 10));
    n.style = str(rest.substr(0, rest.find('|')));
    if (const std::size_t bar = rest.find('|'); bar != rest.npos) {
      PldTsRequest leaf{};
      leaf.kind = PLD_TS_MATH, leaf.source = str(rest.substr(bar + 1));
      n.leaf = &leaves.emplace_back(leaf);
    }
    nodes.push_back(n);
  }
  PldTsRequest r{};
  r.kind = PLD_TS_LAYOUT, r.nodes = nodes.data(), r.node_count = nodes.size();
  set(r);
}

constexpr std::string_view kTokens[] = {
    "{", "}", "^", "_", "^{", "_{", "\\\\", "$", "&", "'", "%", "~", "#1", "\\", " ", "\n\n", "x", "12", "\\frac", "\\sqrt[",
    "\\left(", "\\right)", "\\left.", "\\middle|", "\\begin{matrix}", "\\end{matrix}", "\\begin{aligned}", "\\end{aligned}",
    "\\begin{cases}", "\\end{cases}", "\\begin{array}{c|c}", "\\end{array}", "\\text{", "\\mathbf{", "\\mathbb{", "\\mathscr{",
    "\\overbrace{", "\\underbrace{", "\\overset{", "\\substack{", "\\not", "\\limits", "\\nolimits", "\\sum", "\\int", "\\lim",
    "\\newcommand{\\a}{", "\\newcommand{\\b}[1]{", "\\a", "\\b", "\\def\\a{", "\\operatorname{", "\\color{red}", "\\textcolor{red}{",
    "\\hspace{1em}", "\\quad", "\\,", "\\!", "\\big(", "\\Bigg/", "\\boxed{", "\\cancel{", "\\xrightarrow{", "\\pmod{", "\\tag{",
    "\\item", "\\begin{itemize}", "\\end{itemize}", "\\hline", "\\displaystyle", "\\scriptstyle", "\\rule{1em}{1em}", "\\'e",
    "\xE2\x88\x9E", "\xCC\x81", "\xE2\x80\x8F", "\xEA\xB0\x80", "\xF0\x9F\x98\x80", "\xE2\x80\x8B",
    // layout
    "0 ", "1 ", "display: grid; ", "display: flex; ", "grid-template-columns: 1fr auto; ", "gap: 1em; ", "width: 0; ",
    "width: 100%; ", "flex-wrap: wrap; ", "grid-column: 1 / 9999; ", "aspect-ratio: 0; ", "flex-grow: 1e38; ",
    "align-items: baseline; ", "position: absolute; ", "margin: -1e9em; ", "min-width: 1e30em; ", "|"};

}  // namespace

extern "C" std::size_t LLVMFuzzerMutate(std::uint8_t* data, std::size_t size, std::size_t max_size);

// Half the edits insert, repeat or remove whole tokens, which bytes alone rarely spell.
extern "C" std::size_t LLVMFuzzerCustomMutator(std::uint8_t* data, std::size_t size, std::size_t max_size,
                                               unsigned int seed) {
  std::minstd_rand r(seed);
  if (r() % 4 == 0 || size < 2) return LLVMFuzzerMutate(data, size, max_size);
  std::string s(reinterpret_cast<const char*>(data), size);
  for (std::uint32_t k = 1 + r() % 4; k; --k) {
    const std::size_t at = 1 + r() % s.size();
    const std::string_view t = kTokens[r() % std::size(kTokens)];
    switch (r() % 6) {
      case 0: s.erase(at, 1 + r() % 16); break;
      case 1: {  // a piece again, some times over: depth and length
        const std::string piece = s.substr(at, 1 + r() % 24);
        for (std::uint32_t n = 1u << (r() % 9); n && s.size() + piece.size() <= max_size; --n) s.insert(std::min(at, s.size()), piece);
        break;
      }
      case 2: s.replace(at, t.size(), t); break;
      default: s.insert(at, t); break;
    }
    if (s.size() < 2) s.resize(2, 'x');
  }
  size = std::min(s.size(), max_size);
  std::memcpy(data, s.data(), size);
  return size;
}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  if (size < 1) return 0;
  const std::string_view s(reinterpret_cast<const char*>(data) + 1, size - 1);
  PldTsRequest r{};
  r.source = str(s);
  switch (data[0] % 5) {
    case 0: r.kind = PLD_TS_MATH; break;
    case 1: r.kind = PLD_TS_TEXT; break;
    case 2: r.kind = PLD_TS_TEX, r.environment = str("center"); break;
    case 3: r.kind = PLD_TS_TEXT, r.wrap_width = 5; break;
    default: layout(s); return 0;
  }
  set(r);
  return 0;
}
