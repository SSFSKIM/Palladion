#include "palladion/daemon/lint/storyboard.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <tuple>

#include "elements.h"
#include "palladion/daemon/lint/lint.h"
#include "palladion/daemon/lint/moments.h"
#include "speech.h"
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

std::string listed(const std::vector<std::string>& texts) {
  std::string out;
  for (const std::string& t : texts) out += (out.empty() ? "" : " · ") + cell(t, 72);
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
    bool live = false, known = true;
    std::size_t on = 0;
    std::uint32_t top = 0;
    for (std::uint32_t g : glyphs) {
      const S::Glyph& glyph = *e.nodes[g]->kind_as_Glyph();
      const eval::EvaluatedNode& x = s.nodes[g];
      const bool choice = glyph.alternates() && glyph.alternates()->size();
      live |= choice;
      if (!shown(x) || x.bounds.empty()) continue;
      if (!on || x.bounds.max[1] > s.nodes[top].bounds.max[1] || s.nodes[top].bounds.empty()) top = g;
      ++on;
      std::uint32_t from = glyph.source_start(), to = glyph.source_end();
      if (const double k = x[P::Choice][0]; choice && k >= 1 && k <= glyph.alternates()->size()) {
        const S::GlyphAlt* a = glyph.alternates()->Get(std::uint32_t(k) - 1);
        from = a->source_start(), to = a->source_end();
      }
      const bool here = from < to && to <= source.size();
      known &= here;
      chosen.emplace_back(x.bounds.min[0], here ? source.substr(from, to - from) : "");
    }
    if (chosen.empty()) continue;
    std::string words = known || !live ? source : e.name(i);  // no telling which digits: its name
    if (live && known) {
      std::stable_sort(chosen.begin(), chosen.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
      words.clear();
      for (const auto& c : chosen) words += c.second;
    }
    // A live number leaves the slots it has no use for empty (its sign, a higher digit).
    add(top, words, !live && on < glyphs.size() ? " (part)" : "");
  }
  for (const auto& [text, m] : morphs) add(m.first, source_of(*e.nodes[text]), m.second ? "" : " (changing)");
  std::stable_sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) {
    return std::abs(a.y - b.y) > 0.15 ? a.y > b.y : a.x < b.x;
  });
  std::vector<std::string> out;
  for (Run& r : runs) out.push_back(std::move(r.words));
  return out;
}

// Labels of the clips the SDK adds of its own (palladion/timeline/presence.py): one shows or hides
// an element, and is called so in the table; the other only orders the painting.
constexpr const char *kPresence = "presence", *kPlacement = "placement", *kShown = "shown", *kHidden = "hidden";

struct Action {
  std::int64_t start, end;  // frames
  std::string label, where, cue;
  std::vector<std::string> elements;
};

