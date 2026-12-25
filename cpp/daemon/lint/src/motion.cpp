#include "palladion/daemon/lint/motion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <utility>

#include "elements.h"
#include "ink.h"
#include "palladion/eval/on_screen.h"
#include "sweep.h"

namespace palladion::daemon::lint {

namespace {

using P = S::PropertyId;
using Seen = eval::OnScreen::Seen;

constexpr std::array<double, 5> kAcross{-.4, -.2, 0, .2, .4};
constexpr std::array<double, 3> kDown{-.35, 0, .35};  // of the picture's width and height
constexpr std::int64_t kSteps = 600;       // looked at, at most
constexpr double kLooks = 4e6;             // at a node at an instant, at most, where that leaves kFewest
constexpr std::int64_t kFewest = 60;
constexpr double kSmall = .01;             // of the width: a part under it is no part one follows
constexpr double kThere = .5;              // opacity
constexpr double kMoves = 1e-6;            // widths a second
constexpr std::size_t kRays = 24;          // for the fastest solid

Point through(const std::array<double, 6>& m, const Point& p) {
  return {m[0] * p[0] + m[2] * p[1] + m[4], m[1] * p[0] + m[3] * p[1] + m[5]};
}
std::optional<Point> back(const std::array<double, 6>& m, const Point& p) {
  const double det = m[0] * m[3] - m[1] * m[2], x = p[0] - m[4], y = p[1] - m[5];
  if (!(std::abs(det) > 1e-12)) return std::nullopt;
  return Point{(m[3] * x - m[2] * y) / det, (m[0] * y - m[1] * x) / det};
}
std::array<double, 6> plane(const eval::Mat4& m) { return {m[0], m[1], m[4], m[5], m[12], m[13]}; }

class Looking {
 public:
  Looking(const S::Composition& c, const eval::SceneEvaluator& evaluator)
      : c_(c), e_(c), evaluator_(evaluator),
        screen_(evaluator, [](std::size_t n, const std::function<void(std::size_t)>& f) { in_parallel(n, [] { return 0; }, [&](std::size_t k, int) { f(k); }, 1); }),
        width_(c.frame_size()->x()), height_(c.frame_size()->y()) {}

  Motion run() {
    Motion out;
    const std::int64_t frames = evaluator_.duration(), all = frames - 1;
    if (all < 1) return out;
    const auto most = std::max(kFewest, std::min(kSteps, std::int64_t(kLooks / std::max(1., double(e_.nodes.size())))));
    const std::int64_t count = std::min(all, most);
    out.steps.resize(std::size_t(count));
    const eval::FrameGrid& grid = evaluator_.grid();
    const double a_second = double(grid.num()) / double(grid.den());
    // In runs of neighbours, so that a frame is evaluated once.
    constexpr std::int64_t kRun = 8;
    in_parallel(std::size_t((count + kRun - 1) / kRun), [&] { return Ink(evaluator_, c_); }, [&](std::size_t r, Ink& ink) {
      std::int64_t held = -1;
      std::shared_ptr<const Frame> now, next;
      for (std::int64_t k = std::int64_t(r) * kRun; k < std::min(count, (std::int64_t(r) + 1) * kRun); ++k) {
        const std::int64_t f = count == all ? k : (count == 1 ? 0 : k * (all - 1) / (count - 1));
        now = held == f ? next : screen_.frame(f);
        next = screen_.frame(held = f + 1);
        Motion::Step& s = out.steps[std::size_t(k)];
        s.frame = f;
        step(*now, *next, ink, a_second / width_, s);
      }
    }, 1);
    name(out);
    return out;
  }

 private:
  using Frame = eval::OnScreen::Frame;

  bool there(const eval::EvaluatedNode& n) const { return n.visible && n.opacity >= kThere; }
  bool in_frame(const Seen& s) const { return std::abs(s[0]) <= width_ / 2 && std::abs(s[1]) <= height_ / 2; }

