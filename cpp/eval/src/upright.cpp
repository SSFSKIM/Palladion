#include "palladion/eval/upright.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <set>
#include <thread>

#include "palladion/eval/scene.h"
#include "scene_impl.h"

namespace palladion::eval {
namespace {

constexpr double kPi = std::numbers::pi, kTurn = 2 * kPi;
constexpr double kClose = 80 * kPi / 180, kAbove = 85 * kPi / 180;  // from here on `home` counts, from there it alone
constexpr double kLevel = 50 * kPi / 180, kSteep = 75 * kPi / 180;  // to there an upright picture turns as it does; from here it need not
constexpr double kStiff = .05;       // how little the picture turns while the view does
constexpr double kHair = 1e-7;       // of a radian: how much of a turn a standing view counts as
constexpr double kHeld = 1e10;       // a stop's weight
constexpr double kOpen = .3;         // that of a shot's first and last moment, where it doesn't stand then
constexpr double kStands = .001;     // radians a second: no slower view counts as turning
constexpr double kSlow = .04;        // nor one so much slower than the move is at its fastest, as an eased one starts and ends
constexpr double kUnseen = 1e-5;     // radians: no roll

using Vec3 = std::array<double, 3>;
double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double wrapped(double a) { return std::remainder(a, kTurn); }
double nearest(double a, double by) { return a + kTurn * std::round((by - a) / kTurn); }

Vec3 back_of(const UprightLook& l) {
  const double c = std::cos(l.elevation);
  return {c * std::cos(l.azimuth), c * std::sin(l.azimuth), std::sin(l.elevation)};
}
double angle(const Vec3& a, const Vec3& b) {
  const Vec3 c = cross(a, b);
  return std::atan2(std::sqrt(dot(c, c)), dot(a, b));
}
double side(const UprightLook& l) { return std::sin(l.elevation) < 0 ? -1 : 1; }

/// How far above or below it is, up to a right angle.
double steep(const UprightLook& l) { return std::asin(std::min(std::abs(std::sin(l.elevation)), 1.)); }
double eased(double x, double from, double to) {
  const double k = std::clamp((x - from) / (to - from), 0., 1.);
  return k * k * (3 - 2 * k);
}
/// How much `home` counts: 0 below kClose, 1 above kAbove.
double near_by(const UprightLook& l) { return l.said ? 0 : eased(steep(l), kClose, kAbove); }

/// From one moment to the next: how far the view turns, and the roll that keeps the picture as it was.
struct Link {
  double turns = 0, keeps = 0;
};
Link link(const UprightLook& a, const UprightLook& b) {
  const Vec3 from = back_of(a), to = back_of(b);
  const Vec3 right{-std::sin(a.azimuth), std::cos(a.azimuth), 0};
  // The least turn that takes `from` to `to`, on `right`.
  const Vec3 axis = cross(from, to);
  const double c = dot(from, to);
  Vec3 moved = right;
  if (c > -1 + 1e-12) {
    const Vec3 x = cross(axis, right);
    const double along = dot(axis, right) / (1 + c);
    for (int k = 0; k < 3; ++k) moved[k] = c * right[k] + x[k] + along * axis[k];
  }
  const double ca = std::cos(b.azimuth), sa = std::sin(b.azimuth), ce = std::cos(b.elevation), se = std::sin(b.elevation);
  const Vec3 level{-sa, ca, 0}, up{-se * ca, -se * sa, ce};
  Link out{angle(from, to), -std::atan2(dot(moved, up), dot(moved, level))};
  out.keeps = nearest(out.keeps, side(b) * wrapped(b.azimuth - a.azimuth));
  if (a.said && b.said) return {std::hypot(out.turns, wrapped(b.roll - a.roll - out.keeps)), 0};  // the author's own
  out.keeps *= eased(std::max(steep(a), steep(b)), kLevel, kSteep);
  return out;
}

/// What a picture that stands is rolled by, `upright` and `home` being that of the two.
double standing(double k, double upright, double home) {
  const double off = home - upright;
  return upright + (k > 0 ? std::atan2(k * std::sin(off), 1 - k + k * std::cos(off)) : 0);
}

/// One stretch of the film.
class Stretch {
 public:
  Stretch(std::span<const UprightLook> looks, std::span<const Link> links) : looks_(looks), links_(links) {}

