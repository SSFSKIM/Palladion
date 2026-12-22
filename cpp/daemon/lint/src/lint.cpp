#include "palladion/daemon/lint/lint.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <set>
#include <string_view>
#include <tuple>

#include "ink.h"
#include "sweep.h"

namespace palladion::daemon::lint {

namespace S = palladion::schema;
using P = S::PropertyId;

namespace {

// ---------------------------------------------------------------- thresholds

constexpr double kLasts = 1.0;      // a contact on screen this long in all is one a viewer sees
constexpr double kReadable = 0.5;   // below this opacity a text or a line is arriving or leaving
constexpr double kOpaque = 0.8;     // a fill at least this opaque hides what is under it
constexpr double kMargin = 0.01;    // frame units, a pixel at 1080p: ink that close is cut by the last row
constexpr double kOverlap = 0.15;   // of the smaller letter's box, on both axes: letters that touch are not this

// ---------------------------------------------------------------- the scene's elements

bool one_of(std::string_view name, std::initializer_list<std::string_view> names) {
  return std::find(names.begin(), names.end(), name) != names.end();
}

// What of the package the checks need, by node index.
struct Elements {
  const flatbuffers::Vector<flatbuffers::Offset<S::Node>>& nodes;
  std::vector<std::vector<std::uint32_t>> children;
  std::vector<std::uint32_t> roots;
  std::vector<std::int32_t> text;  // the text a node is ink of (its own index for a whole one), or -1
  std::vector<std::int32_t> axes;  // the outermost axes or number line it belongs to, or -1
  std::vector<char> grid;          // a line of a plane's grid
  std::vector<char> into_text;     // a morph that ends as part of a text
  std::vector<char> helper;        // may be there only to be read, morphed or avoided: hidden, it is not missed (off the frame, it is)

  explicit Elements(const S::Composition& c) : nodes(*c.nodes()) {
    const std::uint32_t n = nodes.size();
    children.resize(n);
    text.assign(n, -1);
    axes.assign(n, -1);
    grid.assign(n, 0);
    into_text.assign(n, 0);
    helper.assign(n, 0);
    for (std::uint32_t i = 0; i < n; ++i) {
      const S::Node& x = *nodes[i];
      const std::int32_t up = x.parent();
      up < 0 ? roots.push_back(i) : children[std::size_t(up)].push_back(i);
      const std::string_view type = x.type_name() ? x.type_name()->string_view() : "";
      if (up >= 0) text[i] = text[std::size_t(up)], axes[i] = axes[std::size_t(up)];
      // A number is a group of digits, a paragraph a group of lines: the outermost is the text.
      if (text[i] < 0 && (x.kind_type() == S::NodeKind::Text || x.kind_type() == S::NodeKind::Equation ||
                          one_of(type, {"DecimalNumber", "Integer", "Variable", "Paragraph", "MathTex", "Tex", "Text"})))
        text[i] = std::int32_t(i);
      const bool line = one_of(type, {"NumberLine", "UnitInterval"});
      if (axes[i] < 0 && (line || one_of(type, {"Axes", "ThreeDAxes", "NumberPlane", "ComplexPlane", "PolarPlane"})))
        axes[i] = std::int32_t(i);
      if (const auto* path = x.kind_as_Path2D())
        if (const auto* lattice = path->source_as_LatticeLines()) grid[i] = lattice->part() == S::LatticePart::Grid;
      if (up >= 0 && !line && one_of(type_of(up), {"NumberPlane", "ComplexPlane", "PolarPlane"})) grid[i] = 1;
    }
    auto help = [&](std::uint32_t i) {
      if (i < n) helper[i] = 1;
    };
    // A read of the camera's view group says nothing of what is in it.
    if (const auto* reads = c.reads())
      for (const S::Read* r : *reads)
        if (r->node() != c.view_group()) help(r->node());
    for (std::uint32_t i = 0; i < n; ++i) {
      if (const auto* path = nodes[i]->kind_as_Path2D())
        if (const auto* m = path->source_as_Morph()) {
          help(i), help(m->source()), help(m->target());
          // What a transform into a text draws, and goes on drawing after it, is that text.
          if (m->target() < n && text[m->target()] >= 0) text[i] = text[m->target()], into_text[i] = 1;
        }
      if (const auto* a = nodes[i]->avoid(); a && a->obstacles())
        for (std::uint32_t o : *a->obstacles()) help(o);
    }
    for (std::uint32_t i = 0; i < n; ++i)  // parents come first
      if (nodes[i]->parent() >= 0 && helper[std::size_t(nodes[i]->parent())]) helper[i] = 1;
  }

