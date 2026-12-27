#include "palladion/daemon/lint/lint.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

#include "elements.h"
#include "ink.h"
#include "jump.h"
#include "palladion/daemon/lint/moments.h"
#include "palladion/eval/loose_curves.h"
#include "speech.h"
#include "sweep.h"
#include "through.h"

namespace palladion::daemon::lint {

namespace S = palladion::schema;
using P = S::PropertyId;

namespace {

// ---------------------------------------------------------------- thresholds

constexpr double kLasts = 1.0;      // a contact on screen this long in all is one a viewer sees
constexpr double kDips = 0.3;       // a text that goes past the edge and comes back: this long is seen
constexpr double kReadable = 0.5;   // below this opacity a text or a line is arriving or leaving
constexpr double kOpaque = 0.75 - 1e-6;  // a fill at least this opaque, a text's backing as Manim makes it, hides what is under it
constexpr double kMargin = 0.01;    // frame units, a pixel at 1080p: ink that close is cut by the last row
constexpr double kOverlap = 0.15;   // of the smaller letter's box, on both axes: letters that touch are not this
constexpr double kDeadAir = 4.0;    // seconds with nothing moving and nothing said: a viewer thinks it stopped
constexpr double kHidden = 0.25;    // of a letter's ink: with less gone it still reads
constexpr double kSolid = 0.98;     // a fill at least this opaque leaves nothing to see under it

// ---------------------------------------------------------------- one instant

struct Hit {
  std::uint32_t text, other;
  double measured;
  enum Kind : std::uint8_t { Overlap, Struck, Covered, Edge } kind;
};

// A contact over the instants that show it, each added as one of its own.
struct Lasting {
  std::int64_t first = std::numeric_limits<std::int64_t>::max(), last = 0;  // frames
  std::size_t samples = 0;
  Hit hit{0, 0, -1e9, Hit::Edge};  // who met whom at the first, how much and how at the worst
  bool enough = false;  // to be told of, however short

  void add(const Lasting& o) {
    if (o.first < first) first = o.first, hit.text = o.hit.text, hit.other = o.hit.other;
    // Merged in any order, so equals are settled by kind.
    if (std::pair(o.hit.measured, hit.kind) > std::pair(hit.measured, o.hit.kind))
      hit.measured = o.hit.measured, hit.kind = o.hit.kind;
    last = std::max(last, o.last), samples += o.samples;
  }
};
// One for a finding's code and the two nodes, whichever is on top.
using Contacts = std::map<std::tuple<std::string_view, std::uint32_t, std::uint32_t>, Lasting>;

// By text, how much of the letter that loses most is past the frame's edge at each instant the text is
// readable, from 0 to 1; without end where all of it is outside.
using Edges = std::map<std::uint32_t, std::vector<std::pair<std::size_t, double>>>;

const char* code_of(Hit::Kind k) {
  return k == Hit::Overlap ? "TEXT_OVERLAP" : k == Hit::Edge ? "TEXT_PAST_FRAME" : "TEXT_STRUCK";
}

struct Seen {
  std::vector<char> painted;  // has geometry and a paint of its own, shown or not
  std::vector<char> drawn;    // painted this frame, at any opacity
  std::vector<char> reached;  // and with some of it inside the frame
  std::vector<char> shown;    // by the first node of its line: and with some of that not under a solid shape
  std::vector<std::pair<std::int64_t, std::uint32_t>> cover;  // the first frame it was all covered in, and by what

