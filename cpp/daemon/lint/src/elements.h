// What of a package lint and the storyboard ask of its nodes: which are ink of one text, which are
// axes, what a node is called where the author reads of it.
#pragma once
#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "palladion/eval/copies.h"
#include "palladion/eval/paint_order.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/schema.h"

namespace palladion::daemon::lint {

namespace S = palladion::schema;

inline bool one_of(std::string_view name, std::initializer_list<std::string_view> names) {
  return std::find(names.begin(), names.end(), name) != names.end();
}

// Whether a letter begins at byte `k`, a Latin, Greek or Cyrillic one: signs, dashes and quotes are none.
inline bool letter(std::string_view text, std::size_t k) {
  const auto a = static_cast<unsigned char>(text[k]);
  if (a < 0x80) return (a >= 'a' && a <= 'z') || (a >= 'A' && a <= 'Z');
  if (a < 0xC3 || a > 0xD4 || k + 1 >= text.size()) return false;
  const unsigned code = (a & 0x1Fu) << 6 | (static_cast<unsigned char>(text[k + 1]) & 0x3Fu);
  return code != 0xD7 && code != 0xF7;
}

// What of the package the checks need, by node index.
struct Elements {
  const flatbuffers::Vector<flatbuffers::Offset<S::Node>>& nodes;
  // What is painted: but for clips, masks and the sources of pictures, whose own ink nobody sees.
  std::vector<std::vector<std::uint32_t>> children;
  std::vector<std::uint32_t> roots;
  std::vector<eval::Ordered> ordered;  // the nodes that may be ordered by another
  std::vector<char> unpainted;  // is, or lies in, one of those, or in what is copied: it shows in what it does to others, or as its copies
  std::vector<std::int32_t> text;  // the text a node is ink of (its own index for a whole one), or -1
  std::vector<std::int32_t> whole; // the same, and for a box a text was given that text
  std::vector<std::int32_t> axes;  // the outermost axes or number line it belongs to, or -1
  std::vector<char> grid;          // a line of a plane's grid
  std::vector<char> helper;        // may be there only to be read, avoided, or an end of a change of shape: hidden, it is not missed (off the frame, it is)
                                   // (2 where that goes for what is in it as well)

  Elements(const S::ScenePackage& pkg, const eval::FrameGrid& times) : nodes(*pkg.composition()->nodes()), ordered(eval::ordered_nodes(*pkg.composition())) {
    const S::Composition& c = *pkg.composition();
    const std::uint32_t n = nodes.size();
    children.resize(n);
    text.assign(n, -1);
    whole.assign(n, -1);
    unpainted.assign(n, 0);
    axes.assign(n, -1);
    grid.assign(n, 0);
    helper.assign(n, 0);
    // What is copied in 2D stands nowhere itself, and where its copies do is not looked at.
    const std::vector<char> copies = eval::flat_copies(c);
    for (std::uint32_t i = 0; i < n; ++i) {
      const S::Node& x = *nodes[i];
      const std::int32_t up = x.parent();
      const bool copied = up >= 0 && copies[std::size_t(up)];
      unpainted[i] = x.part() != S::Part::Content || copied || (up >= 0 && unpainted[std::size_t(up)]);
      if (x.part() == S::Part::Content && !copied) up < 0 ? roots.push_back(i) : children[std::size_t(up)].push_back(i);
      const std::string_view type = x.type_name() ? x.type_name()->string_view() : "";
      if (up >= 0) text[i] = text[std::size_t(up)], axes[i] = axes[std::size_t(up)];
      // A number is a group of digits, a paragraph a group of lines: the outermost is the text.
      if (text[i] < 0 && (x.kind_type() == S::NodeKind::Text || x.kind_type() == S::NodeKind::Equation ||
                          one_of(type, {"DecimalNumber", "Integer", "Variable", "Paragraph", "MathTex", "Tex", "Text"})))
        text[i] = std::int32_t(i);
      whole[i] = text[i];
      // A box a text was given is a shape: letters are not struck where it is, but hidden from what is behind.
      if (text[i] >= 0 && text[i] != std::int32_t(i) && x.kind_type() == S::NodeKind::Path2D && type.ends_with("Rectangle"))
        text[i] = -1;
      const bool line = one_of(type, {"NumberLine", "UnitInterval"});
      if (axes[i] < 0 && (line || one_of(type, {"Axes", "ThreeDAxes", "NumberPlane", "ComplexPlane", "PolarPlane"})))
        axes[i] = std::int32_t(i);
      if (const auto* path = x.kind_as_Path2D())
        if (const auto* lattice = path->source_as_LatticeLines()) grid[i] = lattice->part() == S::LatticePart::Grid;
      if (up >= 0 && !line && one_of(type_of(up), {"NumberPlane", "ComplexPlane", "PolarPlane"})) grid[i] = 1;
    }
    auto help = [&](std::uint32_t i, char how = 2) {
      if (i < n) helper[i] = std::max(helper[i], how);
    };
    // A box is made of all the subtree, a value or a place is the node's alone. A read of the
    // camera's view group says nothing of what is in it.
    if (const auto* reads = c.reads())
      for (const S::Read* r : *reads)
        if (r->node() != c.view_group())
          help(r->node(), r->channel() == S::ReadChannel::AnchorBox || r->channel() == S::ReadChannel::PointsBox ? 2 : 1);
    eval::each_captured(c, [&](std::uint32_t i, std::uint32_t k, const S::OutlineCapture& o) {
      help(i), help(o.source()->node()), help(o.target()->node()), help(o.place(), 1);
      const std::int32_t drawing = std::int32_t(eval::drawings_of(*nodes[i]) - eval::alternates_of(*nodes[i])->size() + k);
      const auto* during = pkg.baked()->solved()->Get(o.interval());
      changes_[{i, drawing}] = {o.source(), o.target(), times.frame_start(during->start()), times.frame_start(during->end())};
    });
    for (std::uint32_t i = 0; i < n; ++i) {
      if (const auto* a = nodes[i]->avoid(); a && a->obstacles())
        for (std::uint32_t o : *a->obstacles()) help(o);
    }
    for (std::uint32_t i = 0; i < n; ++i)  // parents come first
      if (nodes[i]->parent() >= 0 && helper[std::size_t(nodes[i]->parent())] == 2) helper[i] = 2;
  }