  /// The azimuths by which the picture stands at each of [first, last]. `starts`, `ends`: the film or a shot does so there.
  std::vector<double> solve(std::size_t first, std::size_t last, bool starts, bool ends) const {
    // Between upright and `home` there are two ways round wherever one goes over into the other, and the nearer one there may
    // be the longer in all: the picture lags behind, and the way may come back at once. So another is taken where it is less.
    std::vector<int> ways;
    Found best = solve(first, last, starts, ends, ways);
    for (int round = 0; round < 4; ++round) {
      bool better = false;
      for (std::size_t j = 0; j < ways.size(); ++j)
        for (const int by : {-1, 1}) {
          std::vector<int> other = ways;
          other[j] += by;
          if (Found found = solve(first, last, starts, ends, other); found.effort < best.effort * (1 - 1e-6)) {
            best = std::move(found), ways = std::move(other);
            better = true;
          }
        }
      if (!better) break;
    }
    return std::move(best.up);
  }

  /// Whether it stands at `i`, as it would had it always stood there: not where the two ways to be up are at odds.
  bool settles(std::size_t i) const {
    const UprightLook& l = looks_[i];
    const double k = near_by(l);
    return l.stop && (k < .02 || k > .98 || std::cos(l.azimuth - l.home) > 0);
  }
  bool near(std::size_t first, std::size_t last) const {
    for (std::size_t i = first; i <= last; ++i)
      if (near_by(looks_[i]) > 0) return true;
    return false;
  }

 private:
  struct Found {
    std::vector<double> up;
    double effort = 0;  // what the solution is the least of
  };
  struct Pull {
    std::size_t at;
    double weight, to;
  };

  /// `ways`: at each going over between the two, how many turns more than the nearer way; made longer where there are more.
  Found solve(std::size_t first, std::size_t last, bool starts, bool ends, std::vector<int>& ways) const {
    const std::size_t n = last - first + 1;
    std::vector<Pull> pulls;
    std::size_t over = 0;
    const auto way = [&] {
      if (over == ways.size()) ways.push_back(0);
      return kTurn * ways[over++];
    };
    std::vector<double> azimuth(n), main(n, 0), beside(n, 0), right(n, 0), out(n), stands(n, NAN);
    double upright = 0, home = 0, off = 0;
    bool inside = false;
    const auto pull = [&](std::size_t i, double weight, double to) {
      main[i] += weight, right[i] += weight * to;
      pulls.push_back({i, weight, to});
    };
    for (std::size_t i = 0; i < n; ++i) {
      const UprightLook& l = looks_[first + i];
      azimuth[i] = i == 0 ? wrapped(l.azimuth) : azimuth[i - 1] + wrapped(l.azimuth - looks_[first + i - 1].azimuth);
      const double k = near_by(l), own = side(l) * (azimuth[i] - l.home);
      if (k > 0) {
        // The turn of `home` that is nearest to where the way comes in; the upright one nearest to where it goes out.
        if (!inside) off = nearest(own, upright) + (i > 0 ? way() : 0) - own;
        else if (const UprightLook& was = looks_[first + i - 1]; was.home != l.home || side(was) != side(l)) off = nearest(own, home) - own;
        inside = true;
        home = own + off;
        if (std::abs(home - upright) > kPi + 1e-6) upright = nearest(0, home);
      } else {
        if (inside) upright += way();
        inside = false;
        home = upright;
      }
      const double before = i > 0 ? links_[first + i - 1].turns : 0, after = i + 1 < n ? links_[first + i].turns : 0;
      const double turns = (before + after) / 2;
      const double level = std::abs(std::cos(l.elevation)) / std::max(std::abs(std::sin(l.elevation)), .01);
      pull(i, turns * (l.said ? std::max(level * level, .5) : level * level * (1 - k)), upright);
      pull(i, turns * k, home);
      pull(i, 1e-9, standing(k, upright, home));
      if (i == 0 || i + 1 == n) {
        const bool shot = i == 0 ? starts : ends;
        if (settles(first + i)) pull(i, kHeld, stands[i] = standing(k, upright, home));
        else if (shot) pull(i, kOpen, standing(k, upright, home));
      }
    }
    for (std::size_t i = 0; i + 1 < n; ++i) {
      const Link& l = links_[first + i];
      const double stiff = kStiff / std::max(l.turns, kHair);
      main[i] += stiff, main[i + 1] += stiff, beside[i] = -stiff;
      right[i] -= stiff * l.keeps, right[i + 1] += stiff * l.keeps;
    }
    for (std::size_t i = 1; i < n; ++i) {
      const double w = beside[i - 1] / main[i - 1];
      main[i] -= w * beside[i - 1], right[i] -= w * right[i - 1];
    }
    for (std::size_t i = n; i-- > 0;) {
      right[i] = std::isnan(stands[i]) ? (right[i] - (i + 1 < n ? beside[i] * right[i + 1] : 0)) / main[i] : stands[i];
      out[i] = azimuth[i] - side(looks_[first + i]) * right[i];
    }
    double effort = 0;
    for (const Pull& p : pulls) effort += p.weight * (right[p.at] - p.to) * (right[p.at] - p.to);
    for (std::size_t i = 0; i + 1 < n; ++i) {
      const double rolls = right[i + 1] - right[i] - links_[first + i].keeps;
      effort -= beside[i] * rolls * rolls;
    }
    return {std::move(out), effort};
  }