  explicit Seen(std::size_t nodes)
      : painted(nodes), drawn(nodes), reached(nodes), shown(nodes), cover(nodes, {std::numeric_limits<std::int64_t>::max(), 0}) {}
  void add(const Seen& o) {
    for (std::size_t i = 0; i < painted.size(); ++i)
      painted[i] |= o.painted[i], drawn[i] |= o.drawn[i], reached[i] |= o.reached[i], shown[i] |= o.shown[i],
          cover[i] = std::min(cover[i], o.cover[i]);
  }
};

double alpha_of(const eval::EvaluatedNode& n, bool stroke) {
  if (!n.visible || !eval::opacity_shows(n.opacity)) return 0;
  const double o = std::clamp(n.opacity, 0.0, 1.0);
  if (!stroke) return o * std::clamp(n[P::FillOpacity][0], 0.0, 1.0);
  return eval::stroke_width(n) > 0 ? o * std::clamp(n[P::StrokeOpacity][0], 0.0, 1.0) : 0;
}

// Whether some of `b` may lie in the frame, its edge included.
bool touches(const Box& b, const Box& frame) {
  return b.x1 >= frame.x0 && b.x0 <= frame.x1 && b.y1 >= frame.y0 && b.y0 <= frame.y1;
}

// By node, the first of those that are judged together for being seen: a source line's, a text's by
// itself. Of a grid's lines, or an illustration's parts, some may lie outside, or under the others.
std::vector<std::uint32_t> lines_of(const Elements& e) {
  std::vector<std::uint32_t> out(e.nodes.size());
  std::map<std::pair<std::string, std::uint32_t>, std::uint32_t> first;
  for (std::uint32_t i = 0; i < out.size(); ++i) {
    const S::Provenance* p = e.nodes[i]->provenance();
    out[i] = e.whole[i] >= 0 ? std::uint32_t(e.whole[i])
             : p && p->file() ? first.try_emplace({p->file()->str(), p->line()}, i).first->second : i;
  }
  return out;
}

// What is drawn at `at`, where, and under what. What a line is known to show is not looked at again.
void look(const Elements& e, const std::vector<std::uint32_t>& line, const eval::EvaluatedScene& s, std::int64_t at, const std::vector<std::uint32_t>& order,
          const Box& frame, Ink& ink, Seen& seen) {
  using K = eval::NodeGeometry::Kind;
  std::vector<std::uint32_t> here;  // in the frame, and not known to be shown
  for (std::uint32_t i = 0; i < s.nodes.size(); ++i) {
    const eval::EvaluatedNode& n = s.nodes[i];
    if (n.geometry.kind == K::None || n.bounds.empty() || e.unpainted[i]) continue;
    if (n.geometry.kind == K::Trail && !n.geometry.last) continue;  // nothing traced yet
    const bool on_screen = flat(n);
    const double half = half_stroke(n);
    if (on_screen && !half && !eval::fill_shows(n[P::FillOpacity][0])) continue;
    seen.painted[i] = 1;
    if (!n.visible || !eval::opacity_shows(n.opacity)) continue;
    seen.drawn[i] = 1;
    if (seen.shown[line[i]]) continue;
    // A box of NaNs or without end is not one to call outside.
    if (on_screen && std::isnan(n.bounds.max[0])) seen.reached[i] = seen.shown[line[i]] = 1;
    else if (!on_screen || touches(ink.box(s, i).grown(half), frame)) seen.reached[i] = 1, here.push_back(i);
  }
  if (here.empty()) return;

  struct Cover {
    std::uint32_t node;
    std::size_t at;  // its place in paint order
    Box box;
    std::optional<Outline> made = {};
  };
  std::vector<Cover> covers;
  std::vector<std::size_t> place(s.nodes.size());
  for (std::size_t k = 0; k < order.size(); ++k) {
    const std::uint32_t i = order[k];
    place[i] = k;
    if (e.text[i] >= 0 || !flat(s.nodes[i]) || ink.hiding(s, i) < kSolid) continue;
    if (const Box b = ink.box(s, i); b.width() > 0 && b.height() > 0) covers.push_back({i, k, b});
  }
  // The largest first: a thing under a full-frame sheet and a card is told of the sheet.
  std::stable_sort(covers.begin(), covers.end(), [](const Cover& a, const Cover& b) {
    return a.box.width() * a.box.height() > b.box.width() * b.box.height();
  });
  for (const std::uint32_t i : here) {
    if (seen.shown[line[i]]) continue;
    const bool on_screen = flat(s.nodes[i]);
    const double half = half_stroke(s.nodes[i]);
    const Box whole = on_screen ? ink.box(s, i).grown(half) : frame;  // what is not flat lies under all that is
    const Box part = whole.common(frame);
    std::optional<Outline> own;
    const auto over = std::find_if(covers.begin(), covers.end(), [&](Cover& c) {
      if (c.node == i || (on_screen && c.at < place[i]) || !c.box.holds(part, 1e-6)) return false;
      if (!c.made) c.made = ink.outline(s, c.node);
      if (hides(*c.made, outline_of(part))) return true;
      if (!on_screen || half || !frame.holds(whole)) return false;
      if (!own) own = ink.outline(s, i);
      return hides(*c.made, *own);
    });
    if (over == covers.end()) seen.shown[line[i]] = 1;
    else seen.cover[i] = std::min(seen.cover[i], {at, over->node});
  }
}

// A line drawn on a text to cross it out: over the letters, straight, thin beside them, and hardly
// longer than the text. A ring or a filled shape on some of the letters is not one.
bool struck_out(double width, bool filled, const Box& box, const Outline& shape, const Box& text) {
  if (filled || width > text.height() / 3 || !text.holds(box, text.height() / 4)) return false;
  for (const Contour& c : shape) {
    const Point &a = c.points.front(), &b = c.points.back();
    const double dx = b[0] - a[0], dy = b[1] - a[1], length = std::hypot(dx, dy);
    if (length == 0) return false;
    for (const Point& p : c.points)
      if (std::abs((p[0] - a[0]) * dy - (p[1] - a[1]) * dx) > 0.02 * length * length) return false;
  }
  return !shape.empty();
}

// Of the letter that loses most past the frame's edge, how much, from 0 to 1. The dot of an i is no letter.
double lost(const Outline& letters, const Box& frame) {
  auto size = [](const Contour& c) { return std::max(c.box.width(), c.box.height()); };
  std::vector<double> sizes;
  for (const Contour& c : letters) sizes.push_back(size(c));
  std::nth_element(sizes.begin(), sizes.begin() + std::ptrdiff_t(sizes.size() / 2), sizes.end());
  const double usual = sizes[sizes.size() / 2];
  auto within = [](double a0, double a1, double b0, double b1) {
    return a1 > a0 ? std::clamp((std::min(a1, b1) - std::max(a0, b0)) / (a1 - a0), 0.0, 1.0) : double(a0 >= b0 && a0 <= b1);
  };
  double most = 0;
  for (const Contour& c : letters)
    if (size(c) >= usual / 3)
      most = std::max(most, 1 - within(c.box.x0, c.box.x1, frame.x0, frame.x1) * within(c.box.y0, c.box.y1, frame.y0, frame.y1));
  return most;
}

// The contacts at one instant.
std::vector<Hit> contacts(const Elements& e, const eval::EvaluatedScene& s, const std::vector<std::uint32_t>& order,
                          const Box& frame, Ink& ink, std::size_t instant, Edges& edges,
                          std::set<std::uint32_t>& run_off) {
  struct Text {
    Outline letters;
    Box box, drawn;      // of the letters, and with their strokes
    std::size_t at = 0;  // its place in paint order (its last letter's)
  };
  struct Shape {
    std::uint32_t node;
    std::size_t at;
    bool line, fill;
    double width;  // the stroke's
    Box box;       // the outline is made when something is near
    std::optional<Outline> made = {};
  };
  std::map<std::uint32_t, Text> texts;
  std::vector<Shape> shapes;
  std::set<std::int32_t> running_off;  // axes that go on past the frame themselves
  auto past_edge = [&](const Box& b) { return std::max({frame.x0 - b.x0, b.x1 - frame.x1, frame.y0 - b.y0, b.y1 - frame.y1}); };
  for (std::size_t at = 0; at < order.size(); ++at) {
    const std::uint32_t i = order[at];
    const eval::EvaluatedNode& n = s.nodes[i];
    if (!flat(n)) continue;
    const double fill = alpha_of(n, false), stroke = alpha_of(n, true);
    if (std::max(fill, stroke) < kReadable) continue;
    const Elements::Shape is = e.shape_of(i, s);
    const std::int32_t text = e.text[is.node];
    if (text >= 0 && is.changing) continue;  // on its way: letters of nothing yet
    if (text >= 0) {
      Text& t = texts[std::uint32_t(text)];
      const double half = half_stroke(n);
      for (Contour& c : ink.outline(s, i)) {
        t.box.add(c.box);
        t.drawn.add(c.box.grown(half));
        t.letters.push_back(std::move(c));
      }
      t.at = at;
    } else {
      if (e.grid[i] && e.axes[i] < 0) continue;
      const Box b = ink.box(s, i);
      if (b.empty()) continue;
      if (e.axes[i] >= 0 && past_edge(b) > -kMargin) running_off.insert(e.axes[i]);
      if (!e.grid[i]) shapes.push_back({i, at, stroke >= kReadable, ink.hiding(s, i) >= kOpaque, eval::stroke_width(n), b});
    }
  }
  std::erase_if(texts, [](const auto& t) { return t.second.letters.empty(); });

  auto outline = [&](Shape& g) -> const Outline& {
    if (!g.made) g.made = ink.outline(s, g.node);
    return *g.made;
  };
  // Whether nobody sees what two things do in `region`: it is out of the frame, or an opaque fill
  // painted after place `at` in the order hides it.
  auto unseen = [&](const Box& region, std::size_t at, const Shape* of) {
    return !region.meets(frame) || std::any_of(shapes.begin(), shapes.end(), [&](Shape& p) {
      return p.fill && p.at > at && &p != of && p.box.holds(region, 1e-6) && hides(outline(p), outline_of(region));
    });
  };

  std::vector<Hit> hits;
  for (auto a = texts.begin(); a != texts.end(); ++a) {
    const Text& t = a->second;
    if (!running_off.contains(e.axes[a->first]) || e.names_axis(a->first)) {  // an axis's own numerals run off with it
      const double past = past_edge(t.drawn);
      edges[a->first].emplace_back(instant, t.drawn.meets(frame) ? lost(t.letters, frame) : std::numeric_limits<double>::infinity());
      if (past > -kMargin && !unseen(t.drawn.common(frame), t.at, nullptr)) hits.push_back({a->first, a->first, past, Hit::Edge});
    }
    // A line that goes on past the edge takes what stands along it out of the frame.
    if (!t.drawn.meets(frame) && !run_off.contains(a->first)) {
      const double reach = 2 * t.box.height() + t.box.width() / 2;
      const Point mid{(t.box.x0 + t.box.x1) / 2, (t.box.y0 + t.box.y1) / 2};
      if (std::any_of(shapes.begin(), shapes.end(), [&](Shape& g) {
            return g.line && !g.fill && g.box.grown(g.width / 2).meets(frame) && g.box.grown(reach).holds(Box{mid[0], mid[1], mid[0], mid[1]}) &&
                   passes(outline(g), mid, reach);
          }))
        run_off.insert(a->first);
    }
    for (auto b = std::next(a); b != texts.end(); ++b) {
      const Text& u = b->second;
      if (!t.box.meets(u.box)) continue;
      // The same text drawn over itself reads as one (a copy about to leave).
      const double shift = std::abs(t.box.x0 - u.box.x0) + std::abs(t.box.y0 - u.box.y0) +
                           std::abs(t.box.x1 - u.box.x1) + std::abs(t.box.y1 - u.box.y1);
      if (shift < 1e-3 && t.letters.size() == u.letters.size() && e.name(a->first) == e.name(b->first)) continue;
      double deepest = 0;
      for (const Contour& p : t.letters)
        for (const Contour& q : u.letters) {
          if (!p.box.meets(q.box)) continue;
          const double w = (std::min(p.box.x1, q.box.x1) - std::max(p.box.x0, q.box.x0)) / std::min(p.box.width(), q.box.width());
          const double h = (std::min(p.box.y1, q.box.y1) - std::max(p.box.y0, q.box.y0)) / std::min(p.box.height(), q.box.height());
          if (std::min(w, h) > std::max(kOverlap, deepest) && ink_meets(p, t.letters, q, u.letters) &&
              !unseen(p.box.common(q.box), std::min(t.at, u.at), nullptr))
            deepest = std::min(w, h);
        }
      // Told of the one painted later: it came onto a place already taken.
      if (deepest > 0)
        t.at > u.at ? hits.push_back({a->first, b->first, deepest, Hit::Overlap})
                    : hits.push_back({b->first, a->first, deepest, Hit::Overlap});
    }
    for (Shape& g : shapes) {
      const double half = g.line ? g.width / 2 : 0;
      const Box b = g.box.grown(half);
      if (b.x1 < t.box.x0 || b.x0 > t.box.x1 || b.y1 < t.box.y0 || b.y0 > t.box.y1) continue;
      if (e.axes[a->first] >= 0 && e.axes[a->first] == e.axes[g.node]) continue;  // an axis and its numerals
      const bool above = g.at > t.at;
      if (!g.line && !(above && g.fill)) continue;
      const Outline& shape = outline(g);
      if (above && struck_out(g.width, g.fill, g.box, shape, t.box)) continue;
      if (g.line) {
        std::size_t struck = 0;
        for (const Contour& letter : t.letters)
          struck += std::any_of(shape.begin(), shape.end(), [&](const Contour& c) { return strikes(c, half, letter, t.letters); }) &&
                    !unseen(letter.box.common(b), std::min(t.at, g.at), &g);
        if (struck) {
          hits.push_back({a->first, g.node, double(struck), Hit::Struck});
          continue;
        }
      }
      // All of it hidden is a cover drawn on purpose, or a matter for the eye.
      if (!above || !g.fill || hides(shape, t.letters)) continue;
      std::size_t hidden = 0;
      bool all = true;
      for (const Contour& letter : t.letters) {
        if (!letter.box.meets(frame)) continue;  // neither hidden nor left to see
        if (!letter.box.meets(g.box)) {
          all = false;
          continue;
        }
        std::vector<Point> spots = ink_points(letter, t.letters);
        std::erase_if(spots, [&](const Point& p) { return p[0] < frame.x0 || p[0] > frame.x1 || p[1] < frame.y0 || p[1] > frame.y1; });
        if (spots.empty()) continue;
        const auto under = std::size_t(std::count_if(spots.begin(), spots.end(), [&](const Point& p) { return inside(shape, p); }));
        all = all && under == spots.size();
        hidden += under && double(under) >= kHidden * double(spots.size()) && !unseen(letter.box.common(g.box), g.at, &g);
      }
      if (hidden && !all) hits.push_back({a->first, g.node, double(hidden), Hit::Covered});
    }
  }
  return hits;
}

// ---------------------------------------------------------------- the sweep

// One thread's share of the sweep, so what is kept grows with the pairs that meet and not with time.
struct Worker {
  Ink ink;
  Seen seen;
  Contacts lasting;
  Edges edges;
  std::set<std::uint32_t> run_off;  // texts seen outside the frame along a line that goes on there
};

std::string seconds(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%.1f s", v);
  return b;
}

// Curves whose sampling ran out of its limits, at every frame: a film's own words for them, before it is made.
class Unresolved {
 public:
  explicit Unresolved(const Elements& e, const S::Composition& c) : e_(e), box_read_(e.nodes.size()) {
    auto mark = [&](auto&& self, std::uint32_t i) -> void {
      if (std::exchange(box_read_[i], 1)) return;
      for (const std::uint32_t x : e_.children[i]) self(self, x);
    };
    if (c.reads())
      for (const S::Read* r : *c.reads())
        if (r->channel() == S::ReadChannel::AnchorBox || r->channel() == S::ReadChannel::PointsBox) mark(mark, r->node());
  }