  // Flat drawings from the front to the back: a filled one hides what is behind it.
  struct Sheet {
    std::uint32_t node;
    eval::OnScreen::Flat at;
  };
  std::vector<Sheet> sheets(const Frame& f) const {
    const eval::EvaluatedScene& s = screen_.scene(f);
    std::vector<Sheet> out;
    for (const std::uint32_t i : paint_order(e_.children, e_.roots, e_.ordered, s)) {
      const eval::EvaluatedNode& n = s.nodes[i];
      if (!flat(n) || n.bounds.empty() || n.geometry.kind == eval::NodeGeometry::Kind::Trail || !there(n) || n.opacity * n[P::FillOpacity][0] < kThere) continue;
      const auto at = screen_.flat(f, i);
      if (!at) continue;
      out.push_back({i, *at});
    }
    std::reverse(out.begin(), out.end());
    // Those in the world by their distance, in the places that they have among what is plainly flat.
    std::vector<Sheet> deep;
    std::copy_if(out.begin(), out.end(), std::back_inserter(deep), [](const Sheet& x) { return x.at.ahead.has_value(); });
    std::stable_sort(deep.begin(), deep.end(), [](const Sheet& x, const Sheet& y) { return *x.at.ahead < *y.at.ahead; });
    for (std::size_t i = 0, k = 0; i < out.size(); ++i)
      if (out[i].at.ahead) out[i] = deep[k++];
    return out;
  }

