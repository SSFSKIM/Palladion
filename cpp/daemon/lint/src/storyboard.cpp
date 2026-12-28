#include "palladion/daemon/lint/storyboard.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <future>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

#include "claims.h"
#include "elements.h"
#include "ink.h"
#include "palladion/daemon/lint/lint.h"
#include "palladion/daemon/lint/moments.h"
#include "speech.h"
#include "sweep.h"

namespace palladion::daemon::lint {

using P = S::PropertyId;

namespace {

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

constexpr double kPoint = 1e-6;  // frame units: a letter no larger has shrunk to nothing

// By node, whether it is ink of a text that a viewer sees: shown, in the frame, and not wholly under
// something opaque painted later. Letters hide no letters: a copy of one stands where it stood.
std::vector<char> letters_seen(const Elements& e, const eval::EvaluatedScene& s, Ink& ink) {
  std::vector<char> seen(e.nodes.size());
  std::vector<std::pair<std::uint32_t, Box>> under;
  for (std::uint32_t i : paint_order(e.children, e.roots, e.ordered, s)) {
    if (!shown(s.nodes[i])) continue;
    const std::uint32_t is = e.shape_of(i, s).node;
    const S::NodeKind kind = e.nodes[is]->kind_type();
    if ((is != i && e.text[is] >= 0) || kind == S::NodeKind::Glyph || kind == S::NodeKind::Text || kind == S::NodeKind::Equation) {
      const Box b = ink.box(s, i);
      if (!(std::max(b.width(), b.height()) > kPoint) || !std::isfinite(b.y1) || ink.off_frame(s, i)) continue;
      seen[i] = 1;
      under.emplace_back(i, b);
    } else {
      for (std::uint32_t u : ink.cover(s, i, under)) seen[u] = 0;
    }
  }
  return seen;
}

struct Shown {
  std::uint32_t node;
  std::string words;
  bool whole;  // neither changing into it nor a part of it
};

// The texts on screen, as displayed, top to bottom.
std::vector<Shown> texts_on_screen(const Elements& e, const eval::EvaluatedScene& s, Ink& ink) {
  struct Run {
    double top = -std::numeric_limits<double>::infinity(), x = -top;
    std::string words;
    std::uint32_t node = 0;
    bool whole = true;
  };
  std::vector<Run> runs;
  const std::vector<char> seen = letters_seen(e, s, ink);
  std::map<std::uint32_t, std::vector<std::uint32_t>> drawn;  // a text or a letter -> what draws it: itself, what has become it
  for (std::uint32_t i = 0; i < e.nodes.size(); ++i)
    if (seen[i]) drawn[e.shape_of(i, s).node].push_back(i);
  for (std::uint32_t i = 0; i < e.nodes.size(); ++i) {
    const S::Node& n = *e.nodes[i];
    if (n.kind_type() != S::NodeKind::Text && n.kind_type() != S::NodeKind::Equation) continue;
    const std::string source = source_of(n);
    Run run;
    bool changing = false;
    // Whether `at`, the text or a letter of it, is on screen, and from which x.
    auto from_x = [&](std::uint32_t at) -> std::optional<double> {
      const auto by = drawn.find(at);
      if (by == drawn.end()) return std::nullopt;
      double x = std::numeric_limits<double>::infinity();
      for (std::uint32_t d : by->second) {
        x = std::min(x, s.nodes[d].bounds.min[0]);
        run.top = std::max(run.top, s.nodes[d].bounds.max[1]);
        changing |= e.shape_of(d, s).changing;
      }
      run.x = std::min(run.x, x);
      return x;
    };
    // Its letters as nodes: which are on screen, and of a slot with choices, which one.
    std::vector<std::pair<double, std::string>> chosen;
    bool live = false, known = true, part = false;
    const bool whole = from_x(i).has_value();
    for (std::uint32_t g : e.children[i]) {
      if (e.nodes[g]->kind_type() != S::NodeKind::Glyph) continue;
      const S::Glyph& glyph = *e.nodes[g]->kind_as_Glyph();
      const bool choice = glyph.alternates() && glyph.alternates()->size();
      live |= choice;
      const std::optional<double> x = from_x(g);
      part |= !x && !whole;
      if (!x) continue;
      std::uint32_t from = glyph.source_start(), to = glyph.source_end();
      if (const double k = s.nodes[g][P::Choice][0]; choice && k >= 1 && k <= glyph.alternates()->size()) {
        const S::GlyphAlt* a = glyph.alternates()->Get(std::uint32_t(k) - 1);
        from = a->source_start(), to = a->source_end();
      }
      const bool here = from < to && to <= source.size();
      known &= here;
      chosen.emplace_back(*x, here ? source.substr(from, to - from) : "");
    }
    if (chosen.empty() && !whole) continue;
    run.words = !live ? source : known && !chosen.empty() ? "" : e.name(i);  // no telling which digits: its name
    if (run.words.empty()) {
      std::stable_sort(chosen.begin(), chosen.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
      for (const auto& c : chosen) run.words += c.second;
    }
    if (run.words.empty()) continue;
    // A live number leaves the slots it has no use for empty (its sign, a higher digit).
    run.words += changing ? " (changing)" : part && !live ? " (part)" : "";
    run.node = i, run.whole = !changing && !(part && !live);
    runs.push_back(std::move(run));
  }
  // By rows, each of the texts whose top is near its first one's, and in a row from the left.
  std::stable_sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.top > b.top; });
  for (auto row = runs.begin(); row != runs.end();) {
    const auto next = std::find_if(row, runs.end(), [&](const Run& r) { return row->top - r.top > 0.15; });
    std::stable_sort(row, next, [](const Run& a, const Run& b) { return a.x < b.x; });
    row = next;
  }
  std::vector<Shown> out;
  for (Run& r : runs) out.push_back({r.node, std::move(r.words), r.whole});
  return out;
}

// By cell, the texts that came after the cell before and were gone again: in neither picture, each with the seconds it was
// there whole, a word a viewer may not have had the time to read.
std::vector<std::vector<std::string>> passed_between(const Elements& e, const S::Composition& c, const eval::SceneEvaluator& evaluator,
                                                     const std::vector<std::int64_t>& cells, const std::vector<std::vector<Shown>>& texts) {
  const Instants instants(evaluator.grid(), evaluator.duration());
  std::vector<std::vector<Shown>> at(instants.count());
  in_parallel(instants.count(), [&] { return Ink(evaluator, c); }, [&](std::size_t k, Ink& ink) {
    at[k] = texts_on_screen(e, seen_at(evaluator, c, evaluator.grid().frame_start(instants.frame(k))), ink);
  });
  std::vector<std::vector<std::string>> out(cells.size());
  std::size_t k = 0;
  for (std::size_t cell = 0; cell < cells.size(); ++cell) {
    std::set<std::uint32_t> pictured;
    std::set<std::string> read;  // a copy of what is there anyway is no loss
    for (std::size_t c = cell > 0 ? cell - 1 : 0; c <= cell; ++c)
      for (const Shown& t : texts[c]) pictured.insert(t.node), read.insert(t.words);
    std::vector<std::uint32_t> order;
    std::map<std::uint32_t, std::pair<std::string, std::size_t>> there;
    for (; k < at.size() && instants.frame(k) <= cells[cell]; ++k)
      for (Shown& t : at[k]) {
        if (!t.whole || pictured.contains(t.node) || read.contains(t.words)) continue;
        auto [x, fresh] = there.try_emplace(t.node);
        if (fresh) order.push_back(t.node);
        x->second.first = std::move(t.words), ++x->second.second;
      }
    for (const std::uint32_t n : order) out[cell].push_back(fixed(double(there[n].second) * instants.seconds) + " s: " + there[n].first);
  }
  return out;
}

// Labels of the clips the SDK adds of its own (palladion/timeline/presence.py): one shows or hides
// an element, and is called so in the table; the other only orders the painting.
constexpr const char *kPresence = "presence", *kPlacement = "placement", *kShown = "shown", *kHidden = "hidden", *kSound = "sound";

struct Action {
  std::int64_t start, end;  // frames
  std::string label, where, cue, follows;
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
  using Edge = std::pair<std::uint32_t, bool>;  // an interval, and whether its end
  std::map<Edge, std::string> pins;             // -> the word
  std::map<Edge, Edge> held;                    // -> another interval's edge, at some offset
  std::set<Edge> timed;                         // held to a time the script gave
  std::map<std::uint32_t, Edge> authored;       // the SDK's interval of a presence -> the edge it is held to
  if (const auto* constraints = c.timing()->constraints())
    for (const S::Constraint* k : *constraints) {
      auto edge = [](const S::TimeAnchor* a) {
        return a && (a->kind() == S::TimeAnchorKind::IntervalStart || a->kind() == S::TimeAnchorKind::IntervalEnd);
      };
      if (k->lo() != k->hi() || !k->a() || !edge(k->b())) continue;
      if (!edge(k->a())) {  // a cue of the script's own or the scene's start: no action moves it
        timed.insert({k->b()->index(), k->b()->kind() == S::TimeAnchorKind::IntervalEnd});
        continue;
      }
      const bool from_end = k->a()->kind() == S::TimeAnchorKind::IntervalEnd, to_end = k->b()->kind() == S::TimeAnchorKind::IntervalEnd;
      if (k->lo() == 0 && !to_end && k->label() && k->label()->string_view() == kPresence)
        authored[k->b()->index()] = {k->a()->index(), from_end};
      held.try_emplace({k->b()->index(), to_end}, Edge{k->a()->index(), from_end});
      if (from_end) continue;
      const auto n = std::find_if(speech.clips.begin(), speech.clips.end(),
                                  [&](const Speech::Clip& x) { return x.interval == k->a()->index(); });
      if (n == speech.clips.end()) continue;
      const std::int64_t frame = grid.frame_start(1) - grid.frame_start(0);
      std::string to;  // every word that begins in that frame: which one was meant is not written down
      for (const Speech::Word& w : n->words)
        if ((2 * (w.t0 - n->start) + frame) / (2 * frame) * frame == k->lo())
          to += (to.empty() ? "\"" : " or \"") + std::string(w.word) + "\"";
      const bool estimated = !to.empty() && !n->measured && speech.measured();
      if (k->lo() == 0) to = "the narration's start" + (to.empty() ? "" : " (" + to + (estimated ? ", its time estimated)" : ")"));
      else if (estimated) to += " (its time estimated)";
      if (!to.empty()) pins[{k->b()->index(), to_end}] = to;
    }
  std::vector<std::int32_t> parent(intervals.size(), -1);
  for (std::uint32_t i = 0; i < intervals.size(); ++i)
    if (const auto* children = intervals.Get(i)->children())
      for (std::uint32_t x : *children) parent[x] = std::int32_t(i);
  // Pinned itself, or the first (for an end, the last) of a group that is.
  auto pinned = [&](std::uint32_t interval, bool end) -> std::string {
    if (const auto held = authored.find(interval); held != authored.end() && !end) std::tie(interval, end) = held->second;
    auto edge = [&](std::uint32_t i) { return end ? solved->Get(i)->end() : solved->Get(i)->start(); };
    for (std::int32_t i = std::int32_t(interval); i >= 0 && edge(std::uint32_t(i)) == edge(interval); i = parent[std::size_t(i)])
      if (const auto p = pins.find({std::uint32_t(i), end}); p != pins.end()) return p->second;
    return "";
  };

