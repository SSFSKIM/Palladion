// Whose a frame that stands alone is (alone.h): the script's, where something in the scene is otherwise in that frame alone,
// or not, where nothing is: then it is the engine's, or a shader's of the scene, and the frame drawn by itself tells which.
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "elements.h"
#include "palladion/daemon/lint/lint.h"

namespace palladion::daemon::lint {
namespace {

using eval::EvaluatedNode;
using eval::EvaluatedScene;

// A value is otherwise in the frame where it is this many times as far from what it is in either frame beside it as those two
// are apart, and by enough to be seen in so small a picture: at every turn of a motion the frame of the turn lies a little past
// both beside it.
constexpr double kAlike = 3, kLeast = .02;

struct Three {
  double before, it, after;
  // How far off, against its own size; 0 where it is not.
  double off() const {
    if (std::isfinite(before) && std::isfinite(after) && !std::isfinite(it)) return 1;
    const double near = std::min(std::abs(it - before), std::abs(it - after)), size = std::max({std::abs(before), std::abs(it), std::abs(after), 1.0});
    return near >= kLeast * size && near >= kAlike * std::abs(after - before) ? near / size : 0;
  }
};

bool shown(const EvaluatedNode& x) { return x.visible && x.opacity > 0; }

// Of a node's own values, what of them is otherwise, for the message; empty where nothing is. What comes to it from the node
// above is said of that one.
std::string otherwise(const EvaluatedNode& a, const EvaluatedNode& x, const EvaluatedNode& b, bool above) {
  if (shown(a) == shown(b) && shown(x) != shown(a)) return above ? "" : shown(x) ? "is there" : "is gone";
  if (!shown(x)) return "";
  const auto any = [&](std::size_t n, auto&& value) {
    for (std::size_t i = 0; i < n; ++i)
      if (Three{value(a, i), value(x, i), value(b, i)}.off() > 0) return true;
    return false;
  };
  if (any(16, [](const EvaluatedNode& n, std::size_t i) { return n.local[i]; })) return "stands otherwise";
  if (!a.local_bounds.empty() && !b.local_bounds.empty() && x.local_bounds.empty()) return "is gone";
  if (!a.local_bounds.empty() && !b.local_bounds.empty() &&
      any(6, [](const EvaluatedNode& n, std::size_t i) { return i < 3 ? n.local_bounds.min[i] : n.local_bounds.max[i - 3]; }))
    return "has another shape";
  if (any(4 * eval::kPropertyCount, [](const EvaluatedNode& n, std::size_t i) { return n.properties[i / 4][i % 4]; })) return "looks otherwise";
  if (x.paints && a.paints && b.paints) {
    const std::size_t given = std::min({a.paints->shader.size(), x.paints->shader.size(), b.paints->shader.size()});
    if (any(4 * given, [](const EvaluatedNode& n, std::size_t i) { return n.paints->shader[i / 4][i % 4]; })) return "has its shader given something else";
  }
  return "";
}

// Whether a value goes from one frame to the next at once: by enough, and this many times as far as from the frame before those
// two, or to the one after.
bool at_once(double before, double from, double to, double after) {
  const double step = std::abs(to - from), size = std::max({std::abs(from), std::abs(to), 1.0});
  return step >= kLeast * size && step >= kAlike * std::max(std::abs(from - before), std::abs(after - to));
}

/// What a script sets at once as a frame begins or ends. Two such, or one and a motion that ends there, that were meant to go
/// together and lie a frame apart leave a frame that has neither the old picture nor the new, though no value is otherwise in it
/// alone.
struct Seam {
  std::uint32_t node = 0;
  const S::Provenance* where = nullptr;  // of what sets it
  bool after = false;                    // as the frame ends
  std::size_t others = 0;
};
std::optional<Seam> seam_at(const S::ScenePackage& package, const eval::SceneEvaluator& evaluator, std::int64_t frame, const std::array<EvaluatedScene, 3>& s) {
  const S::Composition& c = *package.composition();
  const auto* solved = package.baked() ? package.baked()->solved() : nullptr;
  if (!c.tracks() || !solved) return std::nullopt;
  const eval::FrameGrid& grid = evaluator.grid();
  const auto scene = [&](std::int64_t f) { return evaluator.evaluate(grid.frame_start(std::clamp<std::int64_t>(f, 0, evaluator.duration() - 1))); };
  const EvaluatedScene before = scene(frame - 2), after = scene(frame + 2);
  std::optional<Seam> found;
  for (const S::Track* t : *c.tracks()) {
    if (!t->clips()) continue;
    const auto value = [&](const EvaluatedScene& x, std::size_t i) { return x.nodes[t->node()].properties[std::size_t(t->property())][i]; };
    bool in = false, out = false;
    for (std::size_t i = 0; i < 4; ++i) {
      in |= at_once(value(before, i), value(s[0], i), value(s[1], i), value(s[2], i));
      out |= at_once(value(s[0], i), value(s[1], i), value(s[2], i), value(after, i));
    }
    if (!in && !out) continue;
    if (found) {
      ++found->others;
      continue;
    }
    found = Seam{.node = t->node(), .after = out};
    const std::int64_t at = frame + out;  // intervals are solved to frames
    for (const S::Clip* k : *t->clips()) {
      const std::int64_t start = solved->Get(k->interval())->start(), end = solved->Get(k->interval())->end();
      if (start != at && end != at) continue;
      const S::Interval* v = c.timing()->intervals()->Get(k->interval());
      if (const S::Provenance* p = k->provenance() ? k->provenance() : v->provenance()) found->where = p;
    }
  }
  return found;
}

std::string place(const S::Provenance* p) {
  if (!p || !p->file()) return "";
  const std::string file = p->file()->str();
  return file.substr(file.find_last_of('/') + 1) + ":" + std::to_string(p->line());
}

std::string percent(double v) { return std::to_string(std::lround(100 * v)) + " %"; }

// "in the whole picture", or where.
std::string area(const AloneFrame& f) {
  if ((f.right - f.left) * (f.bottom - f.top) > .7) return "nearly the whole picture";
  return "the picture from " + percent(f.left) + " to " + percent(f.right) + " across and " + percent(f.top) + " to " + percent(f.bottom) + " down";
}

}  // namespace

void whose(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::span<const AloneFrame> frames, ir::Diagnostics& diagnostics) {
  const S::Composition* c = package.package()->composition();
  if (!c || !c->nodes()) return;
  const eval::FrameGrid& grid = evaluator.grid();
  const Elements e(*package.package(), grid);
  for (const AloneFrame& f : frames) {
    if (f.frame < 0 || f.frame >= evaluator.duration()) continue;
    std::string said = f.called + ": " + area(f) + " is like neither the frame before nor the one after, which are alike";
    ir::Diagnostic& d = diagnostics.add(*ir::find_diagnostic_code("FRAME_ALONE"), "");
    d.time_start = grid.frame_start(f.frame), d.time_end = grid.frame_start(f.frame + 1);
    if (!f.beside.empty() || f.frame == 0 || f.frame + 1 == evaluator.duration()) {
      d.message = said + "; " + (f.beside.empty() ? "the scene's first or last frame" : f.beside) + " is there, so look at that";
      continue;
    }
    const std::array<EvaluatedScene, 3> s = {evaluator.evaluate(grid.frame_start(f.frame - 1)), evaluator.evaluate(grid.frame_start(f.frame)),
                                             evaluator.evaluate(grid.frame_start(f.frame + 1))};
    const auto points_to = [&](std::uint32_t node, const S::Provenance* p) {
      d.node_id = e.nodes[node]->id();
      if (!p) return;
      d.file = p->file() ? p->file()->str() : "";
      d.line = p->line();
    };
    const auto and_others = [](std::size_t n) { return n ? ", and " + std::to_string(n) + (n == 1 ? " other" : " others") : std::string(); };
    std::size_t others = 0;
    std::uint32_t first = 0;
    std::string how;
    std::vector<char> there(e.nodes.size());  // it, or one above it, comes or goes for the frame
    for (std::uint32_t i = 0; i < e.nodes.size(); ++i) {  // parents come first
      const std::int32_t up = e.nodes[i]->parent();
      const bool above = up >= 0 && there[std::size_t(up)];
      const bool a = shown(s[0].nodes[i]), x = shown(s[1].nodes[i]), b = shown(s[2].nodes[i]);
      there[i] = above || (a == b && x != a);
      const std::string this_one = otherwise(s[0].nodes[i], s[1].nodes[i], s[2].nodes[i], above);
      if (this_one.empty()) continue;
      if (how.empty()) first = i, how = this_one;
      else ++others;
    }
    if (const std::optional<Seam> seam = how.empty() ? seam_at(*package.package(), evaluator, f.frame, s) : std::nullopt) {
      const S::Provenance* p = seam->where ? seam->where : e.nodes[seam->node]->provenance();
      const std::string at = place(p);
      d.message = said + "; " + e.name(seam->node) + (at.empty() ? "" : " (" + at + ")") + and_others(seam->others) + (seam->others ? " change" : " changes") + " at once as it " + (seam->after ? "ends" : "begins") +
                  ", and what should change with it may do so a frame earlier or later";
      points_to(seam->node, p);
      continue;
    }
    if (how.empty()) {
      bool read = false;  // a value that something is worked out from, which no node's own shows
      for (std::size_t r = 0; r < s[1].reads.size() && r < s[0].reads.size() && r < s[2].reads.size(); ++r)
        read |= Three{s[0].reads[r], s[1].reads[r], s[2].reads[r]}.off() > 0;
      d.message = said + (read ? "; a value that the scene works out is otherwise in that frame alone"
                               : "; nothing that the scene says is otherwise in that frame. Draw it by itself (`--at`): where that is right, the "
                                 "engine drew it wrong in the video, which is to be reported; else a shader of the scene's own draws it so");
      continue;
    }
    d.message = said + "; " + e.name(first) + (e.where(first).empty() ? "" : " (" + e.where(first) + ")") + " " + how + " in that frame alone" + and_others(others);
    points_to(first, e.nodes[first]->provenance());
  }
}

}  // namespace palladion::daemon::lint