  std::span<const UprightLook> looks_;
  std::span<const Link> links_;
};

}  // namespace

std::vector<UprightRow> hold_upright(std::span<const UprightLook> looks, double seconds, std::int64_t first) {
  std::vector<UprightRow> out(looks.size());
  std::vector<Link> links(looks.size());
  for (std::size_t i = 0; i + 1 < looks.size(); ++i)
    if (!looks[i + 1].cut) links[i] = link(looks[i], looks[i + 1]);
  const Stretch stretch(looks, links);
  const auto put = [&](std::size_t i, double up) {
    const double roll = wrapped(looks[i].azimuth - up);
    if (near_by(looks[i]) == 0 && std::abs(roll) < kUnseen) return;
    const auto rounded = [](double v) { return std::round(v * 0x1p40) * 0x1p-40; };
    out[i] = {rounded(std::cos(up)), rounded(std::sin(up)), 1};
  };
  const std::int64_t half = std::max<std::int64_t>(2, std::llround(kUprightReach / 2 / seconds));  // of a window
  for (std::size_t a = 0; a < looks.size();) {
    std::size_t b = a;
    while (b + 1 < looks.size() && !looks[b + 1].cut && (b == a || !stretch.settles(b))) ++b;
    const bool starts = a == 0 || looks[a].cut, ends = b + 1 == looks.size() || looks[b + 1].cut;
    if (b == a && !starts) {  // the last of a shot, a stop that the stretch before has
      ++a;
      continue;
    }
    if (stretch.near(a, b)) {
      if (std::int64_t(b - a) <= 2 * half) {
        const std::vector<double> up = stretch.solve(a, b, starts, ends);
        for (std::size_t i = a; i <= b; ++i) put(i, up[i - a]);
      } else {
        // In windows that overlap by half, each at a fixed place in the film; from one to the next as the view turns.
        std::vector<double> held;
        std::size_t from = a;
        const auto at = [&](std::int64_t k) { return std::size_t(std::clamp(k * half - first, std::int64_t(a), std::int64_t(b))); };
        for (std::int64_t w = (first + std::int64_t(a)) / half; at(w - 1) < b; ++w) {
          const std::size_t lo = at(w - 1), hi = at(w + 1);
          if (lo == hi) continue;
          std::vector<double> up;
          if (stretch.near(lo, hi)) {
            up = stretch.solve(lo, hi, starts && lo == a, ends && hi == b);
          } else {
            for (std::size_t i = lo; i <= hi; ++i) up.push_back(looks[i].azimuth);
          }
          if (held.empty()) {
            held = std::move(up), from = lo;
            continue;
          }
          const std::size_t until = from + held.size() - 1;  // the two have [lo, until]
          double all = 0, so_far = 0;
          for (std::size_t i = lo; i < until; ++i) all += links[i].turns;
          for (std::size_t i = from; i <= until; ++i) {
            if (i <= lo) {
              put(i, held[i - from]);
              continue;
            }
            so_far += links[i - 1].turns;
            put(i, held[i - from] + (all > 0 ? so_far / all : 1) * wrapped(up[i - lo] - held[i - from]));
          }
          held = std::move(up), from = lo;
          held.erase(held.begin(), held.begin() + std::ptrdiff_t(until - lo));
          from = until;
        }
        for (std::size_t i = 0; i < held.size(); ++i) put(from + i, held[i]);
      }
    }
    a = b + 1 < looks.size() && !looks[b + 1].cut ? b : b + 1;  // a stop is the end of one and the start of the next
  }
  return out;
}

std::vector<std::uint32_t> plan_uprights(const schema::ScenePackage& package) {
  std::vector<std::uint32_t> out;
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i)
    if (const auto* c = nodes->Get(i)->kind_as_Camera(); c && c->upright() && !c->upright()->made()) out.push_back(i);
  return out;
}

