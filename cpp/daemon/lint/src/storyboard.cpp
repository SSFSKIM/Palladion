#include "palladion/daemon/lint/storyboard.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <tuple>

#include "elements.h"
#include "palladion/daemon/lint/lint.h"
#include "palladion/daemon/lint/moments.h"
#include "sweep.h"

namespace palladion::daemon::lint {

using P = S::PropertyId;

namespace {

std::string clock(double seconds) {
  const auto tenths = static_cast<long long>(seconds * 10 + 1e-6);
  char b[48];
  std::snprintf(b, sizeof b, "%lld:%02lld.%lld", tenths / 600, tenths / 10 % 60, tenths % 10);
  return b;
}
std::string fixed(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%.1f", v);
  return b;
}

// A cell of a Markdown table: one line, no bar that ends it, cut between characters.
std::string cell(std::string_view text, std::size_t most) {
  std::string out;
  for (char c : text) {
    if (out.size() >= most && (static_cast<unsigned char>(c) & 0xC0) != 0x80) return out + "...";
    if (c == '|') out += "\\|";
    else out += c == '\n' || c == '\r' ? ' ' : c;
  }
  return out;
}

std::string source_of(const S::Node& n) {
  if (const auto* t = n.kind_as_Text(); t && t->source()) return t->source()->str();
  if (const auto* e = n.kind_as_Equation(); e && e->source()) return e->source()->str();
  return "";
}

bool shown(const eval::EvaluatedNode& n) {
  return flat(n) && n.visible && eval::opacity_shows(n.opacity) && n.opacity >= 0.5 &&
         (eval::fill_shows(n[P::FillOpacity][0]) || eval::stroke_shows(eval::stroke_width(n), n[P::StrokeOpacity][0]));
}

// The texts on screen, as displayed, top to bottom.
std::vector<std::string> texts_on_screen(const Elements& e, const eval::EvaluatedScene& s) {
  struct Run {
    double y, x;
    std::string words;
  };
  std::vector<Run> runs;
  auto add = [&](std::uint32_t at, std::string words, const char* mark) {
    const eval::EvaluatedNode& n = s.nodes[at];
    if (words.empty() || n.bounds.empty() || !std::isfinite(n.bounds.max[1])) return;
    runs.push_back({n.bounds.max[1], n.bounds.min[0], std::move(words) + mark});
  };
  std::map<std::uint32_t, std::pair<std::uint32_t, bool>> morphs;  // a text -> one of its morphs, and whether all have ended
  for (std::uint32_t i = 0; i < e.nodes.size(); ++i) {
    const S::Node& n = *e.nodes[i];
    if (e.into_text[i] && shown(s.nodes[i])) {
      const std::uint32_t target = n.kind_as_Path2D()->source_as_Morph()->target();
      const std::int32_t up = e.nodes[target]->kind_type() == S::NodeKind::Glyph ? e.nodes[target]->parent() : std::int32_t(target);
      auto& m = morphs.try_emplace(std::uint32_t(up), i, true).first->second;
      m.second &= s.nodes[i][P::MorphProgress][0] >= 1;
      continue;
    }
    if (n.kind_type() != S::NodeKind::Text && n.kind_type() != S::NodeKind::Equation) continue;
    const std::string source = source_of(n);
    std::vector<std::uint32_t> glyphs;
    for (std::uint32_t c : e.children[i])
      if (e.nodes[c]->kind_type() == S::NodeKind::Glyph) glyphs.push_back(c);
    if (glyphs.empty()) {
      if (shown(s.nodes[i])) add(i, source, "");
      continue;
    }
    // Its letters as nodes: which are on screen, and of a slot with choices, which one.
    std::vector<std::pair<double, std::string>> chosen;
    bool live = false;
    std::size_t on = 0;
    std::uint32_t top = 0;
    for (std::uint32_t g : glyphs) {
      const S::Glyph& glyph = *e.nodes[g]->kind_as_Glyph();
      const eval::EvaluatedNode& x = s.nodes[g];
      const bool choice = glyph.alternates() && glyph.alternates()->size();
      live |= choice;
      if (!shown(x) || x.bounds.empty()) {
        on += choice;  // an empty slot is as shown as it will be
        continue;
      }
      if (!on || x.bounds.max[1] > s.nodes[top].bounds.max[1] || s.nodes[top].bounds.empty()) top = g;
      ++on;
      std::uint32_t from = glyph.source_start(), to = glyph.source_end();
      if (const double k = x[P::Choice][0]; choice && k >= 1 && k <= glyph.alternates()->size()) {
        const S::GlyphAlt* a = glyph.alternates()->Get(std::uint32_t(k) - 1);
        from = a->source_start(), to = a->source_end();
      }
      chosen.emplace_back(x.bounds.min[0], from < to && to <= source.size() ? source.substr(from, to - from) : "?");
    }
    if (chosen.empty()) continue;
    std::string words = source;
    if (live) {
      std::stable_sort(chosen.begin(), chosen.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
      words.clear();
      for (const auto& c : chosen) words += c.second;
    }
    add(top, words, on < glyphs.size() ? " (part)" : "");
  }
  for (const auto& [text, m] : morphs) add(m.first, source_of(*e.nodes[text]), m.second ? "" : " (changing)");
  std::stable_sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) {
    return std::abs(a.y - b.y) > 0.15 ? a.y > b.y : a.x < b.x;
  });
  std::vector<std::string> out;
  for (Run& r : runs) out.push_back(std::move(r.words));
  return out;
}

struct Action {
  std::int64_t start, end;
  std::string label, where;
  std::vector<std::string> elements;
};

// One per action the script wrote: the intervals that hold clips, those of one line, label and
// span together (an animation of ten labels is one).
std::vector<Action> actions(const Elements& e, const S::ScenePackage& pkg) {
  const S::Composition& c = *pkg.composition();
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  if (!solved || !c.tracks() || !c.timing() || !c.timing()->intervals()) return {};
  std::map<std::tuple<std::int64_t, std::int64_t, std::string, std::string>, std::vector<std::string>> by;
  for (const S::Track* t : *c.tracks()) {
    if (!t->clips()) continue;
    // Named as the author made it: a letter by its text, a part of an axis by the axis.
    const std::uint32_t node = t->node();
    const std::uint32_t owner = e.text[node] >= 0 ? std::uint32_t(e.text[node]) : e.axes[node] >= 0 ? std::uint32_t(e.axes[node]) : node;
    const std::string name = e.name(owner);
    for (const S::Clip* clip : *t->clips()) {
      const S::Interval* v = c.timing()->intervals()->Get(clip->interval());
      const S::SolvedInterval* at = solved->Get(clip->interval());
      const S::Provenance* p = v->provenance() ? v->provenance() : clip->provenance();
      const std::string file = p && p->file() ? p->file()->str() : "";
      auto& names = by[{at->start(), at->end(), v->label() ? v->label()->str() : "",
                        file.empty() ? "" : file.substr(file.find_last_of('/') + 1) + ":" + std::to_string(p->line())}];
      if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    }
  }
  std::vector<Action> out;
  for (auto& [key, names] : by)
    out.push_back({std::get<0>(key), std::get<1>(key), std::get<2>(key), std::get<3>(key), std::move(names)});
  return out;
}

}  // namespace

