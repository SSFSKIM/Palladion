#include "claims.h"

#include <algorithm>
#include <map>
#include <set>

#include "sweep.h"

namespace palladion::daemon::lint {

namespace {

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

}  // namespace

std::vector<char> drawn_nodes(const Elements& e, const eval::EvaluatedScene& s, Ink& ink) {
  using P = S::PropertyId;
  std::vector<char> drawn(e.nodes.size());
  for (std::uint32_t i = e.nodes.size(); i-- > 0;) {  // parents come first
    const eval::EvaluatedNode& n = s.nodes[i];
    if (!drawn[i] && !e.unpainted[i] && n.visible && eval::opacity_shows(n.opacity)) {
      if (e.nodes[i]->kind_type() == S::NodeKind::Surface)
        drawn[i] = 1;
      else if (flat(n) && !ink.box(s, i).empty())
        drawn[i] = n[P::TrimStart][0] < n[P::TrimEnd][0] &&  // begun to be drawn
                   (eval::fill_shows(n[P::FillOpacity][0]) || eval::stroke_shows(eval::stroke_width(n), n[P::StrokeOpacity][0])) &&
                   !ink.off_frame(s, i);
    }
    if (drawn[i] && e.nodes[i]->parent() >= 0) drawn[std::size_t(e.nodes[i]->parent())] = 1;
  }
  return drawn;
}

std::string claims_listed(const Elements& e, const S::Composition& c, const std::vector<std::vector<char>>& drawn) {
  if (!c.claims() || !c.claims()->size()) return "";
  const auto& claims = *c.claims();

  // Things a helper made alike on one line of the script are one subject. A picture is said of what wears it, and rows of
  // what is copied by them.
  struct Subject {
    std::string name;
    std::vector<char> cells;  // in which it is drawn
    bool tells = false;       // whether that is known
    std::vector<std::uint32_t> claims;
    bool opens = false;
  };
  std::vector<Subject> subjects;
  std::map<std::string, std::size_t> by_name;
  std::vector<std::map<std::size_t, std::vector<std::string>>> parts(claims.size());  // of a claim, by subject: the columns it is of
  for (std::uint32_t k = 0; k < claims.size(); ++k) {
    std::set<std::size_t> of;
    auto put = [&](const std::string& name) -> std::size_t {
      const auto [found, fresh] = by_name.try_emplace(name, subjects.size());
      if (fresh) subjects.push_back({name, std::vector<char>(drawn.size()), false, {}, false});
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
        if (const auto* table = e.nodes[node]->kind_as_Table()) {
          name = "Rows";
          for (std::uint32_t i = 0; i < e.nodes.size(); ++i)
            if (const auto* copies = e.nodes[i]->kind_as_Copies(); copies && copies->table() == node) shows.push_back(i);
          if (table->columns() && a->column() < table->columns()->size()) what = line(table->columns()->Get(a->column())->name());
        } else {
          if (e.nodes[node]->kind_type() == S::NodeKind::ImagePaint && e.nodes[node]->parent() >= 0) {
            node = std::uint32_t(e.nodes[node]->parent());
            what = "its picture";
          }
          name = e.name(node);
          shows.push_back(node);
        }
        const std::string where = e.where(node), title = name + (where.empty() ? "" : ", " + where);
        const std::size_t at = put(title);
        if (!what.empty())
          if (auto& of_it = parts[k][at]; std::find(of_it.begin(), of_it.end(), what) == of_it.end()) of_it.push_back(what);
        for (const std::uint32_t i : shows) {
          subjects[at].tells = true;
          for (std::size_t d = 0; d < drawn.size(); ++d) subjects[at].cells[d] |= drawn[d][i];
        }
      }
    if (of.empty()) put("Of nothing named on screen");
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

  std::size_t opens = 0;
  for (const S::Claim* x : claims) opens += open(*x);
  std::string md = "\n## Claims\n\nWhat the film presents as true, by what shows it. " + std::to_string(claims.size()) +
                   (claims.size() == 1 ? " claim" : " claims") + (opens ? ", " + std::to_string(opens) + " open" : ", none open") +
                   ": an open one is said to be measured or computed, with no source and no model. Whether a claim is true is for "
                   "whoever reviews the film to judge.\n";
  std::stable_partition(together.begin(), together.end(), [&](const auto& all) { return subjects[all[0]].opens; });
  std::vector<std::size_t> number(claims.size());
  std::size_t next = 0;
  for (const std::vector<std::size_t>& all : together) {
    const std::size_t s = all[0];
    Subject& x = subjects[s];
    md += "\n### " + x.name;
    constexpr std::size_t kNamed = 3;
    for (std::size_t n = 1; n < all.size(); ++n) {
      const Subject& more = subjects[all[n]];
      if (n < kNamed) md += " · " + more.name;
      x.tells |= more.tells;
      for (std::size_t d = 0; d < drawn.size(); ++d) x.cells[d] |= more.cells[d];
    }
    md += (all.size() > kNamed ? " and " + std::to_string(all.size() - kNamed) + " more" : "") + "\n\n";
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
  return md;
}

}  // namespace palladion::daemon::lint