namespace {

constexpr std::int64_t kFine = 8;  // moments a frame

/// The scene's values that a camera goes by, at any instant, with nothing else of it evaluated.
class Goes {
 public:
  Goes(const SceneEvaluator::Impl& e, const schema::Upright& u) : e_(e), of_{u.azimuth(), u.elevation(), u.home(), u.said()} {
    if (u.roll() != 0xFFFFFFFFu) of_.push_back(u.roll());
    constexpr auto value = schema::PropertyId::Value;
    if (!e.clip_graph) {  // nothing reads anything
      for (std::uint32_t s = 0; s < e.order.size(); ++s)
        if (e.order[s].property == value && std::ranges::find(of_, e.order[s].node) != of_.end()) steps_.push_back(s);
    } else {
      const ReadGraph& graph = e.clip_graph->steps();
      std::vector<char> seen(graph.order.size(), 0);
      std::vector<std::uint32_t> stack;
      for (const std::uint32_t n : of_) stack.push_back(graph.position[step_index(n, EvalStep::Kind::Property, value)]);
      while (!stack.empty()) {
        const std::uint32_t s = stack.back();
        stack.pop_back();
        if (seen[s]) continue;
        seen[s] = 1;
        waits_.push_back(graph.order[s]);
        if (e.order_of[s] >= 0) steps_.push_back(std::uint32_t(e.order_of[s]));
        stack.insert(stack.end(), graph.waits[s].begin(), graph.waits[s].end());
      }
      std::ranges::sort(steps_);
    }
    scene_ = e.blank_scene(0);
  }

  UprightLook at(std::int64_t t, bool left = false) { return at(scene_, t, left); }
  /// At each of many moments, on several threads where they are many: each is a value of its moment alone.
  std::vector<UprightLook> at(std::span<const std::int64_t> times) const {
    std::vector<UprightLook> out(times.size());
    const std::size_t threads = std::clamp<std::size_t>(times.size() / 1000, 1, std::clamp(std::thread::hardware_concurrency(), 1u, 16u));
    const auto run = [&](std::size_t k) {
      EvaluatedScene scene = e_.blank_scene(0);
      for (std::size_t i = times.size() * k / threads; i < times.size() * (k + 1) / threads; ++i) out[i] = at(scene, times[i], false);
    };
    std::vector<std::thread> pool;
    for (std::size_t k = 1; k < threads; ++k) pool.emplace_back(run, k);
    run(0);
    for (std::thread& t : pool) t.join();
    return out;
  }

  /// The frames at which a clip starts or ends that any of it follows, sorted.
  std::vector<std::int64_t> turns() const {
    std::set<std::int64_t> out;
    for (const EvalStep& s : waits_)
      if (const std::int32_t t = s.kind == EvalStep::Kind::Property ? e_.clip_graph->track_of(s.node, s.property) : -1; t >= 0)
        for (const auto& c : e_.clip_graph->tracks()[std::size_t(t)].clips) out.insert({c.start, c.end});
    return {out.begin(), out.end()};
  }
  /// Whether all that it follows is there before the layout.
  bool goes_by_no_layout() const {
    return std::ranges::all_of(waits_, [&](const EvalStep& s) {
      if (s.kind == EvalStep::Kind::Property) return true;
      if (s.kind != EvalStep::Kind::Transform) return false;
      const auto& nodes = *e_.pkg->composition()->nodes();
      for (std::int32_t i = std::int32_t(s.node); i >= 0; i = nodes.Get(std::uint32_t(i))->parent()) {
        const schema::Node& n = *nodes.Get(std::uint32_t(i));
        const auto kind = n.kind_type();
        if (n.layout_item() || n.avoid() || !(kind == schema::NodeKind::Group || kind == schema::NodeKind::Surface || kind == schema::NodeKind::Light))
          return false;
      }
      return true;
    });
  }
  const std::vector<std::uint32_t>& of() const { return of_; }

