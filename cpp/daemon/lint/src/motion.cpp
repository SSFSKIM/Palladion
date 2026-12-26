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
constexpr eval::Mat4 kUnit{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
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
  Looking(const S::ScenePackage& pkg, const eval::SceneEvaluator& evaluator)
      : c_(*pkg.composition()), e_(pkg, evaluator.grid()), evaluator_(evaluator),
        screen_(evaluator, [](std::size_t n, const std::function<void(std::size_t)>& f) { in_parallel(n, [] { return 0; }, [&](std::size_t k, int) { f(k); }, 1); }),
        width_(c_.frame_size()->x()), height_(c_.frame_size()->y()) {}

  Motion run(std::int64_t first, std::int64_t last) {
    Motion out;
    if (evaluator_.duration() < 2) return out;
    if (first >= last) last = first + 1;
    if (last >= evaluator_.duration()) last = evaluator_.duration() - 1, first = std::min(first, last - 1);
    const std::int64_t all = last - first;
    const auto most = std::max(kFewest, std::min(kSteps, std::int64_t(kLooks / std::max(1., double(e_.nodes.size())))));
    const std::int64_t count = std::min(all, most);
    out.steps.resize(std::size_t(count));
    const eval::FrameGrid& grid = evaluator_.grid();
    const double a_second = double(grid.num()) / double(grid.den());
    // In runs of neighbours, so that a frame is evaluated once.
    constexpr std::int64_t kRun = 8;
    in_parallel(std::size_t((count + kRun - 1) / kRun), [&] { return Ink(evaluator_, c_); }, [&](std::size_t r, Ink& ink) {
      std::int64_t held = -1;
      Look now, next;
      for (std::int64_t k = std::int64_t(r) * kRun; k < std::min(count, (std::int64_t(r) + 1) * kRun); ++k) {
        const std::int64_t f = first + (count == all ? k : k * (all - 1) / (count - 1));
        now = held == f ? std::move(next) : look(f);
        next = look(held = f + 1);
        Motion::Step& s = out.steps[std::size_t(k)];
        s.frame = f;
        step(now, next, ink, a_second / width_, s);
      }
    }, 1);
    name(out);
    return out;
  }

 private:
  struct Look {
    std::shared_ptr<const eval::OnScreen::Frame> frame;
    std::vector<double> left;  // of each node's opacity (faded)
    const eval::EvaluatedScene& scene() const { return eval::OnScreen::scene(*frame); }
  };
  Look look(std::int64_t f) const {
    Look out{screen_.frame(f), {}};
    out.left = faded(evaluator_, c_, out.scene());
    return out;
  }

  static bool card(const eval::EvaluatedNode& n) {
    using K = eval::NodeGeometry::Kind;
    return n.embedding == S::Embedding::PlanarInWorld && (n.geometry.kind == K::PathResource || n.geometry.kind == K::Path);
  }
  // How much is there of a node; of a drawing, of its fill, or its line where that is more.
  static double there(const Look& l, std::uint32_t i) {
    const eval::EvaluatedNode& n = l.scene().nodes[i];
    return n.visible ? n.opacity * l.left[i] : 0;
  }
  static double filled(const Look& l, std::uint32_t i) { return there(l, i) * l.scene().nodes[i][P::FillOpacity][0]; }
  static double inked(const Look& l, std::uint32_t i) {
    const eval::EvaluatedNode& n = l.scene().nodes[i];
    return there(l, i) * std::max(n[P::FillOpacity][0], half_stroke(n) > 0 ? n[P::StrokeOpacity][0] : 0.);
  }
  bool in_frame(const Seen& s) const { return std::abs(s[0]) <= width_ / 2 && std::abs(s[1]) <= height_ / 2; }

  // Filled drawings from the front to the back: each hides what is behind it.
  struct Sheet {
    std::uint32_t node;
    eval::OnScreen::Flat at;
  };
  void sheets(const Look& l, std::vector<Sheet>& out, std::vector<std::uint32_t>& cards) const {
    const eval::EvaluatedScene& s = l.scene();
    for (const std::uint32_t i : paint_order(e_.children, e_.roots, e_.ordered, s)) {
      const eval::EvaluatedNode& n = s.nodes[i];
      if (n.bounds.empty() || screen_.copied(i) || filled(l, i) < kThere) continue;
      if (card(n)) cards.push_back(i);
      if (!flat(n) || n.geometry.kind == eval::NodeGeometry::Kind::Trail) continue;
      const auto at = screen_.flat(*l.frame, i);
      if (at && filled(l, i) * at->shows >= kThere) out.push_back({i, *at});
    }
    std::reverse(out.begin(), out.end());
    std::reverse(cards.begin(), cards.end());
    // Those in the world by their distance, in the places that they have among what is plainly flat.
    std::vector<Sheet> deep;
    std::copy_if(out.begin(), out.end(), std::back_inserter(deep), [](const Sheet& x) { return x.at.ahead.has_value(); });
    std::stable_sort(deep.begin(), deep.end(), [](const Sheet& x, const Sheet& y) { return *x.at.ahead < *y.at.ahead; });
    for (std::size_t i = 0, k = 0; i < out.size(); ++i)
      if (out[i].at.ahead) out[i] = deep[k++];
  }

  // Where a flat point of a node, in its own units, is seen.
  std::optional<Seen> seen(const Look& l, std::uint32_t i, const Point& own) const {
    const eval::Mat4& m = l.scene().nodes[i].world;
    if (card(l.scene().nodes[i]))
      return screen_.seen(*l.frame, std::array<double, 3>{m[0] * own[0] + m[4] * own[1] + m[12], m[1] * own[0] + m[5] * own[1] + m[13],
                                                          m[2] * own[0] + m[6] * own[1] + m[14]});
    const auto at = screen_.flat(*l.frame, i);
    if (!at) return std::nullopt;
    const Point p = through(at->map, through(plane(m), own));
    return Seen{p[0], p[1], 0};
  }

  void step(const Look& now, const Look& next, Ink& ink, double scale, Motion::Step& out) const {
    const eval::EvaluatedScene &a = now.scene(), &b = next.scene();
    std::vector<Sheet> drawn;
    std::vector<std::uint32_t> cards;
    sheets(now, drawn, cards);
    std::map<std::uint32_t, Outline> outlines;
    std::vector<double> ways;
    double fastest = kMoves;
    std::int32_t which = -1;
    const auto way = [&](const Seen& from, const Seen& to) { return std::hypot(to[0] - from[0], to[1] - from[1]) * scale; };
    const auto take = [&](std::uint32_t node, double w) {
      if (w > fastest) fastest = w, which = std::int32_t(node);
    };
    const auto covers = [&](std::uint32_t i, const Point& own) {
      const eval::Bounds& box = a.nodes[i].local_bounds;
      if (own[0] < box.min[0] || own[0] > box.max[0] || own[1] < box.min[1] || own[1] > box.max[1]) return false;
      auto shape = outlines.find(i);
      if (shape == outlines.end()) shape = outlines.emplace(i, ink.outline(a, i, kUnit)).first;
      return inside(shape->second, own);
    };
    for (const double u : kAcross)
      for (const double v : kDown) {
        const Seen at{u * width_, v * height_, 0};
        // The drawing in front, and that point of it.
        std::optional<std::pair<std::uint32_t, Point>> sheet;
        double ahead = std::numeric_limits<double>::infinity();  // of what is in front so far
        for (const Sheet& s : drawn) {
          const auto p = back(s.at.map, {at[0], at[1]});
          const auto own = p ? back(plane(a.nodes[s.node].world), *p) : std::nullopt;
          if (!own || !covers(s.node, *own)) continue;
          sheet.emplace(s.node, *own);
          ahead = s.at.ahead.value_or(-1);  // over all that is in the world
          break;
        }
        std::optional<eval::OnScreen::Point> solid;
        if (ahead > 0) {
          for (const std::uint32_t i : cards) {
            const auto p = screen_.card_at(*now.frame, a.nodes[i].world, at[0], at[1]);
            if (p && (*p)[2] < ahead * (1 - 1e-9) && covers(i, {(*p)[0], (*p)[1]})) sheet.emplace(i, Point{(*p)[0], (*p)[1]}), ahead = (*p)[2];
          }
          if (solid = screen_.solid_at(*now.frame, at[0], at[1]); solid && !(solid->ahead < ahead)) solid.reset();
        }
        if (!sheet && !solid) continue;
        const std::uint32_t i = solid ? solid->node : sheet->first;
        if (there(next, i) < kThere) continue;
        if (const auto to = solid ? screen_.seen(*next.frame, *solid) : seen(next, i, sheet->second)) ways.push_back(way(at, *to)), take(i, ways.back());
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
      using K = eval::NodeGeometry::Kind;
      const eval::EvaluatedNode &m = a.nodes[i], &n = b.nodes[i];
      const bool drawing = flat(m) || card(m);
      if (!drawing && m.geometry.kind != K::Mesh && m.geometry.kind != K::Kernel) continue;
      if (m.geometry.kind == K::Trail || m.bounds.empty() || n.bounds.empty() || e_.unpainted[i] || screen_.copied(i)) continue;
      if (drawing ? inked(now, i) < kThere || inked(next, i) < kThere : there(now, i) < kThere || there(next, i) < kThere) continue;
      if (flat(m))
        if (const auto at = screen_.flat(*now.frame, i); !at || inked(now, i) * at->shows < kThere) continue;
      double size = 0, later = 0;
      const auto from = middle(now, i, size), to = middle(next, i, later);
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
        const auto front = screen_.solid_at(*now.frame, g.from[0], g.from[1]);
        if (front && front->node == g.node) {
          const auto to = screen_.seen(*next.frame, *front);
          if (!to) continue;
          by = way(g.from, *to);
        } else if ((front && front->ahead < g.from[2]) || screen_.eye_in(*now.frame, a.nodes[g.node].bounds)) {
          continue;
        }
      }
      take(g.node, by);
    }
    out.part = which < 0 ? 0 : float(fastest);
    out.which = which;
  }

  // The middle of a node's box where it is seen, and how large it is there.
  std::optional<Seen> middle(const Look& l, std::uint32_t i, double& size) const {
    const eval::EvaluatedNode& n = l.scene().nodes[i];
    const bool drawing = flat(n) || card(n);
    const eval::Bounds& x = drawing ? n.local_bounds : n.bounds;
    const std::array<double, 3> middle{(x.min[0] + x.max[0]) / 2, (x.min[1] + x.max[1]) / 2, (x.min[2] + x.max[2]) / 2};
    if (!std::isfinite(middle[0] + middle[1] + middle[2])) return std::nullopt;
    const auto at = [&](double u, double v, double w) { return drawing ? seen(l, i, {u, v}) : screen_.seen(*l.frame, std::array<double, 3>{u, v, w}); };
    const auto p = at(middle[0], middle[1], middle[2]), q = at(x.max[0], x.max[1], x.max[2]);
    size = p && q ? 2 * std::hypot((*q)[0] - (*p)[0], (*q)[1] - (*p)[1]) : 0;
    return p;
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

Motion motion(const S::ScenePackage& package, const eval::SceneEvaluator& evaluator, std::int64_t first, std::int64_t last) {
  const S::Composition* c = package.composition();
  if (!c || !c->nodes() || !c->nodes()->size() || !c->frame_size()) return {};
  return Looking(package, evaluator).run(first, last);
}

}  // namespace palladion::daemon::lint