  void look(std::int64_t frame, const eval::EvaluatedScene& s) {
    for (std::uint32_t i = 0; i < s.nodes.size(); ++i) {
      const eval::EvaluatedNode& n = s.nodes[i];
      if (n.geometry.kind != eval::NodeGeometry::Kind::Path || !n.geometry.path || n.geometry.path->complete) continue;
      const eval::EvaluatedPath& path = *n.geometry.path;
      const bool drawn = n.visible && eval::opacity_shows(n.opacity) &&
                         (eval::fill_shows(n[P::FillOpacity][0]) || eval::stroke_shows(eval::stroke_width(n), n[P::StrokeOpacity][0]));
      if (!drawn && !box_read_[i]) continue;
      const std::lock_guard lock(mutex_);
      if (path.drawable()) (drawn ? drawn_ : read_).add(frame, i, path.loose);
      else if (drawn) refused_[i].try_emplace(frame, eval::IncompleteDraw::of(i, s.time, path));
    }
  }

  void report(const S::Composition& c, const eval::FrameGrid& grid, ir::Diagnostics& diagnostics) const {
    for (const auto& [node, frames] : refused_) {  // the first frame of each: the film ends at it
      const auto& [frame, draw] = *frames.begin();
      eval::settle_incomplete({&draw, 1}, frame, c, grid, diagnostics);
    }
    drawn_.report(c, grid, diagnostics);
    read_.report(c, grid, diagnostics, "It is not drawn there, but its box is read, which is as far from the curve's own.");
  }