  // What the script calls an interval and where it wrote it, for those that hold its clips.
  std::vector<std::pair<std::string, std::string>> called(intervals.size());
  auto call = [&](std::uint32_t interval, const S::Provenance* of) {
    const S::Interval* v = intervals.Get(interval);
    const S::Provenance* p = v->provenance() ? v->provenance() : of;
    const std::string file = p && p->file() ? p->file()->str() : "";
    std::string label = v->label() ? v->label()->str() : "";
    if (label == "AnimationBuilder") label = "animate";
    return std::pair{label, file.empty() ? "" : file.substr(file.find_last_of('/') + 1) + ":" + std::to_string(p->line())};
  };
  // A change of shape is no clip: its node's Choice turns, at an instant, to the outline that runs over its interval.
  std::vector<std::vector<std::uint32_t>> changes(e.nodes.size());
  eval::each_captured(c, [&](std::uint32_t node, std::uint32_t, const S::OutlineCapture& o) {
    changes[node].push_back(o.interval());
    called[o.interval()] = call(o.interval(), e.nodes[node]->provenance());
  });
  const auto turns = [&](const S::Track& t, const S::Clip& clip) {
    const S::SolvedInterval* at = solved->Get(clip.interval());
    return t.property() == P::Choice && at->start() == at->end() && !changes[t.node()].empty();
  };
  for (const S::Track* t : *c.tracks())
    if (t->clips())
      for (const S::Clip* clip : *t->clips())
        if (auto x = call(clip->interval(), clip->provenance()); x.first != kPlacement && x.first != kPresence && !turns(*t, *clip))
          called[clip->interval()] = std::move(x);
  auto time_of = [&](const Edge& x) { return x.second ? solved->Get(x.first)->end() : solved->Get(x.first)->start(); };
  // The action an edge of an interval or a group is: in a sequence that of its first or last member,
  // and of a parallel group's members, those that start or end with it. Empty for a wait.
  std::function<std::string(const Edge&)> at_edge = [&](const Edge& x) -> std::string {
    const auto [i, end] = x;
    if (const auto& [label, where] = called[i]; !label.empty() || !where.empty())
      return label + (label.empty() || where.empty() ? "" : " ") + where;
    if (std::any_of(speech.clips.begin(), speech.clips.end(), [&](const Speech::Clip& c) { return c.interval == x.first; })) return "the narration";
    const auto* in = intervals.Get(i)->children();
    if (!in || !in->size()) return "";
    if (intervals.Get(i)->group() == S::IntervalGroup::Sequential) {
      const Edge member{in->Get(end ? in->size() - 1 : 0), end};
      return time_of(member) == time_of(x) ? at_edge(member) : "";
    }
    std::string first;
    std::size_t with = 0;
    for (std::uint32_t m : *in)
      if (time_of({m, end}) == time_of(x))
        if (std::string a = at_edge({m, end}); !a.empty()) first.empty() ? first = std::move(a), void() : void(++with);
    return first + (with ? " and " + std::to_string(with) + " more" : "");
  };
  // What a start is held to, when it is no word itself, with the time between: what the script
  // pinned it to, or the action before it in its sequence. Followed back through waits of a fixed
  // length only: nothing before a wait that stretches holds what comes after it.
  auto pinned_to = [&](const Edge& x) -> std::optional<std::pair<std::int64_t, std::string>> {
    if (timed.contains(x)) return std::pair{time_of(x), std::string()};
    if (const auto p = pins.find(x); p != pins.end()) return std::pair{time_of(x), p->second};
    if (const auto h = held.find(x); h != held.end()) {
      const std::string what = at_edge(h->second);
      return std::pair{time_of(h->second), what.empty() ? "a wait" : (h->second.second ? "the end of " : "the start of ") + what};
    }
    return std::nullopt;
  };
  std::function<bool(std::uint32_t)> fixed_length = [&](std::uint32_t i) {
    const S::Interval& v = *intervals.Get(i);
    if (v.group() == S::IntervalGroup::Leaf) return v.min() == v.max();
    return v.children() && v.children()->size() && std::all_of(v.children()->begin(), v.children()->end(), fixed_length);
  };
  auto follows = [&](std::uint32_t interval) -> std::string {
    auto told = [&](const std::pair<std::int64_t, std::string>& to) -> std::string {
      if (to.second.empty()) return "a time of its own";
      const double apart = eval::FrameGrid::seconds(grid.frame_start(time_of({interval, false})) - grid.frame_start(to.first));
      if (std::abs(apart) < 0.05) return to.second;
      return fixed(std::abs(apart)) + (apart < 0 ? " s before " : " s after ") + to.second;
    };
    for (std::int32_t i = std::int32_t(interval); i >= 0; i = parent[std::size_t(i)]) {
      if (const auto to = pinned_to({std::uint32_t(i), false})) return told(*to);
      const std::int32_t up = parent[std::size_t(i)];
      if (up < 0 || intervals.Get(std::uint32_t(up))->group() != S::IntervalGroup::Sequential) continue;
      const auto& in = *intervals.Get(std::uint32_t(up))->children();
      std::uint32_t k = 0;
      while (in.Get(k) != std::uint32_t(i)) ++k;
      while (k-- > 0) {
        const Edge before{in.Get(k), true};
        if (const auto to = pinned_to(before)) return told(*to);
        if (const std::string what = at_edge(before); !what.empty()) return told({time_of(before), "the end of " + what});
        if (!fixed_length(before.first)) return "";
        if (const auto to = pinned_to({before.first, false})) return told(*to);
      }
    }
    return "";
  };