  void step(const Frame& now, const Frame& next, Ink& ink, double scale, Motion::Step& out) {
    const eval::EvaluatedScene &a = screen_.scene(now), &b = screen_.scene(next);
    const std::vector<Sheet> drawn = sheets(now);
    std::map<std::uint32_t, Outline> outlines;
    std::vector<double> ways;
    double fastest = kMoves;
    std::int32_t which = -1;
    const auto way = [&](const Seen& from, const Seen& to) { return std::hypot(to[0] - from[0], to[1] - from[1]) * scale; };
    const auto take = [&](std::uint32_t node, double w) {
      if (w > fastest) fastest = w, which = std::int32_t(node);
    };
    // The sheet in front at a place, and that point of it, as the scene has it.
    const auto sheet_at = [&](double x, double y) -> std::optional<std::pair<const Sheet*, Point>> {
      for (const Sheet& s : drawn) {
        const auto p = back(s.at.map, {x, y});
        const eval::Bounds& box = a.nodes[s.node].bounds;
        if (!p || (*p)[0] < box.min[0] || (*p)[0] > box.max[0] || (*p)[1] < box.min[1] || (*p)[1] > box.max[1]) continue;
        auto shape = outlines.find(s.node);
        if (shape == outlines.end()) shape = outlines.emplace(s.node, ink.outline(a, s.node)).first;
        if (inside(shape->second, *p)) return std::pair{&s, *p};
      }
      return std::nullopt;
    };
    for (const double u : kAcross)
      for (const double v : kDown) {
        const Seen at{u * width_, v * height_, 0};
        const auto sheet = sheet_at(at[0], at[1]);
        if (!sheet || sheet->first->at.ahead) {
          const auto solid = screen_.solid_at(now, at[0], at[1]);
          if (solid && (!sheet || solid->ahead < *sheet->first->at.ahead)) {
            if (!there(b.nodes[solid->node])) continue;
            if (const auto to = screen_.seen(next, *solid)) ways.push_back(way(at, *to)), take(solid->node, ways.back());
            continue;
          }
        }
        if (!sheet) continue;
        const std::uint32_t i = sheet->first->node;
        const auto own = back(plane(a.nodes[i].world), sheet->second);
        const auto then = screen_.flat(next, i);
        if (!own || !then || !there(b.nodes[i])) continue;
        const Point to = through(then->map, through(plane(b.nodes[i].world), *own));
        ways.push_back(way(at, {to[0], to[1], 0}));
        take(i, ways.back());
      }
    if (ways.empty()) out.picture = std::numeric_limits<float>::quiet_NaN();
    else std::nth_element(ways.begin(), ways.begin() + std::ptrdiff_t(ways.size() / 2), ways.end()), out.picture = float(ways[ways.size() / 2]);

    // The parts, by the middles of their boxes; the fastest of those that are seen there.
    struct Goes {
      double by;
      std::uint32_t node;
      Seen from;
    };
    std::vector<Goes> goes;
    for (std::uint32_t i = 0; i < a.nodes.size(); ++i) {
      const eval::EvaluatedNode &m = a.nodes[i], &n = b.nodes[i];
      if (m.bounds.empty() || n.bounds.empty() || e_.unpainted[i] || !there(m) || !there(n)) continue;
      const auto box = [&](const eval::Bounds& x, const Frame& f, double& size) -> std::optional<Seen> {
        const std::array<double, 3> middle{(x.min[0] + x.max[0]) / 2, (x.min[1] + x.max[1]) / 2, (x.min[2] + x.max[2]) / 2};
        if (!std::isfinite(middle[0] + middle[1] + middle[2])) return std::nullopt;
        if (flat(m)) {
          const auto at = screen_.flat(f, i);
          if (!at) return std::nullopt;
          const Point p = through(at->map, {middle[0], middle[1]});
          size = std::hypot(at->map[0], at->map[1]) * std::max(x.max[0] - x.min[0], x.max[1] - x.min[1]);
          return Seen{p[0], p[1], 0};
        }
        const auto p = screen_.seen(f, middle);
        const auto q = p ? screen_.seen(f, std::array<double, 3>{x.max[0], x.max[1], x.max[2]}) : std::nullopt;
        size = q ? 2 * std::hypot((*q)[0] - (*p)[0], (*q)[1] - (*p)[1]) : 0;
        return p;
      };
      using K = eval::NodeGeometry::Kind;
      if (!flat(m) && m.geometry.kind != K::Mesh && m.geometry.kind != K::Kernel) continue;
      if (m.geometry.kind == K::Trail) continue;  // its box is all its history's
      double size = 0, later = 0;
      const auto from = box(m.bounds, now, size), to = box(n.bounds, next, later);
      if (from && to && size >= kSmall * width_ && in_frame(*from) && in_frame(*to))
        if (const double by = way(*from, *to); by > fastest) goes.push_back({by, i, *from});
    }
    std::sort(goes.begin(), goes.end(), [](const Goes& x, const Goes& y) { return x.by > y.by; });
    // A solid by the point of it that is seen there; or by its middle, where nothing hides that (a ring's) and the eye
    // isn't in its box, for then its middle may be anywhere.
    for (std::size_t k = 0; k < std::min(goes.size(), kRays) && goes[k].by > fastest; ++k) {
      const Goes& g = goes[k];
      double by = g.by;
      if (!flat(a.nodes[g.node])) {
        const auto front = screen_.solid_at(now, g.from[0], g.from[1]);
        if (front && front->node == g.node) {
          const auto to = screen_.seen(next, *front);
          if (!to) continue;
          by = way(g.from, *to);
        } else if ((front && front->ahead < g.from[2]) || screen_.eye_in(now, a.nodes[g.node].bounds)) {
          continue;
        }
      }
      take(g.node, by);
    }
    out.part = which < 0 ? 0 : float(fastest);
    out.which = which;
  }

  // Nodes to parts: a letter is its text.
  void name(Motion& out) const {
    std::map<std::int32_t, std::int32_t> parts;
    for (Motion::Step& s : out.steps) {
      if (s.which < 0) continue;
      const std::int32_t node = e_.text[std::size_t(s.which)] >= 0 ? e_.text[std::size_t(s.which)] : s.which;
      const auto [at, fresh] = parts.try_emplace(node, std::int32_t(out.parts.size()));
      if (fresh) {
        std::string where;
        for (std::int32_t i = node; i >= 0 && where.empty(); i = e_.nodes[std::uint32_t(i)]->parent()) where = e_.where(std::uint32_t(i));
        out.parts.push_back({e_.name(std::uint32_t(node)), std::move(where)});
      }
      s.which = at->second;
    }
  }

  const S::Composition& c_;
  const Elements e_;
  const eval::SceneEvaluator& evaluator_;
  const eval::OnScreen screen_;
  const double width_, height_;
};

}  // namespace

Motion motion(const S::Composition& composition, const eval::SceneEvaluator& evaluator) {
  if (!composition.nodes() || !composition.nodes()->size() || !composition.frame_size()) return {};
  return Looking(composition, evaluator).run();
}

}  // namespace palladion::daemon::lint