Storyboard storyboard(const ir::Container& package, const eval::SceneEvaluator& evaluator) {
  Storyboard out;
  const S::ScenePackage& pkg = *package.package();
  if (!pkg.composition() || !pkg.composition()->nodes()) return out;
  const Elements e(*pkg.composition());
  const eval::FrameGrid& grid = evaluator.grid();
  auto seconds = [&](std::int64_t frame) { return eval::FrameGrid::seconds(grid.frame_start(frame)); };
  out.frames = settled_frames(package, evaluator);

  std::vector<std::vector<std::string>> texts(out.frames.size());
  in_parallel(out.frames.size(), [] { return 0; }, [&](std::size_t k, int) {
    texts[k] = texts_on_screen(e, evaluator.evaluate(grid.frame_start(out.frames[k])));
  });

  std::string& md = out.markdown;
  md = "# Storyboard\n\n" + std::to_string(evaluator.duration()) + " frames, " + clock(seconds(evaluator.duration())) + ", " +
       std::to_string(out.frames.size()) +
       " cells. A cell is the last moment before something at rest leaves or changes, so together they show everything "
       "that rests a second or longer, where it rests. Motion between them is not shown.\n\n## Pictures\n\n"
       "| cell | frame | time | since the last | texts on screen, top to bottom |\n|--:|--:|--:|--:|---|\n";
  std::int64_t from = 0;
  for (std::size_t k = 0; k < out.frames.size(); ++k) {
    std::string shown_texts;
    for (const std::string& t : texts[k]) shown_texts += (shown_texts.empty() ? "" : " · ") + cell(t, 72);
    md += "| " + std::to_string(k + 1) + " | " + std::to_string(out.frames[k]) + " | " + clock(seconds(out.frames[k])) +
          " | " + fixed(seconds(out.frames[k]) - seconds(from)) + " s | " + shown_texts + " |\n";
    from = out.frames[k];
  }

  md += "\n## Actions\n\n| frame | time | lasts | action | line | changes |\n|--:|--:|--:|---|---|---|\n";
  for (const Action& a : actions(e, pkg)) {
    std::string names;
    for (std::size_t k = 0; k < std::min<std::size_t>(3, a.elements.size()); ++k) names += (k ? ", " : "") + cell(a.elements[k], 60);
    if (a.elements.size() > 3) names += " and " + std::to_string(a.elements.size() - 3) + " more";
    md += "| " + std::to_string(a.start) + " | " + clock(seconds(a.start)) + " | " + fixed(seconds(a.end) - seconds(a.start)) +
          " s | " + cell(a.label, 40) + " | " + a.where + " | " + names + " |\n";
  }

  ir::Diagnostics found;
  lint(package, evaluator, found);
  md += "\n## Findings\n\n";
  if (found.items().empty()) md += "None.\n";
  for (const ir::Diagnostic& d : found.items()) {
    std::string cells;
    if (d.time_start && d.time_end)
      for (std::size_t k = 0; k < out.frames.size(); ++k)
        if (const std::int64_t t = grid.frame_start(out.frames[k]); t >= *d.time_start && t < *d.time_end)
          cells += (cells.empty() ? "" : ", ") + std::to_string(k + 1);
    md += "- " + std::string(d.code->code) + " " + d.file + ":" + std::to_string(d.line) + ": " + d.message +
          (cells.empty() ? " No cell shows it: render its frames.\n" : " Cells in that time: " + cells + ".\n");
  }
  return out;
}

}  // namespace palladion::daemon::lint