 private:
  const Elements& e_;
  std::vector<char> box_read_;  // by node: its box is part of one that something reads
  std::mutex mutex_;
  eval::LooseCurves drawn_, read_;
  std::map<std::uint32_t, std::map<std::int64_t, eval::IncompleteDraw>> refused_;
};

// In a narrated scene, where the picture stands still and nobody speaks. What a shader of the scene's own
// draws may move meanwhile: the silence is told all the same, and that. The hold the film closes on is meant. Told of the action before it, whose line, or the wait after it, is where to change it.
void dead_air(const ir::Container& package, const eval::SceneEvaluator& evaluator, ir::Diagnostics& diagnostics) {
  const S::ScenePackage& pkg = *package.package();
  const eval::FrameGrid& grid = evaluator.grid();
  const Speech speech(pkg, [&](std::int64_t frame) { return grid.frame_start(frame); });
  if (speech.clips.empty()) return;
  std::vector<std::pair<std::int64_t, std::int64_t>> busy;  // Flicks
  for (const Speech::Clip& c : speech.clips) {
    if (c.words.empty()) busy.emplace_back(c.start, c.end);  // no telling when it speaks
    for (const Speech::Word& w : c.words) busy.emplace_back(w.t0, w.t1);
  }
  const S::Composition& c = *pkg.composition();
  const auto& solved = *pkg.baked()->solved();  // a narrated package has it: Speech read it
  if (c.generated())  // a video plays: no node of the scene shows it
    for (const S::GeneratedClip* g : *c.generated())
      busy.emplace_back(grid.frame_start(solved.Get(g->interval())->start()), grid.frame_start(solved.Get(g->interval())->end()));
  const std::int64_t end = grid.frame_start(evaluator.duration());
  busy.emplace_back(end, end);
  std::sort(busy.begin(), busy.end());

  auto report = [&](std::int64_t from, std::int64_t to, bool shaders) {
    if (eval::FrameGrid::seconds(to - from) < kDeadAir || to >= end) return;
    const S::Clip* before = nullptr;
    const S::Track* on = nullptr;
    const std::int64_t first = grid.frame_at(from), last = grid.frame_at(to - 1);
    std::int64_t latest = -1;  // before the last frame: a change that starts there shows from the next one
    if (c.tracks())
      for (const S::Track* t : *c.tracks())
        if (t->clips())
          for (const S::Clip* k : *t->clips())
            if (const std::int64_t e = solved.Get(k->interval())->end(); e < last && e > latest) latest = e, before = k, on = t;
    ir::Diagnostic& d = diagnostics.add(*ir::find_diagnostic_code("DEAD_AIR"),
                                        std::string(shaders ? "no word is spoken and nothing changes but what a shader draws for "
                                                            : "nothing on screen changes and no word is spoken for ") + seconds(eval::FrameGrid::seconds(to - from)) +
                                            " (frames " + std::to_string(first) + " to " + std::to_string(last) + ")" + speech.around(from, to));
    d.time_start = from, d.time_end = to;
    d.measured = eval::FrameGrid::seconds(to - from), d.threshold = kDeadAir;
    if (!before) return;
    d.node_id = c.nodes()->Get(on->node())->id();
    const S::Interval* v = c.timing()->intervals()->Get(before->interval());
    if (const S::Provenance* p = v->provenance() ? v->provenance() : before->provenance()) {
      d.file = p->file() ? p->file()->str() : "";
      d.line = p->line();
    }
  };
  // The picture is looked at only in a silence long enough to matter.
  std::int64_t from = 0;
  for (const auto& [a, b] : busy) {
    if (const std::int64_t to = std::min(a, end); eval::FrameGrid::seconds(to - from) >= kDeadAir)
      for (const Stretch& s : stills(package, evaluator, {grid.frame_at(from), grid.frame_at(to - 1)}, kDeadAir))
        report(std::max(from, grid.frame_start(s.first)), std::min(to, grid.frame_start(s.last + 1)), s.shaders);
    from = std::max(from, b);
  }
}

}  // namespace

void lint(const ir::Container& package, const eval::SceneEvaluator& evaluator, ir::Diagnostics& diagnostics) {
  const S::Composition* c = package.package()->composition();
  if (!c || !c->nodes() || !c->nodes()->size() || !c->frame_size() || evaluator.duration() <= 0) return;
  const eval::FrameGrid& grid = evaluator.grid();
  const Elements e(*package.package(), grid);
  const std::int64_t frames = evaluator.duration();
  Box frame;
  frame.add(-c->frame_size()->x() / 2, -c->frame_size()->y() / 2);
  frame.add(c->frame_size()->x() / 2, c->frame_size()->y() / 2);

  auto report = [&](const char* code, std::uint32_t node, std::string message, std::int64_t first,
                    std::int64_t last) -> ir::Diagnostic& {
    ir::Diagnostic& d = diagnostics.add(*ir::find_diagnostic_code(code), std::move(message));
    d.node_id = e.nodes[node]->id();
    if (const S::Provenance* p = e.nodes[node]->provenance()) {
      d.file = p->file() ? p->file()->str() : "";
      d.line = p->line();
    }
    d.time_start = grid.frame_start(first);
    d.time_end = grid.frame_start(last + 1);
    return d;
  };

  // -- contacts, at instants a tenth of a second apart ---------------------------------------
  const Instants instants(grid, frames);
  const std::vector<std::uint32_t> line = lines_of(e);
  std::list<Worker> workers;
  std::mutex mutex;
  auto worker = [&] {
    const std::lock_guard lock(mutex);
    return &workers.emplace_back(Ink(evaluator, *c), Seen(e.nodes.size()), Contacts(), Edges(), std::set<std::uint32_t>());
  };
  in_parallel(instants.count(), worker, [&](std::size_t k, Worker* w) {
    const std::int64_t first = instants.frame(k), last = std::min(frames, instants.frame(k + 1)) - 1;
    const eval::EvaluatedScene s = seen_at(evaluator, *c, grid.frame_start(first));
    const std::vector<std::uint32_t> order = paint_order(e.children, e.roots, e.ordered, s);
    for (const Hit& h : contacts(e, s, order, frame, w->ink, k, w->edges, w->run_off))
      w->lasting[{code_of(h.kind), std::min(h.text, h.other), std::max(h.text, h.other)}].add({first, last, 1, h});
    look(e, line, s, first, order, frame, w->ink, w->seen);
  });
  Contacts lasting;
  Edges edges;
  std::set<std::uint32_t> run_off;
  Seen seen(e.nodes.size());
  for (const Worker& w : workers) {
    run_off.insert(w.run_off.begin(), w.run_off.end());
    for (const auto& [text, at] : w.edges) edges[text].insert(edges[text].end(), at.begin(), at.end());
    for (const auto& [key, l] : w.lasting) lasting[key].add(l);
    seen.add(w.seen);
  }

  // Past the edge for less than that is a text sliding in or out, or fading as it goes, unless it
  // comes from inside the frame and goes back, and more than half of a letter is lost: a label that
  // follows something too close to the edge.
  for (auto& [text, at] : edges) {
    const auto told = lasting.find({code_of(Hit::Edge), text, text});
    if (told == lasting.end() || told->second.samples >= instants.in(kLasts)) continue;
    std::sort(at.begin(), at.end());
    std::size_t dips = 0;
    for (std::size_t k = 0, end; k < at.size(); k = end) {
      end = k + 1;
      if (at[k].second <= 0 || std::isinf(at[k].second)) continue;
      double deepest = at[k].second;
      while (end < at.size() && at[end].second > 0 && !std::isinf(at[end].second) && at[end].first == at[end - 1].first + 1)
        deepest = std::max(deepest, at[end++].second);
      const bool from_inside = k > 0 && at[k - 1].first + 1 == at[k].first && at[k - 1].second <= 0;
      const bool back = end < at.size() && at[end - 1].first + 1 == at[end].first && at[end].second <= 0;
      if (from_inside && back && deepest > 0.5) dips += end - k;
    }
    if (dips >= instants.in(kDips)) told->second.enough = true;
  }

  for (const auto& [key, l] : lasting) {
    if (!l.enough && l.samples < instants.in(kLasts)) continue;
    const auto& [text, other, measured, kind] = l.hit;
    const double held = double(l.samples) * instants.seconds;
    const std::string when = " for " + seconds(held) + " (frames " + std::to_string(l.first) + " to " + std::to_string(l.last) + ")";
    const std::string what = e.name(other) + (e.where(other).empty() ? "" : " (" + e.where(other) + ")");
    char b[96];
    if (kind == Hit::Edge) {
      std::snprintf(b, sizeof b, measured > 0 ? " runs %.2f units past the frame's edge" : " comes within %.2f units of the frame's edge",
                    std::abs(measured));
      ir::Diagnostic& d = report(code_of(kind), text, e.name(text) + b + when, l.first, l.last);
      d.measured = measured;
      d.threshold = -kMargin;
    } else if (kind == Hit::Overlap) {
      ir::Diagnostic& d = report(code_of(kind), text, e.name(text) + " is printed over " + what + when, l.first, l.last);
      d.measured = measured;
      d.threshold = kOverlap;
    } else {
      report(code_of(kind), text,
             what + (kind == Hit::Struck ? " runs through " : " is painted over ") + std::to_string(int(measured)) +
                 " letter outline(s) of " + e.name(text) + when,
             l.first, l.last);
    }
  }

  // -- jumps ------------------------------------------------------------------------------------
  // One for a source line, with every frame it happens at: what a line makes jumps for one reason.
  struct Again {
    double far = 0;
    std::int64_t worst = 0;
    std::set<std::uint32_t> nodes;
    std::set<std::int64_t> frames;
  };
  std::map<std::pair<std::string, std::uint32_t>, Again> by_place;  // -> a line, or a node without one
  Unresolved unresolved(e, *c);
  const std::vector<Jump> jumped =
      jumps(e, *c, evaluator, frame, [&](std::int64_t f, const eval::EvaluatedScene& s) { unresolved.look(f, s); });
  unresolved.report(*c, grid, diagnostics);
  for (const Jump& j : jumped) {
    const std::string line = e.where(j.nodes.front());
    Again& a = by_place[{line, line.empty() ? j.nodes.front() : 0}];
    if (j.far > a.far) a.far = j.far, a.worst = j.at;
    a.nodes.insert(j.nodes.begin(), j.nodes.end()), a.frames.insert(j.at);
  }
  for (const auto& [place, a] : by_place) {
    const std::uint32_t node = *a.nodes.begin();
    const std::int64_t first = *a.frames.begin(), last = *a.frames.rbegin();
    char b[96];
    std::snprintf(b, sizeof b, " %.2f units from frame %lld to the next, with no motion between", a.far, static_cast<long long>(a.worst - 1));
    ir::Diagnostic& d = report("JUMPS", node,
                               e.name(node) + (a.nodes.size() > 1 ? " and " + std::to_string(a.nodes.size() - 1) + " more jump" : " jumps") + b +
                                   (a.frames.size() > 1 ? "; so at " + std::to_string(a.frames.size()) + " frames, " + std::to_string(first - 1) +
                                                              " to " + std::to_string(last - 1) : ""),
                               first - 1, last);
    d.measured = a.far, d.threshold = least_jump(frame);
  }

  dead_air(package, evaluator, diagnostics);

  // -- solids that go through each other ---------------------------------------------------------
  // One for two things: copies of one Copies and parts of one group are one, and so is what one line makes, if it calls them
  // the same but for a number.
  const auto thing = [&](std::uint32_t i) {
    std::uint32_t up = i;
    for (std::int32_t p = std::int32_t(i); p >= 0; p = e.nodes[std::uint32_t(p)]->parent())
      if (e.nodes[std::uint32_t(p)]->kind_type() == S::NodeKind::Copies) up = std::uint32_t(p);
    if (up == i && e.nodes[i]->parent() >= 0 && e.nodes[std::uint32_t(e.nodes[i]->parent())]->parent() >= 0) up = std::uint32_t(e.nodes[i]->parent());
    const std::string line = e.where(up);
    std::string called = e.name(up);
    std::erase_if(called, [](char c) { return c >= '0' && c <= '9'; });
    return std::pair(line + " " + called, line.empty() ? up : 0u);
  };
  std::map<std::pair<std::pair<std::string, std::uint32_t>, std::pair<std::string, std::uint32_t>>, std::vector<Through>> together;
  std::vector<const std::vector<Through>*> worst_first;
  for (const Through& t : through(package, evaluator)) {
    const auto [at, fresh] = together.try_emplace(std::minmax(thing(t.a.node), thing(t.b.node)));
    at->second.push_back(t);
    if (fresh) worst_first.push_back(&at->second);
  }
  const auto solid = [&](const SolidKey& k) {
    std::uint32_t copies = k.node;
    for (std::int32_t p = std::int32_t(k.node); p >= 0; p = e.nodes[std::uint32_t(p)]->parent())
      if (e.nodes[std::uint32_t(p)]->kind_type() == S::NodeKind::Copies) copies = std::uint32_t(p);
    const auto at = [&](std::uint32_t i) { return e.name(i) + (e.where(i).empty() ? "" : " (" + e.where(i) + ")"); };
    if (k.row != SolidKey::kNoRow) return "copy " + std::to_string(k.row) + " of " + at(copies);
    const std::int32_t up = e.nodes[k.node]->parent();
    const bool grouped = up >= 0 && e.nodes[std::uint32_t(up)]->parent() >= 0 && e.where(std::uint32_t(up)) != e.where(k.node);
    return at(k.node) + (grouped ? " of " + at(std::uint32_t(up)) : "");
  };
  for (const std::vector<Through>* pairs : worst_first) {
    const Through& t = pairs->front();
    char b[256];
    const double aspect = double(c->frame_size()->x()) / double(c->frame_size()->y());
    std::snprintf(b, sizeof b, " from frame %lld to %lld, worst at frame %lld (%.2f s): they meet along %.0f %% of the picture's height, %.0f %% deep, "
                               "%.0f %% of the way across the picture and %.0f %% down",
                  static_cast<long long>(t.first), static_cast<long long>(t.last), static_cast<long long>(t.worst),
                  eval::FrameGrid::seconds(grid.frame_start(t.worst)), 100 * t.line, 100 * t.deep, 100 * (t.x / aspect + .5), 100 * (.5 - t.y));
    std::string more;
    if (pairs->size() > 1) {
      std::int64_t first = t.first, last = t.last;
      for (const Through& o : *pairs) first = std::min(first, o.first), last = std::max(last, o.last);
      more = (pairs->size() == 2 ? std::string("; so does 1 more pair") : "; so do " + std::to_string(pairs->size() - 1) + " more pairs") +
             " of theirs, frames " + std::to_string(first) + " to " + std::to_string(last);
    }
    const std::string one = solid(t.a), other = solid(t.b);
    ir::Diagnostic& d = report("GOES_THROUGH", t.a.node, one + " goes through " + (one == other ? "another " : "") + other + b + more, t.first, t.last);
    d.measured = t.line, d.threshold = kThroughLine;
  }

  // -- never seen -------------------------------------------------------------------------------
  struct Line {
    std::uint32_t first = 0;  // with ink
    std::size_t count = 0;
    bool painted = false, drawn = false, reached = false, helper = false;
    std::pair<std::int64_t, std::uint32_t> cover{std::numeric_limits<std::int64_t>::max(), 0};
  };
  // The drawing under a point of light is what stands for it in a scene without a camera, and is drawn in no other.
  const bool deep = std::any_of(e.nodes.begin(), e.nodes.end(), [](const S::Node* n) { return n->kind_type() == S::NodeKind::Camera; });
  auto stands_in = [&](const S::Node& n) {
    const S::Density* of = deep && n.parent() >= 0 ? e.nodes[std::size_t(n.parent())]->kind_as_Density() : nullptr;
    return of && of->kind() == S::DensityKind::Point;
  };
  auto by_line = [&] {
    std::map<std::uint32_t, Line> lines;  // by the first node of each
    for (std::uint32_t i = 0; i < e.nodes.size(); ++i) {
      const S::Node& n = *e.nodes[i];
      const bool has_ink = n.kind_type() == S::NodeKind::Path2D || n.kind_type() == S::NodeKind::Glyph ||
                           n.kind_type() == S::NodeKind::Text || n.kind_type() == S::NodeKind::Equation ||
                           n.kind_type() == S::NodeKind::Surface;
      if (!has_ink || seen.shown[line[i]] || stands_in(n)) continue;
      Line& l = lines[line[i]];
      if (!l.count) l.first = e.whole[i] >= 0 ? line[i] : i;
      l.count = e.whole[i] >= 0 ? 1 : l.count + 1;
      l.painted |= seen.painted[i] != 0;
      l.drawn |= seen.drawn[i] != 0;
      l.reached |= seen.reached[i] != 0;
      l.cover = std::min(l.cover, seen.cover[i]);
      l.helper |= e.helper[i] || (e.whole[i] >= 0 && e.helper[std::uint32_t(e.whole[i])]);  // a number is read by its group
    }
    std::erase_if(lines, [](const auto& l) { return !l.second.painted || (l.second.helper && !l.second.drawn); });
    return lines;
  };
  auto unseen = by_line();
  if (unseen.empty()) return;
  // The frames between: something may show for less than a tenth of a second. Paint that exists only
  // there, on an element that never reaches the frame, is not looked for: no instant had it painted.
  Seen so_far = seen;
  for (const std::uint32_t l : line) so_far.shown[l] |= !unseen.contains(l);
  workers.clear();
  in_parallel(std::size_t(frames), [&] {
    Worker* w = worker();
    w->seen = so_far;  // only what is in question is looked at
    return w;
  }, [&](std::size_t f, Worker* w) {
    const auto at = std::int64_t(f);
    if (instants.look_at(at)) return;
    const eval::EvaluatedScene s = seen_at(evaluator, *c, grid.frame_start(at));
    look(e, line, s, at, paint_order(e.children, e.roots, e.ordered, s), frame, w->ink, w->seen);
  });
  for (const Worker& w : workers) seen.add(w.seen);
  unseen = by_line();
  // Numbers along a line that runs out of the frame: those outside are no loss where one line of the
  // script writes them all in one group, and three or more of them are seen. A table's are.
  auto number = [&](std::uint32_t i) {
    std::string words = e.words(i);
    std::erase_if(words, [](char x) { return x == '$' || x == ' ' || x == '{' || x == '}'; });
    if (words.starts_with('-') || words.starts_with('+')) words.erase(0, 1);
    return !words.empty() && words.find_first_not_of("0123456789.") == std::string::npos && words.find_first_of("0123456789") != std::string::npos;
  };
  std::map<std::tuple<std::string, std::int32_t>, std::set<std::uint32_t>> numbered;  // seen, by line and group
  auto series = [&](std::uint32_t i) { return std::tuple(e.where(i), e.nodes[i]->parent()); };
  auto in_table = [&](std::int32_t i) {
    for (; i >= 0; i = e.nodes[std::uint32_t(i)]->parent()) {
      const S::NodeKind kind = e.nodes[std::uint32_t(i)]->kind_type();
      const std::string_view type = e.type_of(i);
      if (kind == S::NodeKind::FlexContainer || kind == S::NodeKind::GridContainer || type.ends_with("Table") || type.ends_with("Matrix"))
        return true;
    }
    return false;
  };
  for (std::uint32_t i = 0; i < e.nodes.size(); ++i)
    if (e.text[i] == std::int32_t(i) && seen.shown[line[i]] && number(i)) numbered[series(i)].insert(i);
  // A text never drawn whose words another text shows is there to hold a place in a layout.
  std::set<std::string> read;
  for (std::uint32_t i = 0; i < e.nodes.size(); ++i)
    if (e.text[i] >= 0 && seen.drawn[i]) read.insert(e.words(std::uint32_t(e.text[i])));
  std::map<std::pair<std::string, std::uint32_t>, std::vector<std::pair<std::uint32_t, const Line*>>> covered;  // -> a cover's line
  for (const auto& [_, l] : unseen) {
    const std::uint32_t first = l.first;
    if (l.reached) {
      const std::string place = e.where(l.cover.second);
      covered[{place, place.empty() ? l.cover.second : 0}].emplace_back(first, &l);
      continue;
    }
    if (const std::string words = e.words(first); !l.drawn && !words.empty() && read.contains(words)) continue;
    if (run_off.contains(first) && number(first) && !in_table(std::int32_t(first))) {
      const auto row = numbered.find(series(first));
      if (row != numbered.end() && row->second.size() >= 3) continue;
    }
    const std::string many = l.count > 1 ? " and " + std::to_string(l.count - 1) + " more from this line" : "";
    report(l.drawn ? "OFF_FRAME" : "NEVER_SHOWN", first,
           e.name(first) + many + (l.drawn ? ": outside the frame whenever drawn" : ": drawn in no frame"), 0, frames - 1);
  }
  // Told of the cover, once for all it hides: that is what lies in the wrong place.
  for (auto& [place, what] : covered) {
    std::sort(what.begin(), what.end());
    std::uint32_t cover = what[0].second->cover.second;
    std::string named;
    std::size_t rest = 0;
    for (std::size_t k = 0; k < what.size(); ++k) {
      const auto& [first, l] = what[k];
      cover = std::min(cover, l->cover.second);
      rest += l->count - (k < 3);
      if (k < 3) named += (k ? ", " : "") + e.name(first) + (e.where(first).empty() ? "" : " (" + e.where(first) + ")");
    }
    report("COVERED", cover, e.name(cover) + " hides " + named + (rest ? " and " + std::to_string(rest) + " more" : "") +
                                 " in every frame they are in: nobody sees them", 0, frames - 1);
  }
}

}  // namespace palladion::daemon::lint