  /// Whose shape node i has at that instant: its own, or where it draws the outline of a change of shape the one that
  /// change goes to, which it is once the change is over. A letter that has become another is that one.
  struct Shape {
    std::uint32_t node;
    bool changing = false;
  };
  Shape shape_of(std::uint32_t i, const eval::EvaluatedScene& s) const {
    Shape out{i};
    if (changes_.empty()) return out;
    std::int32_t drawing = eval::drawing_of(*nodes[i], s.nodes[i][S::PropertyId::Choice][0]);
    for (auto at = changes_.find({i, drawing}); at != changes_.end(); at = changes_.find({out.node, drawing})) {
      const S::OutlineEnd& to = *at->second.to;
      out.changing = out.changing || s.time < at->second.end;
      if (to.point() || to.node() >= nodes.size()) break;  // it goes to nothing
      out.node = to.node();
      if (to.choice() == eval::kNone) break;
      drawing = eval::drawing_of(*nodes[out.node], to.choice());
    }
    return out;
  }

  /// Calls `take(node)` for whose shape node i shows at that instant: its own, or in a change of shape what it becomes and
  /// still what it was, which the script goes on naming; but for words that are not yet, or no longer, there to read. What
  /// began as another change ended was what that one began with.
  template <class F>
  void each_shown(std::uint32_t i, const eval::EvaluatedScene& s, F&& take) const {
    const auto at = changes_.find({i, eval::drawing_of(*nodes[i], s.nodes[i][S::PropertyId::Choice][0])});
    if (at == changes_.end()) return take(i);
    if (const std::uint32_t to = shape_of(i, s).node; s.time > at->second.start || text[to] < 0) take(to);
    bool over = s.time >= at->second.end;
    const S::OutlineEnd* from = at->second.from;
    for (std::size_t steps = 0; steps < changes_.size() && from->node() < nodes.size(); ++steps) {
      const auto earlier = from->point() || from->choice() == eval::kNone
                               ? changes_.end()
                               : changes_.find({from->node(), eval::drawing_of(*nodes[from->node()], from->choice())});
      if (earlier == changes_.end()) {
        if (!over || text[from->node()] < 0) take(from->node());
        return;
      }
      over = true, from = earlier->second.from;
    }
  }

  // Whether a text of an axis is its name and not one of the numerals along it, which may be typeset as formulas are.
  bool names_axis(std::uint32_t i) const {
    if (axes[i] < 0 || nodes[i]->parent() < 0 || !one_of(type_of(nodes[i]->parent()), {"Axes", "ThreeDAxes"}) ||
        one_of(type_of(std::int32_t(i)), {"DecimalNumber", "Integer"}))
      return false;
    const std::string words = this->words(i);  // a numeral typeset as "-3", "50\\%", "10^{2}" or "€5" begins with its digits
    std::size_t k = 0;
    while (k < words.size() && !letter(words, k) && !(words[k] >= '0' && words[k] <= '9')) ++k;
    return k == words.size() || letter(words, k);
  }

  std::string_view type_of(std::int32_t i) const {
    const auto* t = nodes[std::uint32_t(i)]->type_name();
    return t ? t->string_view() : std::string_view("element");
  }

  // Whether a text is a number that may show other digits than its source's first.
  bool live(std::uint32_t i) const {
    return std::any_of(children[i].begin(), children[i].end(), [&](std::uint32_t g) {
      const auto* glyph = nodes[g]->kind_as_Glyph();
      return glyph && glyph->alternates() && glyph->alternates()->size();
    });
  }

  // What a text says, as its source has it. Empty for a live number, whose source holds every digit
  // it may show, and for what is no text.
  std::string words(std::uint32_t i) const {
    if (live(i)) return "";
    if (const auto* t = nodes[i]->kind_as_Text(); t && t->source()) return t->source()->str();
    if (const auto* e = nodes[i]->kind_as_Equation(); e && e->source()) return e->source()->str();
    return "";
  }

  // `MathTex "x^2 + 1" (key equation)`: a script makes its labels in a helper, so the line alone
  // does not say which one.
  std::string name(std::uint32_t i) const {
    std::string out(type_of(std::int32_t(i)));
    std::string words = this->words(i);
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

 private:
  struct Change {
    const S::OutlineEnd *from, *to;
    std::int64_t start, end;  // Flicks
  };
  std::map<std::pair<std::uint32_t, std::int32_t>, Change> changes_;  // by node and drawing (reads.h drawings_of)
};

}  // namespace palladion::daemon::lint