  std::map<std::tuple<std::int64_t, std::int64_t, std::string, std::string>, Action> by;
  std::map<std::int64_t, eval::EvaluatedScene> at_frame;
  auto row = [&](std::uint32_t node, std::uint32_t interval, const S::Provenance* of) {
    const S::SolvedInterval* at = solved->Get(interval);
    auto [label, where] = call(interval, of);
    if (label == kPlacement) return;
    if (label == kPresence && at->start() < evaluator.duration()) {
      const auto [s, fresh] = at_frame.try_emplace(at->start());
      if (fresh) s->second = seen_at(evaluator, c, grid.frame_start(at->start()));
      const eval::EvaluatedNode& n = s->second.nodes[node];
      label = n.visible && eval::opacity_shows(n.opacity) ? kShown : kHidden;
    }
    // Named as the author made it: a letter by its text, a part of an axis by the axis.
    const std::string name = e.name(e.text[node] >= 0 ? std::uint32_t(e.text[node]) : e.axes[node] >= 0 ? std::uint32_t(e.axes[node]) : node);
    Action& a = by.try_emplace({at->start(), at->end(), label, where}, Action{at->start(), at->end(), label, where, "", "", {}}).first->second;
    if (std::find(a.elements.begin(), a.elements.end(), name) == a.elements.end()) a.elements.push_back(name);
    if (a.cue.empty()) {
      a.cue = pinned(interval, false);
      if (const std::string end = a.end > a.start ? pinned(interval, true) : ""; !end.empty())
        a.cue += (a.cue.empty() ? "ends at " : ", ends at ") + end;
    }
    if (a.follows.empty() && pinned(interval, false).empty()) a.follows = follows(interval);
  };
  for (const S::Track* t : *c.tracks()) {
    if (!t->clips()) continue;
    const std::uint32_t node = t->node();
    for (const S::Clip* clip : *t->clips()) {
      if (!turns(*t, *clip)) row(node, clip->interval(), clip->provenance());
    }
  }
  for (std::uint32_t node = 0; node < changes.size(); ++node)
    for (std::uint32_t interval : changes[node]) row(node, interval, e.nodes[node]->provenance());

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

// The sound effects, as rows beside the actions: at the event each is for, or where it begins when
// that is later. No picture shows one, and who reads the storyboard does not hear them.
std::vector<Action> sounds(const S::ScenePackage& pkg, const eval::SceneEvaluator& evaluator, const Speech& speech) {
  std::vector<Action> out;
  const auto* clips = pkg.composition()->sounds();
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  if (!clips || !solved || evaluator.duration() <= 0) return out;
  const eval::FrameGrid& grid = evaluator.grid();
  const std::int64_t end = grid.frame_start(evaluator.duration());
  const S::SoundClip* before = nullptr;
  for (const S::SoundClip* c : *clips) {
    // A video's own sound, once for all its stretches: its rounds, or what is left of it beside a stop.
    const S::SoundClip* was = std::exchange(before, c);
    if (was && c->with_picture() && was->with_picture() && was->blob() == c->blob()) continue;
    const S::SolvedInterval* at = solved->Get(c->interval());
    const std::int64_t event = grid.frame_start(c->at_end() ? at->end() : at->start()) + c->offset(), begins = event + c->delay();
    const std::int64_t frame = grid.frame_at(std::clamp<std::int64_t>(std::max(event, begins), 0, end - 1));
    const double early = eval::FrameGrid::seconds(event - begins);
    std::string name = c->name() ? c->name()->str() : "";
    if (begins >= end) name += " (begins after the last frame: not heard)";
    else if (early >= 0.05) name += " (begins " + fixed(early) + " s before)";
    if (const S::SoundEnd* u = c->until()) {
      const S::SolvedInterval* there = solved->Get(u->interval());
      const std::int64_t over = grid.frame_start(u->at_end() ? there->end() : there->start()) + u->offset();
      if (over <= begins) name += " (over before it begins: not heard)";
      else name += (c->loops() ? " (round and round, for " : " (for up to ") + fixed(eval::FrameGrid::seconds(over - begins)) + " s)";
    } else if (c->loops() && begins < end) {
      name += " (round and round to the scene's end, for " + fixed(eval::FrameGrid::seconds(end - begins)) + " s)";
    }
    if (c->speech()) name += " (speech)";
    if (c->under_speech() >= 0) name += " (stays " + fixed(c->under_speech()) + " LU under speech)";
    const Speech::Word* w = speech.at(grid.frame_start(frame));
    out.push_back({frame, frame, std::string(kSound), "", w ? "during " + std::string(w->word) : "", "", {std::move(name)}});
  }
  return out;
}

}  // namespace

Storyboard storyboard(const ir::Container& package, const eval::SceneEvaluator& evaluator, double every, const Findings& findings) {
  Storyboard out;
  const S::ScenePackage& pkg = *package.package();
  if (!pkg.composition() || !pkg.composition()->nodes()) return out;
  std::future<std::shared_ptr<const ir::Diagnostics>> linted = std::async(std::launch::async, [&] {
    if (findings) return findings();
    auto found = std::make_shared<ir::Diagnostics>();
    lint(package, evaluator, *found);
    return std::shared_ptr<const ir::Diagnostics>(found);
  });
  const eval::FrameGrid& grid = evaluator.grid();
  const Elements e(pkg, grid);
  auto seconds = [&](std::int64_t frame) { return eval::FrameGrid::seconds(grid.frame_start(frame)); };
  if (every > 0) {
    // Each step's own frame, not a rounded number of frames after the one before: the times stay even.
    const double step = std::max(1.0, every * double(grid.num()) / double(grid.den()));
    const std::int64_t last = evaluator.duration() - 1;
    for (std::int64_t k = 0, f = 0; f < last; f = std::int64_t(std::min(double(last), double(++k) * step + 1e-6)))
      if (out.frames.empty() || f > out.frames.back()) out.frames.push_back(f);
    if (last >= 0) out.frames.push_back(last);
  } else {
    out.frames = settled_frames(package, evaluator);
  }

  const Speech speech(pkg, [&](std::int64_t frame) { return grid.frame_start(frame); });
  const bool spoken = speech.has_words();

  std::vector<std::vector<Shown>> shown_at(out.frames.size());
  const bool claims = pkg.composition()->claims() && pkg.composition()->claims()->size();
  std::vector<std::vector<char>> drawn(claims ? out.frames.size() : 0);
  in_parallel(out.frames.size(), [&] { return Ink(evaluator, *pkg.composition()); }, [&](std::size_t k, Ink& ink) {
    const eval::EvaluatedScene s = seen_at(evaluator, *pkg.composition(), grid.frame_start(out.frames[k]));
    shown_at[k] = texts_on_screen(e, s, ink);
    if (claims) drawn[k] = drawn_nodes(e, s, ink);
  });

  std::vector<std::vector<std::string>> texts(out.frames.size());
  for (std::size_t k = 0; k < texts.size(); ++k)
    for (const Shown& t : shown_at[k]) texts[k].push_back(t.words);
  const std::vector<std::vector<std::string>> passed = passed_between(e, *pkg.composition(), evaluator, out.frames, shown_at);
  const bool passing = std::any_of(passed.begin(), passed.end(), [](const auto& t) { return !t.empty(); });

  // By cell, for how long nothing on screen changes while it stands there; 0 for less than a viewer notices.
  constexpr double kStands = 3;  // seconds
  std::vector<double> stands(out.frames.size());
  for (const Stretch& s : stills(package, evaluator, {0, evaluator.duration() - 1}, kStands, true))
    if (const double length = seconds(s.last + 1) - seconds(s.first); length >= kStands)
      for (std::size_t k = 0; k < out.frames.size(); ++k)
        if (out.frames[k] >= s.first && out.frames[k] <= s.last) stands[k] = length;
  const bool standing = std::any_of(stands.begin(), stands.end(), [](double s) { return s > 0; });

  char apart[32];
  std::snprintf(apart, sizeof apart, "%g", every);
  std::string& md = out.markdown;
  md = "# Storyboard\n\n" + std::to_string(evaluator.duration()) + " frames, " + clock(seconds(evaluator.duration())) + ", " +
       std::to_string(out.frames.size()) +
       (every > 0 ? " cells, one each " + std::string(apart) + " s and the last frame. What is there between two of them is in none.\n\n## Pictures\n\n"
                  : " cells. A cell is the last moment before something at rest leaves or changes, so together they show everything "
                    "that rests a second or longer, where it rests, and where nothing does the picture each five seconds it changes. Motion between them "
                    "is not shown. A shader of the scene's own is known only by what it is told: a cell shows what it draws while a number of it rests.\n\n## Pictures\n\n") +
       "A page is one sheet, `<stem>.storyboard.<page>.png`. The table has the texts that came since the cell before, top to "
       "bottom, and those that went; every other text is still on screen.\n" +
       (passing ? "*In no cell* are texts that came and went between two cells, each with how long it stood: ask whether that is enough to read it.\n" : "") +
       (standing ? "*Still* is for how long nothing changes on screen about that cell. Read what is said meanwhile: a picture that has nothing to do with it, or was taken in long before, has lost the viewer.\n" : "");
  std::int64_t from = 0;
  for (std::size_t k = 0; k < out.frames.size(); ++k) {
    if (k % kStoryboardPage == 0) {
      md += "\n### Page " + std::to_string(k / kStoryboardPage + 1) + "\n\n";
      if (k > 0 && !texts[k - 1].empty()) md += "On screen before it: " + listed(texts[k - 1]) + "\n\n";
      md += "| cell | frame | time | since the last |" + std::string(spoken ? " said since the last |" : "") + " new texts | gone |" + (passing ? " in no cell |" : "") + "\n|--:|--:|--:|--:|" +
            (spoken ? "---|" : "") + "---|---|" + (passing ? "---|" : "") + "\n";
    }
    std::vector<std::string> came = texts[k], went = k > 0 ? texts[k - 1] : std::vector<std::string>{};
    std::erase_if(came, [&](const std::string& t) {
      const auto old = std::find(went.begin(), went.end(), t);
      if (old == went.end()) return false;
      went.erase(old);
      return true;
    });
    md += "| " + std::to_string(k + 1) + " | " + std::to_string(out.frames[k]) + " | " + clock(seconds(out.frames[k])) +
          " | " + fixed(seconds(out.frames[k]) - seconds(from)) + " s" + (stands[k] > 0 ? ", still " + fixed(stands[k]) + " s" : "") + " | " +
          (spoken ? cell(speech.between(grid.frame_start(from), grid.frame_start(out.frames[k])), 400) + " | " : "") + listed(came) +
          " | " + listed(went) + " |" + (passing ? " " + listed(passed[k]) + " |" : "") + "\n";
    from = out.frames[k];
  }

  md += "\n## Actions\n\n";
  if (spoken) md += "A word in quotes is one the script pinned the action to, or one of several that begin in its frame; *during* names the word being said as it starts." +
                    std::string(speech.measured() ? "" : " The words' times are estimated, so an action pinned to one moves when the audio is made.") + "\n\n";
  md += "*Follows* is what this one's start is held to: move that, and this one moves with it. One with a time of its own stays where the script put it."
        " \"And N more\" end there too, and the last to end holds it.\n\n";
  md += "| frame | time | lasts | action | line | changes |" + std::string(spoken ? " word |" : "") + " follows |\n|--:|--:|--:|---|---|---|---|" +
        (spoken ? "---|" : "") + "\n";
  std::vector<Action> rows = actions(e, pkg, evaluator, speech);
  for (Action& s : sounds(pkg, evaluator, speech)) rows.push_back(std::move(s));
  std::stable_sort(rows.begin(), rows.end(), [](const Action& a, const Action& b) { return a.start < b.start; });
  for (const Action& a : rows) {
    std::string names;
    for (std::size_t k = 0; k < std::min<std::size_t>(3, a.elements.size()); ++k) names += (k ? ", " : "") + cell(a.elements[k], 90);
    if (a.elements.size() > 3) names += " and " + std::to_string(a.elements.size() - 3) + " more";
    md += "| " + std::to_string(a.start) + " | " + clock(seconds(a.start)) + " | " +
          (a.label == kSound ? "" : fixed(seconds(a.end) - seconds(a.start)) + " s") + " | " + cell(a.label, 40) + " | " + a.where + " | " + names + " |" + (spoken ? " " + cell(a.cue, 80) + " |" : "") + " " + cell(a.follows, 80) + " |\n";
  }

  md += claims_listed(e, *pkg.composition(), drawn, speech);

  const std::shared_ptr<const ir::Diagnostics> found = linted.get();
  md += "\n## Findings\n\n";
  if (found->items().empty()) md += "None.\n";
  for (const ir::Diagnostic& d : found->items()) {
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
