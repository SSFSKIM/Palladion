#include "palladion/eval/loose_curves.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

namespace palladion::eval {

namespace {

constexpr double kLines = 1080;          // distances are said in the pixels of a picture this high
constexpr double kNobodySees = 0.1;      // of those pixels: a line this near its curve is it
constexpr std::size_t kRunsNamed = 6;    // of a curve's runs of frames; the rest are counted

/// "ParametricFunction \"path.1\"": as lint names a node (daemon/lint/src/elements.h).
std::string name_of(const schema::Node& n) {
  std::string s = n.type_name() ? n.type_name()->str() : "curve";
  if (n.key()) s += " \"" + n.key()->str() + "\"";
  return s;
}

std::string number(double v, const char* form) {
  char b[48];
  std::snprintf(b, sizeof b, form, v);
  return b;
}
std::string pixels(double share) {
  const double px = share * kLines;
  return number(px, px < 10 ? "%.1f" : "%.0f") + " px";
}

/// The node a diagnostic is about: its id and where it was written.
void place(ir::Diagnostic& d, const schema::Node& n) {
  d.node_id = n.id();
  if (const auto* p = n.provenance()) {
    if (p->file()) d.file = p->file()->str();
    d.line = p->line();
  }
}

/// Both of two frames' (or steps'): the farther, and the parameters of both.
EvaluatedPath::Loose worse(const EvaluatedPath::Loose& a, const EvaluatedPath::Loose& b) {
  return {std::max(a.bound, b.bound), std::max(a.seen, b.seen), std::min(a.t0, b.t0), std::max(a.t1, b.t1)};
}

}  // namespace

void LooseCurves::add(std::int64_t frame, std::uint32_t node, const EvaluatedPath::Loose& loose) {
  const auto [at, fresh] = curves_[node].emplace(frame, loose);
  if (!fresh) at->second = worse(at->second, loose);
}

void LooseCurves::add_as(std::int64_t to, std::int64_t from) {
  for (auto& [node, frames] : curves_)
    if (const auto at = frames.find(from); at != frames.end()) frames.emplace(to, at->second);
}

void LooseCurves::add(const LooseCurves& other) {
  for (const auto& [node, frames] : other.curves_)
    for (const auto& [frame, loose] : frames) add(frame, node, loose);
}

void LooseCurves::report(const schema::Composition& composition, const FrameGrid& grid, ir::Diagnostics& diagnostics,
                         std::int64_t first, std::int64_t end, std::string_view note) const {
  for (const auto& [node, frames] : curves_) {
    std::string runs;
    std::size_t named = 0, more = 0;
    std::int64_t from = 0, to = 0, worst = 0;
    std::optional<EvaluatedPath::Loose> all;
    double farthest = -1;
    auto close = [&] {
      if (!all) return;
      if (named++ >= kRunsNamed) return void(++more);
      runs += (runs.empty() ? "" : ", ") + std::to_string(from) + (to > from ? " to " + std::to_string(to) : "");
    };
    std::int64_t begins = 0;
    for (auto at = frames.lower_bound(first); at != frames.end() && at->first < end; ++at) {
      const auto& [frame, loose] = *at;
      if (loose.bound * kLines < kNobodySees) continue;
      if (!all || frame != to + 1) {
        close();
        from = frame;
        if (!all) begins = frame;
      }
      to = frame;
      all = all ? worse(*all, loose) : loose;
      if (const double far = std::isfinite(loose.bound) ? loose.bound : loose.seen; far > farthest) farthest = far, worst = frame;
    }
    if (!all) continue;
    close();
    // The bound where it is one and says more than what was seen; what was seen, where a picture has room for it.
    const bool bounded = std::isfinite(all->bound), tight = bounded && all->seen > 0.8 * all->bound;
    const std::string checked = tight || all->seen > 10 ? "" : " (" + pixels(all->seen) + " where it was checked)";
    const std::string how_far = tight     ? "is up to " + pixels(all->bound) + " from the line drawn"
                                : bounded ? "may be up to " + pixels(all->bound) + " from the line drawn" + checked
                                          : "may be any distance from the line drawn" + checked;
    const schema::Node& n = *composition.nodes()->Get(node);
    ir::Diagnostic& d = diagnostics.add(
        ir::code("PLOT_APPROXIMATE"),
        name_of(n) + " could not be resolved from t = " + number(all->t0, "%.6g") + " to " + number(all->t1, "%.6g") +
            ": the curve " + how_far + ", in a picture of 1080 lines; " +
            (from == begins && to == from ? "frame " : "frames ") + runs +
            (more ? " and " + std::to_string(more) + " more" : "") +
            (from == begins && to == from ? "" : ", worst at " + std::to_string(worst)) +
            (note.empty() ? "" : ". " + std::string(note)));
    place(d, n);
    d.measured = (bounded ? all->bound : all->seen) * kLines;
    d.threshold = kNobodySees;
    d.time_start = grid.frame_start(begins);
    d.time_end = grid.frame_start(to + 1);
  }
}

bool settle_incomplete(std::span<const IncompleteDraw> draws, std::int64_t frame, const schema::Composition& composition,
                       const FrameGrid& grid, ir::Diagnostics& diagnostics, LooseCurves* into) {
  bool stands = true;
  for (const IncompleteDraw& x : draws) {
    if (x.drawn) continue;
    stands = false;
    const PathRefusal why = path_refusal(x.why, x.time);
    place(diagnostics.add(why.code, "frame " + std::to_string(frame) + ", node " + std::to_string(x.node) + ": " + why.text),
          *composition.nodes()->Get(x.node));
  }
  if (!stands || draws.empty()) return stands;
  LooseCurves own;
  for (const IncompleteDraw& x : draws) (into ? *into : own).add(frame, x.node, x.loose);
  own.report(composition, grid, diagnostics);
  return true;
}

}  // namespace palladion::eval