// One per action the script wrote: the intervals that hold clips, those of one line, label and
// span together (an animation of ten labels is one).
std::vector<Action> actions(const Elements& e, const S::ScenePackage& pkg, const eval::SceneEvaluator& evaluator,
                            const Speech& speech) {
  const S::Composition& c = *pkg.composition();
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  if (!solved || !c.tracks() || !c.timing() || !c.timing()->intervals()) return {};
  const auto& intervals = *c.timing()->intervals();
  const eval::FrameGrid& grid = evaluator.grid();

  // What the script pinned to a spoken word: an interval's start or end held at one offset from a
  // narration's start, which is a word's, rounded to a frame as the SDK rounds it (Scene.frame_offset).
  std::map<std::pair<std::uint32_t, bool>, std::string> pins;  // an interval and whether its end -> the word
  if (const auto* constraints = c.timing()->constraints())
    for (const S::Constraint* k : *constraints) {
      if (k->lo() != k->hi() || !k->a() || !k->b() || k->a()->kind() != S::TimeAnchorKind::IntervalStart ||
          (k->b()->kind() != S::TimeAnchorKind::IntervalStart && k->b()->kind() != S::TimeAnchorKind::IntervalEnd))
        continue;
      const auto n = std::find_if(speech.clips.begin(), speech.clips.end(),
                                  [&](const Speech::Clip& x) { return x.interval == k->a()->index(); });
      if (n == speech.clips.end()) continue;
      const std::int64_t frame = grid.frame_start(1) - grid.frame_start(0);
      const auto w = std::find_if(n->words.begin(), n->words.end(), [&](const Speech::Word& x) {
        return (2 * (x.t0 - n->start) + frame) / (2 * frame) * frame == k->lo();
      });
      const std::string to = w != n->words.end() ? "\"" + std::string(w->word) + "\"" + (n->measured || !speech.measured() ? "" : " (its time estimated)")
                             : k->lo() == 0      ? "the narration's start"
                                                 : "";
      if (!to.empty()) pins[{k->b()->index(), k->b()->kind() == S::TimeAnchorKind::IntervalEnd}] = to;
    }
  std::vector<std::int32_t> parent(intervals.size(), -1);
  for (std::uint32_t i = 0; i < intervals.size(); ++i)
    if (const auto* children = intervals.Get(i)->children())
      for (std::uint32_t x : *children) parent[x] = std::int32_t(i);
  // Pinned itself, or the first (for an end, the last) of a group that is.
  auto pinned = [&](std::uint32_t interval, bool end) -> std::string {
    auto edge = [&](std::uint32_t i) { return end ? solved->Get(i)->end() : solved->Get(i)->start(); };
    for (std::int32_t i = std::int32_t(interval); i >= 0 && edge(std::uint32_t(i)) == edge(interval); i = parent[std::size_t(i)])
      if (const auto p = pins.find({std::uint32_t(i), end}); p != pins.end()) return p->second;
    return "";
  };

  std::map<std::tuple<std::int64_t, std::int64_t, std::string, std::string>, Action> by;
  std::map<std::int64_t, eval::EvaluatedScene> at_frame;
  for (const S::Track* t : *c.tracks()) {
    if (!t->clips()) continue;
    // Named as the author made it: a letter by its text, a part of an axis by the axis.
    const std::uint32_t node = t->node();
    const std::uint32_t owner = e.text[node] >= 0 ? std::uint32_t(e.text[node]) : e.axes[node] >= 0 ? std::uint32_t(e.axes[node]) : node;
    const std::string name = e.name(owner);
    for (const S::Clip* clip : *t->clips()) {
      const S::Interval* v = intervals.Get(clip->interval());
      const S::SolvedInterval* at = solved->Get(clip->interval());
      const S::Provenance* p = v->provenance() ? v->provenance() : clip->provenance();
      const std::string file = p && p->file() ? p->file()->str() : "";
      std::string label = v->label() ? v->label()->str() : "";
      if (label == "AnimationBuilder") label = "animate";
      if (label == kPlacement) continue;
      if (label == kPresence && at->start() < evaluator.duration()) {
        const auto [s, fresh] = at_frame.try_emplace(at->start());
        if (fresh) s->second = evaluator.evaluate(grid.frame_start(at->start()));
        const eval::EvaluatedNode& n = s->second.nodes[node];
        label = n.visible && eval::opacity_shows(n.opacity) ? kShown : kHidden;
      }
      const std::string where = file.empty() ? "" : file.substr(file.find_last_of('/') + 1) + ":" + std::to_string(p->line());
      Action& a = by.try_emplace({at->start(), at->end(), label, where}, Action{at->start(), at->end(), label, where, "", {}}).first->second;
      if (std::find(a.elements.begin(), a.elements.end(), name) == a.elements.end()) a.elements.push_back(name);
      if (a.cue.empty()) {
        a.cue = pinned(clip->interval(), false);
        if (const std::string end = a.end > a.start ? pinned(clip->interval(), true) : ""; !end.empty())
          a.cue += (a.cue.empty() ? "ends at " : ", ends at ") + end;
      }
    }
  }

  // The SDK shows or hides an element with a clip of its own beside the animation that brings it in
  // or takes it out; it is a row only where the script wrote nothing else.
  auto own = [](const Action& a) { return a.label == kShown || a.label == kHidden; };
  std::set<std::pair<std::string, std::int64_t>> written;
  for (const auto& [key, a] : by)
    if (!own(a)) written.insert({a.where, a.start}), written.insert({a.where, a.end});
  std::vector<Action> out;
  for (auto& [key, a] : by) {
    if (own(a) && written.contains({a.where, a.start})) continue;
    if (a.cue.empty())
      if (const Speech::Word* w = speech.at(grid.frame_start(a.start))) a.cue = "during " + std::string(w->word);
    out.push_back(std::move(a));
  }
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

  const Speech speech(pkg, [&](std::int64_t frame) { return grid.frame_start(frame); });
  const bool spoken = speech.has_words();

  std::vector<std::vector<std::string>> texts(out.frames.size());
  in_parallel(out.frames.size(), [] { return 0; }, [&](std::size_t k, int) {
    texts[k] = texts_on_screen(e, evaluator.evaluate(grid.frame_start(out.frames[k])));
  });

  std::string& md = out.markdown;
  md = "# Storyboard\n\n" + std::to_string(evaluator.duration()) + " frames, " + clock(seconds(evaluator.duration())) + ", " +
       std::to_string(out.frames.size()) +
       " cells. A cell is the last moment before something at rest leaves or changes, so together they show everything "
       "that rests a second or longer, where it rests. Motion between them is not shown.\n\n## Pictures\n\n"
       "A page is one sheet, `<stem>.storyboard.<page>.png`. The table has the texts that came since the cell before, top to "
       "bottom, and those that went; every other text is still on screen.\n";
  std::int64_t from = 0;
  for (std::size_t k = 0; k < out.frames.size(); ++k) {
    if (k % kStoryboardPage == 0) {
      md += "\n### Page " + std::to_string(k / kStoryboardPage + 1) + "\n\n";
      if (k > 0 && !texts[k - 1].empty()) md += "On screen before it: " + listed(texts[k - 1]) + "\n\n";
      md += "| cell | frame | time | since the last |" + std::string(spoken ? " said since the last |" : "") + " new texts | gone |\n|--:|--:|--:|--:|" +
            (spoken ? "---|" : "") + "---|---|\n";
    }
    std::vector<std::string> came = texts[k], went = k > 0 ? texts[k - 1] : std::vector<std::string>{};
    std::erase_if(came, [&](const std::string& t) {
      const auto old = std::find(went.begin(), went.end(), t);
      if (old == went.end()) return false;
      went.erase(old);
      return true;
    });
    md += "| " + std::to_string(k + 1) + " | " + std::to_string(out.frames[k]) + " | " + clock(seconds(out.frames[k])) +
          " | " + fixed(seconds(out.frames[k]) - seconds(from)) + " s | " +
          (spoken ? cell(speech.between(grid.frame_start(from), grid.frame_start(out.frames[k])), 400) + " | " : "") + listed(came) +
          " | " + listed(went) + " |\n";
    from = out.frames[k];
  }

  md += "\n## Actions\n\n";
  if (spoken) md += "A word in quotes is one the script pinned the action to; *during* names the word being said as it starts." +
                    std::string(speech.measured() ? "" : " The words' times are estimated, so an action pinned to one moves when the audio is made.") + "\n\n";
  md += "| frame | time | lasts | action | line | changes |" + std::string(spoken ? " word |" : "") + "\n|--:|--:|--:|---|---|---|" +
        (spoken ? "---|" : "") + "\n";
  for (const Action& a : actions(e, pkg, evaluator, speech)) {
    std::string names;
    for (std::size_t k = 0; k < std::min<std::size_t>(3, a.elements.size()); ++k) names += (k ? ", " : "") + cell(a.elements[k], 90);
    if (a.elements.size() > 3) names += " and " + std::to_string(a.elements.size() - 3) + " more";
    md += "| " + std::to_string(a.start) + " | " + clock(seconds(a.start)) + " | " + fixed(seconds(a.end) - seconds(a.start)) +
          " s | " + cell(a.label, 40) + " | " + a.where + " | " + names + " |" + (spoken ? " " + cell(a.cue, 80) + " |" : "") + "\n";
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
          (cells.empty() ? ". No cell shows it: render its frames.\n" : ". Cells in that time: " + cells + ".\n");
  }
  return out;
}

}  // namespace palladion::daemon::lint
