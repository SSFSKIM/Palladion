#include "claims.h"

#include <algorithm>
#include <map>
#include <set>

#include "sweep.h"

namespace palladion::daemon::lint {

namespace {

constexpr const char* kNothing = "Of nothing named on screen";

std::string line(const flatbuffers::String* text) {
  std::string out = text ? text->str() : "";
  std::replace_if(out.begin(), out.end(), [](char c) { return c == '\n' || c == '\r'; }, ' ');
  return out;
}

std::string_view known(S::Grounds g) {
  switch (g) {
    case S::Grounds::Measured: return "Measured";
    case S::Grounds::Computed: return "Computed";
    case S::Grounds::Between: return "Interpolated between measured ends";
    case S::Grounds::Staged: return "Staged";
    case S::Grounds::NotEstablished: return "Not established";
    case S::Grounds::LeftOut: return "Left out";
    default: return "";
  }
}

// It is said to be known by a measurement or a model, and by which is not.
bool open(const S::Claim& c) {
  if (c.sources() && c.sources()->size()) return false;
  if (c.grounds() == S::Grounds::Computed) return line(c.model()).empty();
  return c.grounds() == S::Grounds::Measured || c.grounds() == S::Grounds::Between;
}

std::string source(const S::ClaimSource& s) {
  std::string out = line(s.name());
  for (const auto* more : {s.version(), s.address(), s.licence()})
    if (const std::string t = line(more); !t.empty()) out += (out.empty() ? "" : "; ") + t;
  return out;
}

std::string at(const S::Provenance* p) {
  if (!p || !p->file()) return "";
  const std::string file = p->file()->str();
  return file.substr(file.find_last_of('/') + 1) + ":" + std::to_string(p->line());
}

// "1-3, 7" of the cells that hold.
std::string cells(const std::vector<char>& in) {
  std::string out;
  for (std::size_t k = 0; k < in.size(); ++k) {
    if (!in[k]) continue;
    std::size_t to = k;
    while (to + 1 < in.size() && in[to + 1]) ++to;
    out += (out.empty() ? "" : ", ") + std::to_string(k + 1) + (to > k ? "-" + std::to_string(to + 1) : "");
    k = to;
  }
  return out;
}

bool digit(char c) { return c >= '0' && c <= '9'; }

// A number that says how much: not an exponent, an index or part of a name ("x^2", "H2O", "T96").
bool has_figure(std::string_view text) {
  for (std::size_t k = 0; k < text.size(); ++k) {
    if (!digit(text[k])) continue;
    std::size_t at = k;
    if (at > 1 && text[at - 1] == '{' && (text[at - 2] == '^' || text[at - 2] == '_')) --at;
    if (at > 0) --at;
    while (at > 0 && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80) --at;  // where the character before it begins
    if (k == 0 || (text[at] != '^' && text[at] != '_' && !letter(text, at))) return true;
    while (k + 1 < text.size() && (digit(text[k + 1]) || text[k + 1] == '.')) ++k;
  }
  return false;
}

// The same of a spoken sentence, whose numbers are often written out.
bool says_figure(std::string_view text) {
  if (has_figure(text)) return true;
  static const std::set<std::string_view> words = {
      "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen", "twenty",
      "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety", "hundred", "hundreds", "thousand", "thousands",
      "million", "millions", "billion", "billions", "trillion", "trillions", "percent", "half", "halves", "thirds", "quarters",
      "dozen", "dozens", "twice", "double", "doubles", "doubled", "triple", "triples", "tripled"};
  std::string before, word;
  for (std::size_t k = 0; k <= text.size(); ++k) {
    if (k < text.size() && static_cast<unsigned char>(text[k]) < 0x80 && letter(text, k)) {
      word += static_cast<char>(text[k] | 0x20);
      continue;
    }
    if (words.contains(word) || ((word == "third" || word == "quarter") && (before == "a" || before == "one"))) return true;
    if (!word.empty()) before = std::move(word);
    word.clear();
  }
  return false;
}

// The narration's sentences with a figure in them, each with its time.
std::vector<std::string> spoken_figures(const Speech& speech) {
  std::vector<std::string> out;
  for (const Speech::Clip& c : speech.clips)
    for (std::size_t from = 0, k = 0; k < c.text.size(); ++k) {
      const bool ends = k + 1 == c.text.size() ||
                        ((c.text[k] == '.' || c.text[k] == '!' || c.text[k] == '?') && (c.text[k + 1] == ' ' || c.text[k + 1] == '\n'));
      if (!ends) continue;
      std::string_view said = c.text.substr(from, k + 1 - from);
      const auto word = std::find_if(c.words.begin(), c.words.end(), [&](const Speech::Word& w) { return w.from >= from && w.from <= k; });
      while (!said.empty() && (said.front() == ' ' || said.front() == '\n')) said.remove_prefix(1);
      if (says_figure(said)) {
        std::string text(said);
        std::replace(text.begin(), text.end(), '\n', ' ');
        const bool timed = word != c.words.end();  // else no word says when, and what is known is the clip's start
        out.push_back((timed || from == 0 ? "Said at " : "Said after ") + clock(eval::FrameGrid::seconds(timed ? word->t0 : c.start)) +
                      ": \"" + text + "\"");
      }
      from = k + 1;
    }
  return out;
}

// What is drawn in space: a surface, light or mist in the air, lines or points of light.
bool solid(S::NodeKind k) { return k == S::NodeKind::Surface || k == S::NodeKind::Density || k == S::NodeKind::Lines; }

// Whether the pictures tell if a node shows: a path, a text or what is in space, not a lamp or a tracker.
bool judged(S::NodeKind k) {
  return solid(k) || k == S::NodeKind::Path2D || k == S::NodeKind::Text || k == S::NodeKind::Equation || k == S::NodeKind::Glyph;
}

}  // namespace

std::vector<char> drawn_nodes(const Elements& e, const eval::EvaluatedScene& s, Ink& ink) {
  using P = S::PropertyId;
  std::vector<char> drawn(e.nodes.size());
  auto morph = [&](std::uint32_t i) -> const S::Morph* {
    const auto* path = e.nodes[i]->kind_as_Path2D();
    return path ? path->source_as_Morph() : nullptr;
  };
  for (std::uint32_t i = 0; i < e.nodes.size(); ++i) {
    const eval::EvaluatedNode& n = s.nodes[i];
    const S::NodeKind kind = e.nodes[i]->kind_type();
    if (e.unpainted[i] || !judged(kind) || !n.visible || !eval::opacity_shows(n.opacity)) continue;
    if (!solid(kind)) {
      if (!(n[P::TrimStart][0] < n[P::TrimEnd][0]) ||  // not begun to be drawn
          !(eval::fill_shows(n[P::FillOpacity][0]) || eval::stroke_shows(eval::stroke_width(n), n[P::StrokeOpacity][0])))
        continue;
      if (flat(n) && (ink.box(s, i).empty() || ink.off_frame(s, i))) continue;
      if (!flat(n) && n.geometry.kind == eval::NodeGeometry::Kind::None) continue;
    }
    drawn[i] = 1;
    // What a morph draws is what it becomes and still what it was, which the script goes on naming; but for words that are
    // no longer, or not yet, there to read. Where it began at the end of another, it was what that one was.
    if (const S::Morph* m = morph(i)) {
      if (m->target() < drawn.size() && (n[P::MorphProgress][0] > 0 || e.text[m->target()] < 0)) drawn[m->target()] = 1;
      bool gone = n[P::MorphProgress][0] >= 1;
      std::uint32_t from = m->source();
      for (std::size_t steps = 0; steps < drawn.size() && from < drawn.size(); ++steps) {
        const S::Morph* earlier = morph(from);
        if (!earlier) {
          if (!gone || e.text[from] < 0) drawn[from] = 1;
          break;
        }
        gone = true, from = earlier->source();
      }
    }
  }
  for (std::uint32_t i = e.nodes.size(); i-- > 0;)  // parents come first
    if (drawn[i] && e.nodes[i]->parent() >= 0) drawn[std::size_t(e.nodes[i]->parent())] = 1;
  return drawn;
}

namespace {

// The texts and axes with a figure, the pictures and the rows, that no claim is about: of those that show, by name.
std::vector<std::string> shown_without(const Elements& e, const S::Composition& c, const std::vector<std::vector<char>>& drawn) {
  const std::uint32_t n = e.nodes.size();
  std::vector<char> said(n);  // a claim is about it, about what holds it or about something it holds
  for (const S::Claim* x : *c.claims())
    if (x->about())
      for (const S::ClaimSubject* a : *x->about())
        if (a->node() < n) said[a->node()] = 1;
  std::vector<char> below = said;
  for (std::uint32_t i = n; i-- > 0;)
    if (below[i] && e.nodes[i]->parent() >= 0) below[std::size_t(e.nodes[i]->parent())] = 1;
  for (std::uint32_t i = 0; i < n; ++i)  // parents come first
    if (e.nodes[i]->parent() >= 0) said[i] |= said[std::size_t(e.nodes[i]->parent())];
  std::vector<std::string> out;
  std::map<std::string, std::size_t> at;
  std::vector<std::vector<char>> in;
  auto put = [&](const std::string& what, std::uint32_t named, std::uint32_t shows) {
    if (said[named] || below[named]) return;
    std::vector<char> cells(drawn.size());
    for (std::size_t d = 0; d < drawn.size(); ++d) cells[d] = drawn[d][shows];
    if (std::find(cells.begin(), cells.end(), 1) == cells.end()) return;
    const std::string where = e.where(named);
    const auto [found, fresh] = at.try_emplace(what + (where.empty() ? "" : ", " + where), out.size());
    if (fresh) out.push_back(found->first), in.push_back(std::move(cells));
    else for (std::size_t d = 0; d < drawn.size(); ++d) in[found->second][d] |= cells[d];
  };
  for (std::uint32_t i = 0; i < n; ++i) {
    const S::NodeKind kind = e.nodes[i]->kind_type();
    if (e.text[i] == std::int32_t(i)) {
      const bool number = one_of(e.type_of(std::int32_t(i)), {"DecimalNumber", "Integer", "Variable"}) || e.live(i);
      if (!number && !has_figure(e.words(i))) continue;
      if (e.axes[i] >= 0 && !e.names_axis(i)) {
        const auto axes = std::uint32_t(e.axes[i]);
        if (!said[i] && !below[i]) put("The scale of " + e.name(axes), axes, i);
      } else {
        put(number ? std::string(e.type_of(std::int32_t(i))) : e.name(i), i, i);
      }
    } else if (kind == S::NodeKind::ImagePaint && e.nodes[i]->parent() >= 0) {
      const auto wearer = std::uint32_t(e.nodes[i]->parent());
      if (const S::NodeKind by = e.nodes[wearer]->kind_type(); by == S::NodeKind::Path2D || by == S::NodeKind::Surface)
        put("The picture of " + e.name(wearer), wearer, wearer);
    } else if (const auto* copies = e.nodes[i]->kind_as_Copies(); copies && copies->table() < n) {
      if (!said[i] && !below[i]) put("The rows of " + e.name(i), copies->table(), i);
    }
  }
  for (std::size_t k = 0; k < out.size(); ++k) out[k] += ". Cells: " + cells(in[k]);
  for (std::uint32_t i = 0; i < n; ++i)
    if (e.nodes[i]->kind_type() == S::NodeKind::SampledField && !said[i] && !below[i]) out.push_back("Numbers on a grid, " + e.where(i));
  return out;
}

}  // namespace

std::string claims_listed(const Elements& e, const S::Composition& c, const std::vector<std::vector<char>>& drawn,
                          const Speech& speech) {
  if (!c.claims() || !c.claims()->size()) return "";
  const auto& claims = *c.claims();

  // A picture is said of what wears it, and rows of what is copied by them.
  struct Subject {
    std::string called, name;  // by the script, and what and where it is
    std::vector<char> cells;  // in which it is drawn
    bool tells = false;       // whether that is known
    std::vector<std::uint32_t> claims;
    bool opens = false;
    std::size_t first() const { return std::size_t(std::find(cells.begin(), cells.end(), 1) - cells.begin()); }
  };
  // A name that a claim gives to one thing alone comes before that of a group it is in.
  std::map<std::uint32_t, std::string> called;
  for (const bool alone : {true, false})
    for (const S::Claim* x : claims) {
      if (!x->about()) continue;
      std::map<std::string, int> given;
      for (const S::ClaimSubject* a : *x->about()) ++given[line(a->name())];
      for (const S::ClaimSubject* a : *x->about())
        if (const std::string name = line(a->name()); !name.empty() && (given[name] == 1) == alone) called.try_emplace(a->node(), name);
    }
  std::vector<char> tells(e.nodes.size());  // whether the cells say if it shows
  for (std::uint32_t i = e.nodes.size(); i-- > 0;) {
    tells[i] |= judged(e.nodes[i]->kind_type());
    if (tells[i] && e.nodes[i]->parent() >= 0) tells[std::size_t(e.nodes[i]->parent())] = 1;
  }
  std::vector<Subject> subjects;
  std::map<std::uint32_t, std::size_t> by_node;
  std::vector<std::map<std::size_t, std::vector<std::string>>> parts(claims.size());  // of a claim, by subject: the columns it is of
  for (std::uint32_t k = 0; k < claims.size(); ++k) {
    std::set<std::size_t> of;
    auto put = [&](std::uint32_t node, const std::string& script, const std::string& name) -> std::size_t {
      const auto [found, fresh] = by_node.try_emplace(node, subjects.size());
      if (fresh) subjects.push_back({script, name, std::vector<char>(drawn.size()), false, {}, false});
      if (of.insert(found->second).second) subjects[found->second].claims.push_back(k);
      subjects[found->second].opens |= open(*claims.Get(k));
      return found->second;
    };
    if (const auto* about = claims.Get(k)->about())
      for (const S::ClaimSubject* a : *about) {
        std::uint32_t node = a->node();
        if (node >= e.nodes.size()) continue;
        std::string name, what;
        std::vector<std::uint32_t> shows;
        const auto* table = e.nodes[node]->kind_as_Table();
        const auto* field = e.nodes[node]->kind_as_SampledField();
        if (table || field) {
          name = table ? "Rows" : "Numbers on a grid";
          for (std::uint32_t i = 0; i < e.nodes.size(); ++i)
            if (const auto* copies = e.nodes[i]->kind_as_Copies(); copies && copies->table() == node) shows.push_back(i);
          if (const auto* columns = table ? table->columns() : field->columns(); columns && a->column() < columns->size())
            what = line(columns->Get(a->column())->name());
        } else {
          if (e.nodes[node]->kind_type() == S::NodeKind::ImagePaint && e.nodes[node]->parent() >= 0) {
            node = std::uint32_t(e.nodes[node]->parent());
            what = "its picture";
          }
          name = e.name(node);
          shows.push_back(node);
        }
        const std::string where = e.where(node);
        const auto by = called.find(a->node());
        const auto of_it = by == called.end() ? called.find(node) : by;  // a picture goes by the name of what wears it
        const std::size_t at = put(node, of_it == called.end() ? "" : of_it->second, name + (where.empty() ? "" : ", " + where));
        if (!what.empty())
          if (auto& columns = parts[k][at]; std::find(columns.begin(), columns.end(), what) == columns.end()) columns.push_back(what);
        for (const std::uint32_t i : shows) {
          if (!tells[i]) continue;
          subjects[at].tells = true;
          for (std::size_t d = 0; d < drawn.size(); ++d) subjects[at].cells[d] |= drawn[d][i];
        }
      }
    if (of.empty()) put(e.nodes.size(), "", kNothing);
  }

  // Things of which the same is said, the members of a group among them, are listed together.
  std::vector<std::vector<std::size_t>> together;
  std::map<std::vector<std::pair<std::uint32_t, std::vector<std::string>>>, std::size_t> alike;
  for (std::size_t s = 0; s < subjects.size(); ++s) {
    std::vector<std::pair<std::uint32_t, std::vector<std::string>>> said;
    for (const std::uint32_t k : subjects[s].claims) said.emplace_back(k, parts[k][s]);
    const auto [found, fresh] = alike.try_emplace(std::move(said), together.size());
    if (fresh) together.emplace_back();
    together[found->second].push_back(s);
  }

  std::size_t opens = 0, outside = 0, changed = 0, staged = 0;
  for (const S::Claim* x : claims) {
    opens += open(*x), outside += !line(x->leaves()).empty();
    changed += x->changed() && x->changed()->size(), staged += x->grounds() == S::Grounds::Staged;
  }
  std::string counts;
  for (const auto& [n, what] : {std::pair{opens, " open"}, std::pair{outside, " outside the range of its model"},
                                std::pair{changed, " changed on purpose"}, std::pair{staged, " staged"}})
    if (n) counts += (counts.empty() ? ": " : ", ") + std::to_string(n) + what;
  std::string md = "\n## Claims\n\nWhat the film presents as true, by what shows it. " + std::to_string(claims.size()) +
                   (claims.size() == 1 ? " claim" : " claims") + counts + ".";
  if (opens) md += " An open one is said to be measured or computed, with no source and no model.";
  md += " Whether a claim is true is for whoever reviews the film to judge.\n";
  std::stable_sort(together.begin(), together.end(), [&](const auto& a, const auto& b) {
    auto rank = [&](const auto& all) {
      std::size_t first = drawn.size() + (subjects[all[0]].name == kNothing);
      for (const std::size_t s : all) first = std::min(first, subjects[s].tells ? subjects[s].first() : first);
      return std::pair{!subjects[all[0]].opens, first};
    };
    return rank(a) < rank(b);
  });
  std::vector<std::size_t> number(claims.size());
  std::size_t next = 0;
  for (const std::vector<std::size_t>& all : together) {
    const std::size_t s = all[0];
    Subject& x = subjects[s];
    md += "\n### ";
    std::vector<std::pair<std::string, std::string>> names;  // each once: a helper makes many on one line
    for (const std::size_t one : all) {
      const Subject& more = subjects[one];
      if (std::pair name{more.called, more.name}; std::find(names.begin(), names.end(), name) == names.end()) names.push_back(std::move(name));
      x.tells |= more.tells;
      for (std::size_t d = 0; d < drawn.size(); ++d) x.cells[d] |= more.cells[d];
    }
    const std::size_t named = std::min<std::size_t>(3, names.size());
    for (std::size_t n = 0; n < named; ++n) {
      const auto& [script, name] = names[n];
      const bool goes_on = n > 0 && names[n - 1].first == script;
      md += (n == 0 ? "" : goes_on && !script.empty() ? "; " : " · ") + (goes_on || script.empty() ? "" : "`" + script + "` (") + name;
      if (!script.empty() && (n + 1 == named || names[n + 1].first != script)) md += ")";
    }
    md += (names.size() > named ? " and " + std::to_string(names.size() - named) + " more" : "") + "\n\n";
    if (x.tells && !drawn.empty()) {
      const std::string in = cells(x.cells);
      md += in.empty() ? "No cell shows it.\n\n" : "Cells: " + in + ".\n\n";
    }
    std::stable_partition(x.claims.begin(), x.claims.end(), [&](std::uint32_t k) { return open(*claims.Get(k)); });
    for (const std::uint32_t k : x.claims) {
      const S::Claim& claim = *claims.Get(k);
      std::string of;
      for (const std::string& p : parts[k][s]) of += (of.empty() ? "" : ", ") + p;
      const std::string says = line(claim.says());
      if (number[k]) {
        md += "- See " + std::to_string(number[k]) + (of.empty() ? "" : ", of " + of) + (says.empty() ? "" : ": \"" + says + "\"") + "\n";
        continue;
      }
      number[k] = ++next;
      std::string head = open(claim) ? "**Open.** " : "";
      head += std::string(known(claim.grounds()));
      if (!of.empty()) head += (head.empty() || head.back() == ' ' ? "Of " : ", of ") + of;
      if (!says.empty()) head += (head.empty() ? "\"" : ": \"") + says + "\"";
      const std::string value = line(claim.value()), unit = line(claim.unit());
      if (!value.empty()) head += (head.empty() ? "" : ", ") + value + (unit.empty() ? "" : " " + unit);
      else if (!unit.empty()) head += (head.empty() ? "In " : ", in ") + unit;
      if (head.empty()) head = "Its numbers";
      const std::string where = at(claim.provenance());
      md += std::to_string(next) + ". " + head + (where.empty() ? "" : " (" + where + ")") + "\n";
      auto row = [&](const char* name, const std::string& text) {
        if (!text.empty()) md += "   - " + std::string(name) + ": " + text + "\n";
      };
      if (claim.sources())
        for (const S::ClaimSource* from : *claim.sources()) row("Source", source(*from));
      row("Model", line(claim.model()));
      row("Valid for", line(claim.holds()));
      row("Outside that here", line(claim.leaves()));
      row("Checked", line(claim.checked()));
      if (claim.changed())
        for (const auto* change : *claim.changed()) row("Changed on purpose", line(change));
    }
  }

  std::vector<std::string> without = spoken_figures(speech);
  for (std::string& shown : shown_without(e, c, drawn)) without.push_back(std::move(shown));
  if (!without.empty()) {
    md += "\n### Said and shown without a claim\n\nFigures, pictures and rows that no claim is about, and every sentence of the narration "
          "with a figure (one to nine in words are passed over), as no claim names one. A list to read, not a fault: much of it needs none.\n\n";
    for (const std::string& text : without) md += "- " + text + "\n";
  }
  return md;
}

}  // namespace palladion::daemon::lint