  std::string_view type_of(std::int32_t i) const {
    const auto* t = nodes[std::uint32_t(i)]->type_name();
    return t ? t->string_view() : std::string_view("element");
  }

  // `MathTex "x^2 + 1" (key equation)`: a script makes its labels in a helper, so the line alone
  // does not say which one.
  std::string name(std::uint32_t i) const {
    std::string out(type_of(std::int32_t(i)));
    std::string words;
    if (const auto* t = nodes[i]->kind_as_Text(); t && t->source()) words = t->source()->str();
    if (const auto* e = nodes[i]->kind_as_Equation(); e && e->source()) words = e->source()->str();
    for (std::uint32_t g : children[i])  // a live number's source holds every digit it may show
      if (const auto* glyph = nodes[g]->kind_as_Glyph(); glyph && glyph->alternates() && glyph->alternates()->size()) words.clear();
    std::replace(words.begin(), words.end(), '\n', ' ');
    constexpr std::size_t kWords = 48;
    if (words.size() > kWords) {
      std::size_t end = kWords;
      while (end > 0 && (static_cast<unsigned char>(words[end]) & 0xC0) == 0x80) --end;  // not inside a character
      words = words.substr(0, end) + "...";
    }
    if (!words.empty()) out += " \"" + words + "\"";
    if (const auto* k = nodes[i]->key()) out += words.empty() ? " \"" + k->str() + "\"" : " (key " + k->str() + ")";
    return out;
  }
  std::string where(std::uint32_t i) const {
    const S::Provenance* p = nodes[i]->provenance();
    if (!p || !p->file()) return "";
    const std::string file = p->file()->str();
    return file.substr(file.find_last_of('/') + 1) + ":" + std::to_string(p->line());
  }
};

// ---------------------------------------------------------------- one instant

struct Hit {
  std::uint32_t text, other;
  double measured;
  enum Kind : std::uint8_t { Overlap, Struck, Covered, Edge } kind;
};

struct Seen {
  std::vector<char> painted;  // has geometry and a paint of its own, shown or not
  std::vector<char> drawn;    // painted this frame, at any opacity
  std::vector<char> reached;  // and with some of it inside the frame
};

double alpha_of(const eval::EvaluatedNode& n, bool stroke) {
  if (!n.visible || !eval::opacity_shows(n.opacity)) return 0;
  const double o = std::clamp(n.opacity, 0.0, 1.0);
  if (!stroke) return o * std::clamp(n[P::FillOpacity][0], 0.0, 1.0);
  return eval::stroke_width(n) > 0 ? o * std::clamp(n[P::StrokeOpacity][0], 0.0, 1.0) : 0;
}

// Whether some of the node may be painted inside the frame: its box, grown by its stroke's half width.
bool in_frame(const eval::EvaluatedNode& n, const Box& frame) {
  const double r = std::max(0.0, eval::stroke_width(n)) / 2;
  const eval::Bounds& b = n.bounds;
  return b.max[0] + r >= frame.x0 && b.min[0] - r <= frame.x1 && b.max[1] + r >= frame.y0 && b.min[1] - r <= frame.y1;
}

void look(const eval::EvaluatedScene& s, const Box& frame, Seen& seen) {
  using K = eval::NodeGeometry::Kind;
  for (std::uint32_t i = 0; i < s.nodes.size(); ++i) {
    const eval::EvaluatedNode& n = s.nodes[i];
    if (n.geometry.kind == K::None || n.bounds.empty()) continue;
    const bool on_screen = flat(n);
    if (on_screen && !eval::fill_shows(n[P::FillOpacity][0]) &&
        !eval::stroke_shows(eval::stroke_width(n), n[P::StrokeOpacity][0]))
      continue;
    seen.painted[i] = 1;
    if (!n.visible || !eval::opacity_shows(n.opacity)) continue;
    seen.drawn[i] = 1;
    // A box of NaNs or without end is not one to call outside.
    if (!on_screen || in_frame(n, frame) || std::isnan(n.bounds.max[0])) seen.reached[i] = 1;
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

// The contacts at one instant.
std::vector<Hit> contacts(const Elements& e, const eval::EvaluatedScene& s, const Box& frame, Ink& ink) {
  const std::vector<std::uint32_t> order = paint_order(e.children, e.roots, s);

  struct Text {
    Outline letters;
    Box box;
    std::size_t at = 0;  // its place in paint order (its last letter's)
  };
  struct Shape {
    std::uint32_t node;
    std::size_t at;
    bool line, fill;
    double width;  // the stroke's
    Box box;  // from the node's bounds; the outline is made when a text is near
  };
  std::map<std::uint32_t, Text> texts;
  std::vector<Shape> shapes;
  for (std::size_t at = 0; at < order.size(); ++at) {
    const std::uint32_t i = order[at];
    const eval::EvaluatedNode& n = s.nodes[i];
    if (!flat(n) || n.bounds.empty()) continue;
    const double fill = alpha_of(n, false), stroke = alpha_of(n, true);
    if (std::max(fill, stroke) < kReadable) continue;
    if (e.into_text[i] && n[P::MorphProgress][0] < 1) continue;  // on its way: letters of nothing yet
    if (e.text[i] >= 0) {
      Text& t = texts[std::uint32_t(e.text[i])];
      for (Contour& c : ink.outline(n)) {
        t.box.add(c.box);
        t.letters.push_back(std::move(c));
      }
      t.at = at;
    } else if (!e.grid[i]) {
      Box b;
      b.add(n.bounds.min[0], n.bounds.min[1]);
      b.add(n.bounds.max[0], n.bounds.max[1]);
      shapes.push_back({i, at, stroke >= kReadable, fill >= kOpaque, eval::stroke_width(n), b});
    }
  }
  std::erase_if(texts, [](const auto& t) { return t.second.letters.empty(); });

  std::vector<Hit> hits;
  for (auto a = texts.begin(); a != texts.end(); ++a) {
    const Text& t = a->second;
    if (e.axes[a->first] < 0) {  // an axis's own numerals run off with it
      const double past = std::max({frame.x0 - t.box.x0, t.box.x1 - frame.x1, frame.y0 - t.box.y0, t.box.y1 - frame.y1});
      const bool partly = t.box.x1 > frame.x0 && t.box.x0 < frame.x1 && t.box.y1 > frame.y0 && t.box.y0 < frame.y1;
      if (partly && past > -kMargin) hits.push_back({a->first, a->first, past, Hit::Edge});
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
          if (std::min(w, h) > std::max(kOverlap, deepest) && ink_meets(p, q)) deepest = std::min(w, h);
        }
      // Told of the one painted later: it came onto a place already taken.
      if (deepest > 0)
        t.at > u.at ? hits.push_back({a->first, b->first, deepest, Hit::Overlap})
                    : hits.push_back({b->first, a->first, deepest, Hit::Overlap});
    }
    for (const Shape& g : shapes) {
      const Box& b = g.box;
      if (b.x1 < t.box.x0 || b.x0 > t.box.x1 || b.y1 < t.box.y0 || b.y0 > t.box.y1) continue;
      if (e.axes[a->first] >= 0 && e.axes[a->first] == e.axes[g.node]) continue;  // an axis and its numerals
      const bool above = g.at > t.at;
      const bool backed = !above && std::any_of(shapes.begin(), shapes.end(), [&](const Shape& p) {
        return p.fill && p.at > g.at && p.at < t.at && p.box.holds(t.box);
      });
      if (backed || (!g.line && !(above && g.fill))) continue;
      const Outline shape = ink.outline(s.nodes[g.node]);
      if (above && struck_out(g.width, g.fill, b, shape, t.box)) continue;
      if (g.line) {
        std::size_t struck = 0;
        for (const Contour& letter : t.letters)
          struck += std::any_of(shape.begin(), shape.end(), [&](const Contour& c) { return strikes(c, letter); });
        if (struck) {
          hits.push_back({a->first, g.node, double(struck), Hit::Struck});
          continue;
        }
      }
      if (above && g.fill) {
        std::size_t hidden = 0;
        for (const Contour& l : t.letters) hidden += inside(shape, {(l.box.x0 + l.box.x1) / 2, (l.box.y0 + l.box.y1) / 2});
        // All of it hidden is a cover drawn on purpose, or a matter for the eye.
        if (hidden && hidden < t.letters.size()) hits.push_back({a->first, g.node, double(hidden), Hit::Covered});
      }
    }
  }
  return hits;
}

// ---------------------------------------------------------------- the sweep

struct Lasting {
  std::int64_t first = -1, last = 0;  // frames
  std::size_t samples = 0;
  double measured = -1e9;
};

std::string seconds(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%.1f s", v);
  return b;
}

}  // namespace

void lint(const ir::Container& package, const eval::SceneEvaluator& evaluator, ir::Diagnostics& diagnostics) {
  const S::Composition* c = package.package()->composition();
  if (!c || !c->nodes() || !c->nodes()->size() || !c->frame_size() || evaluator.duration() <= 0) return;
  const Elements e(*c);
  const eval::FrameGrid& grid = evaluator.grid();
  const std::int64_t frames = evaluator.duration();
  const double fps = double(grid.num()) / double(grid.den());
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
  const std::int64_t step = sample_step(grid);
  const std::size_t samples = std::size_t((frames + step - 1) / step);
  std::vector<std::vector<Hit>> hits(samples);
  const std::vector<char> none(e.nodes.size());
  Seen seen{none, none, none};
  std::mutex mutex;
  in_parallel(samples, [&] { return Ink(evaluator); }, [&](std::size_t k, Ink& ink) {
    const eval::EvaluatedScene s = evaluator.evaluate(grid.frame_start(std::int64_t(k) * step));
    hits[k] = contacts(e, s, frame, ink);
    const std::lock_guard lock(mutex);
    look(s, frame, seen);
  });

  std::map<std::tuple<Hit::Kind, std::uint32_t, std::uint32_t>, Lasting> lasting;
  for (std::size_t k = 0; k < samples; ++k)
    for (const Hit& h : hits[k]) {
      Lasting& l = lasting[{h.kind, h.text, h.other}];
      if (l.first < 0) l.first = std::int64_t(k) * step;
      l.last = std::min(frames, std::int64_t(k + 1) * step) - 1;
      ++l.samples;
      l.measured = std::max(l.measured, h.measured);
    }
  std::erase_if(lasting, [&](const auto& l) { return double(l.second.samples) * double(step) / fps < kLasts - 1e-9; });

  // One finding for a text and a source line it meets, the longest contact with anything made there.
  std::map<std::tuple<Hit::Kind, std::uint32_t, std::string>, std::pair<std::uint32_t, Lasting>> found;
  for (const auto& [key, l] : lasting) {
    const auto [kind, text, other] = key;
    const std::string line = kind == Hit::Overlap ? "#" + std::to_string(other) : e.where(other);
    const auto [it, fresh] = found.try_emplace({kind, text, line}, other, l);
    if (!fresh && l.samples > it->second.second.samples) it->second = {other, l};
  }
  for (const auto& [key, worst] : found) {
    const auto kind = std::get<0>(key);
    const std::uint32_t text = std::get<1>(key);
    const auto& [other, l] = worst;
    const double held = double(l.samples) * double(step) / fps;
    const std::string when = " for " + seconds(held) + " (frames " + std::to_string(l.first) + " to " + std::to_string(l.last) + ")";
    const std::string what = e.name(other) + (e.where(other).empty() ? "" : " (" + e.where(other) + ")");
    char b[96];
    if (kind == Hit::Edge) {
      std::snprintf(b, sizeof b, l.measured > 0 ? " runs %.2f units past the frame's edge" : " comes within %.2f units of the frame's edge",
                    std::abs(l.measured));
      ir::Diagnostic& d = report("TEXT_PAST_FRAME", text, e.name(text) + b + when, l.first, l.last);
      d.measured = l.measured;
      d.threshold = -kMargin;
    } else if (kind == Hit::Overlap) {
      ir::Diagnostic& d = report("TEXT_OVERLAP", text, e.name(text) + " is printed over " + what + when, l.first, l.last);
      d.measured = l.measured;
      d.threshold = kOverlap;
    } else {
      report("TEXT_STRUCK", text,
             what + (kind == Hit::Struck ? " runs through " : " is painted over ") + std::to_string(int(l.measured)) +
                 " letter outline(s) of " + e.name(text) + when,
             l.first, l.last);
    }
  }

  // -- never seen -------------------------------------------------------------------------------
  // Judged by source line, a text by itself: of a grid's lines, or an illustration's parts, some
  // may lie outside.
  struct Line {
    std::uint32_t first;
    std::size_t count = 0;
    bool painted = false, drawn = false, reached = false, helper = false;
  };
  auto by_line = [&] {
    std::map<std::tuple<std::string, std::uint32_t, std::int32_t>, Line> lines;
    for (std::uint32_t i = 0; i < e.nodes.size(); ++i) {
      const S::Node& n = *e.nodes[i];
      const bool has_ink = n.kind_type() == S::NodeKind::Path2D || n.kind_type() == S::NodeKind::Glyph ||
                           n.kind_type() == S::NodeKind::Text || n.kind_type() == S::NodeKind::Equation ||
                           n.kind_type() == S::NodeKind::Surface;
      if (!has_ink) continue;
      const std::uint32_t owner = e.text[i] >= 0 ? std::uint32_t(e.text[i]) : i;
      const S::Provenance* p = e.nodes[owner]->provenance();
      const bool alone = e.text[i] >= 0 || !p || !p->file();
      Line& l = lines.try_emplace({p && p->file() ? p->file()->str() : "", p ? p->line() : 0,
                                   alone ? std::int32_t(owner) : -1}, Line{owner}).first->second;
      ++l.count;
      l.painted |= seen.painted[i] != 0;
      l.drawn |= seen.drawn[i] != 0;
      l.reached |= seen.reached[i] != 0;
      l.helper |= e.helper[i] != 0;
    }
    std::erase_if(lines, [](const auto& l) { return !l.second.painted || l.second.reached || (l.second.helper && !l.second.drawn); });
    return lines;
  };
  auto unseen = by_line();
  if (unseen.empty()) return;
  if (step > 1) {  // the instants between: something may show for less than a tenth of a second
    in_parallel(std::size_t(frames), [] { return 0; }, [&](std::size_t f, int) {
      if (std::int64_t(f) % step == 0) return;
      const eval::EvaluatedScene s = evaluator.evaluate(grid.frame_start(std::int64_t(f)));
      const std::lock_guard lock(mutex);
      look(s, frame, seen);
    });
    unseen = by_line();
  }
  for (const auto& [key, l] : unseen) {
    const std::string many = l.count > 1 && std::get<2>(key) < 0 ? " and " + std::to_string(l.count - 1) + " more from this line" : "";
    report(l.drawn ? "OFF_FRAME" : "NEVER_SHOWN", l.first,
           e.name(l.first) + many + (l.drawn ? ": outside the frame whenever drawn" : ": drawn in no frame"), 0, frames - 1);
  }
}

}  // namespace palladion::daemon::lint