 private:
  UprightLook at(EvaluatedScene& scene, std::int64_t t, bool left) const {
    for (const std::uint32_t s : steps_) scene.nodes[e_.order[s].node] = e_.blank;
    std::ranges::fill(scene.has_read, 0);
    scene.in_frame.clear();
    scene.time = t;
    const StepScene view(scene);
    const Activation activation = left ? Activation{t, nullptr, true} : Activation{};
    for (const std::uint32_t s : steps_) e_.run_step(view, s, t, activation);
    const auto value = [&](std::size_t k) { return scene.nodes[of_[k]][schema::PropertyId::Value][0]; };
    return {.azimuth = value(0), .elevation = value(1), .home = value(2), .roll = of_.size() > 4 ? value(4) : 0, .said = value(3) > .5};
  }

  const SceneEvaluator::Impl& e_;
  std::vector<std::uint32_t> of_;
  std::vector<EvalStep> waits_;
  std::vector<std::uint32_t> steps_;
  EvaluatedScene scene_;
};

std::vector<std::uint8_t> table_of(Goes& goes, const FrameGrid& grid, std::int64_t frames) {
  const std::int64_t frame = grid.frame_start(1), step = frame / kFine, bit = std::max<std::int64_t>(step / 64, 1);
  const double seconds = FrameGrid::seconds(step);
  const auto moment = [&](std::int64_t k) { return grid.frame_start(k / kFine) + k % kFine * step; };
  // Where a clip starts or ends the camera may stop, or cut to another shot.
  std::vector<char> bound(std::size_t(frames) + 1, 0), cut(bound);
  for (const std::int64_t f : goes.turns())
    if (f >= 0 && f <= frames) bound[std::size_t(f)] = 1;
  std::vector<std::int64_t> times;
  for (std::int64_t f = 0; f <= frames; ++f) times.push_back(grid.frame_start(f));
  const std::vector<UprightLook> at = goes.at(times);
  const auto close = [](const UprightLook& a, const UprightLook& b) {
    if (a.said && b.said) return false;
    return std::max(steep(a), steep(b)) + angle(back_of(a), back_of(b)) / 2 > kClose;
  };
  std::vector<std::pair<std::int64_t, std::int64_t>> parts;  // of the film's moments, [first, last]
  const std::int64_t reach = std::int64_t(std::ceil(kUprightReach / seconds)) + 2 * kFine;
  for (std::int64_t f = 0; f < frames; ++f) {
    UprightLook next = at[std::size_t(f) + 1];
    if (bound[std::size_t(f) + 1]) {
      const UprightLook left = goes.at(grid.frame_start(f + 1), true);
      const double jumps = angle(back_of(left), back_of(next));
      if (jumps > 1e-6 || (next.said && std::max(std::abs(wrapped(next.azimuth - left.azimuth)), std::abs(wrapped(next.roll - left.roll))) > 1e-6)) cut[std::size_t(f) + 1] = 1;
      if (cut[std::size_t(f) + 1]) next = left;
    }
    if (!close(at[std::size_t(f)], next)) continue;
    const std::int64_t a = std::max<std::int64_t>(f * kFine - reach, 0), b = std::min((f + 1) * kFine + reach, frames * kFine);
    if (!parts.empty() && a <= parts.back().second) parts.back().second = std::max(parts.back().second, b);
    else parts.push_back({a, b});
  }
  std::vector<UprightRow> rows;
  std::int64_t first = 0;  // of `rows`
  for (const auto& [a, b] : parts) {
    times.clear();
    for (std::int64_t k = a; k <= b; ++k) times.push_back(moment(k));
    std::vector<UprightLook> looks = goes.at(times);
    for (std::int64_t k = a + 1; k <= b; ++k) looks[std::size_t(k - a)].cut = k % kFine == 0 && cut[std::size_t(k / kFine)];
    const auto speed = [&](const UprightLook& x, const UprightLook& y, std::int64_t over) { return link(x, y).turns / FrameGrid::seconds(over); };
    std::vector<double> speeds(looks.size(), 0);  // from each to the next
    for (std::size_t i = 0; i + 1 < looks.size(); ++i)
      if (!looks[i + 1].cut) speeds[i] = speed(looks[i], looks[i + 1], step);
    const auto fastest = [&](std::int64_t i, std::int64_t by) {  // from `i` on, or back, as far as the next start or end
      double most = 0;
      for (std::int64_t n = 0, j = by > 0 ? i : i - 1; n < std::llround(kUprightReach / 2 / seconds) && j >= 0 && j < std::int64_t(speeds.size()); ++n, j += by) {
        most = std::max(most, speeds[std::size_t(j)]);
        if (const std::int64_t k = a + j + (by > 0); k % kFine == 0 && bound[std::size_t(k / kFine)]) break;
      }
      return most;
    };
    for (std::int64_t i = 0; i < std::int64_t(looks.size()); ++i) {
      UprightLook& l = looks[std::size_t(i)];
      const std::int64_t k = a + i, t = moment(k);
      const bool from = i > 0 && !l.cut, on = i + 1 < std::int64_t(looks.size()) && !looks[std::size_t(i) + 1].cut;
      if (k % kFine == 0 && bound[std::size_t(k / kFine)]) {  // on either side alone, just beside it: a move may begin or end at once
        l.stop = (from && speed(goes.at(t - bit), goes.at(t, true), bit) < std::max(kStands, kSlow * fastest(i, -1))) ||
                 (on && speed(goes.at(t), goes.at(t + bit), bit) < std::max(kStands, kSlow * fastest(i, 1)));
      } else {
        l.stop = (from || on) && (!from || speeds[std::size_t(i) - 1] < kStands) && (!on || speeds[std::size_t(i)] < kStands);
      }
    }
    std::vector<UprightRow> of = hold_upright(looks, seconds, a);
    if (rows.empty()) first = a;
    rows.resize(std::size_t(a - first));
    rows.insert(rows.end(), of.begin(), of.end());
  }
  while (rows.size() > 2 && rows.back().share == 0 && rows[rows.size() - 2].share == 0) rows.pop_back();
  std::size_t none = 0;
  while (none + 2 < rows.size() && rows[none].share == 0 && rows[none + 1].share == 0) ++none;
  rows.erase(rows.begin(), rows.begin() + std::ptrdiff_t(none)), first += std::int64_t(none);
  if (rows.size() < 2) rows.resize(2);
  std::vector<double> values;
  for (const UprightRow& r : rows) values.insert(values.end(), {r.x, r.y, r.share});
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(schema::CreateSampledFunctionDirect(fbb, FrameGrid::seconds(moment(first)),
                                                 FrameGrid::seconds(moment(first + std::int64_t(rows.size()) - 1)), 3, &values));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

}  // namespace

std::optional<std::vector<UprightBaked>> bake_uprights(const ir::Container& package, std::span<const std::uint32_t> nodes,
                                                       bool before_layout, ir::Diagnostics& diagnostics) {
  EvaluatorOptions options;
  options.defer_missing_bakes = true;
  ir::Diagnostics early;  // before the layout a scene may be no scene yet
  const auto evaluator = SceneEvaluator::create(package, before_layout ? early : diagnostics, options);
  if (!evaluator) return before_layout ? std::optional(std::vector<UprightBaked>{}) : std::nullopt;
  const SceneEvaluator::Impl& e = impl_of(*evaluator);
  std::vector<UprightBaked> out;
  for (const std::uint32_t n : nodes) {
    const schema::Upright& u = *e.pkg->composition()->nodes()->Get(n)->kind_as_Camera()->upright();
    Goes goes(e, u);
    if (!e.reach->chains(goes.of()).to(u.lean()).empty()) {
      const auto& node = *e.pkg->composition()->nodes()->Get(n);
      ir::Diagnostic& d = diagnostics.add(ir::code("EXPR_READ_CYCLE"),
                                          "node " + std::to_string(n) + ": where the camera stands follows how its own picture is rolled "
                                          "near straight above, which follows where it stands");
      d.node_id = node.id();
      if (const auto* p = node.provenance()) {
        if (p->file()) d.file = p->file()->str();
        d.line = p->line();
      }
      return std::nullopt;
    }
    ir::Diagnostics later;
    if (before_layout && !goes.goes_by_no_layout()) continue;
    if (!e.missing_bakes(goes.of(), later)) continue;
    out.push_back({n, table_of(goes, evaluator->grid(), std::max<std::int64_t>(evaluator->duration(), 1))});
  }
  return out;
}

}  // namespace palladion::eval
