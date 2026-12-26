// Names near their places, each in one of a few seats round its own that goes with it; and names on their places.
#include <array>
#include <limits>
#include <numeric>

#include "plan_impl.h"

namespace palladion::names {
namespace {

constexpr double kSeatChange = 1;   // what a change of seats costs, in the seconds of the costs below
constexpr double kNone = 2.5;       // no name at all
constexpr double kShelf = .22;      // from where the leader turns to the words
constexpr double kOutward = .55;    // a seat towards the thing's middle and not away from it: twice this
constexpr double kLong = .35;       // a unit of leader
constexpr double kOnThing = 1;      // words wholly on the thing
constexpr double kPast = 20;        // a unit past the area
constexpr double kTouch = 40;       // a square unit of another's words, and as much again for any touch
constexpr double kCross = 3;        // a leader over another
constexpr double kThrough = 4;      // a leader through another's words
constexpr double kMark = 2;         // words over another's place
constexpr double kPointsAt = 3.5;   // a leader as good as through another's place: it seems to be that one's, and no name is better
constexpr double kByMark = .16;     // that near
constexpr double kGlide = 1.2;      // from seat to seat on one side no farther than this a name moves over, in sight
constexpr double kSmall = 3;        // Stand::On: words past their circle, by their half diagonal over its radius

struct Seat {
  double x = 0, y = 0;  // from the place to where the leader turns
};

const std::vector<Seat>& seats() {
  static const std::vector<Seat> all = [] {
    std::vector<Seat> s;
    const double c = .6691306063588582, n = .7431448254773942;  // of 48 degrees
    for (const double l : {.55, .95, 1.5})
      for (const int sx : {1, -1})
        for (const int sy : {1, -1}) s.push_back({sx * c * l, sy * n * l});
    for (const double l : {.6, 1.1})
      for (const int sx : {1, -1}) s.push_back({sx * l, 0});
    return s;
  }();
  return all;
}

Area words_at(const Vec2& p, const Seat& s, const Word& w, bool on) {
  if (on) return {p[0] - w.width / 2, p[1] - w.height / 2, p[0] + w.width / 2, p[1] + w.height / 2};
  const double x = p[0] + s.x + (s.x > 0 ? kShelf : -kShelf), y = p[1] + s.y;
  return {s.x > 0 ? x : x - w.width, y - w.height / 2, s.x > 0 ? x + w.width : x, y + w.height / 2};
}
double touch(const Area& a, const Area& b, double gap) {
  const double x = std::min(a.right, b.right) - std::max(a.left, b.left) + gap, y = std::min(a.high, b.high) - std::max(a.low, b.low) + gap;
  return x > 0 && y > 0 ? x * y : 0;
}
bool in(const Area& a, const Vec2& p, double more) {
  return p[0] > a.left - more && p[0] < a.right + more && p[1] > a.low - more && p[1] < a.high + more;
}
double from_line(const Vec2& x, const Vec2& p, const Vec2& q) {
  const double u = q[0] - p[0], v = q[1] - p[1], k = std::clamp(((x[0] - p[0]) * u + (x[1] - p[1]) * v) / std::max(u * u + v * v, 1e-12), 0., 1.);
  return std::hypot(p[0] + k * u - x[0], p[1] + k * v - x[1]);
}
bool through(const Vec2& p, const Vec2& q, const Area& a) {
  return in(a, p, 0) || in(a, q, 0) || cross(p, q, {a.left, a.low}, {a.right, a.high}) || cross(p, q, {a.left, a.high}, {a.right, a.low});
}

/// How much of a rectangle the thing covers, by sums over its cells.
class Covered {
 public:
  Covered(const Cover& c, const Area& frame) : wide_(c.wide), tall_(c.tall), frame_(frame), sums_((c.wide + 1) * (c.tall + 1)) {
    for (std::size_t y = 0; y < tall_; ++y)
      for (std::size_t x = 0; x < wide_; ++x)
        at(x + 1, y + 1) = c.cells[y * wide_ + x] + at(x, y + 1) + at(x + 1, y) - at(x, y);
  }
  double share(const Area& a) const {
    const auto cell = [](double v, double low, double high, std::size_t n) {
      return std::size_t(std::clamp(std::lround((v - low) / (high - low) * double(n)), 0l, long(n)));
    };
    const std::size_t x0 = cell(a.left, frame_.left, frame_.right, wide_), x1 = cell(a.right, frame_.left, frame_.right, wide_);
    const std::size_t y0 = cell(a.low, frame_.low, frame_.high, tall_), y1 = cell(a.high, frame_.low, frame_.high, tall_);
    if (x1 <= x0 || y1 <= y0) return 0;
    return double(at(x1, y1) + at(x0, y0) - at(x0, y1) - at(x1, y0)) / double((x1 - x0) * (y1 - y0));
  }

 private:
  std::uint32_t& at(std::size_t x, std::size_t y) { return sums_[y * (wide_ + 1) + x]; }
  std::uint32_t at(std::size_t x, std::size_t y) const { return sums_[y * (wide_ + 1) + x]; }
  std::size_t wide_, tall_;
  Area frame_;
  std::vector<std::uint32_t> sums_;
};

/// What stands somewhere at a weighed moment.
struct Taken {
  bool there = false, leads = false;
  Area words;
  Vec2 from{}, turn{};  // of its leader
};

}  // namespace

void beside(const Take& take, Pieces& out) {
  const Shot& shot = *take.shot;
  const bool on = shot.stand == Stand::On;
  const std::vector<Seat> choices = on ? std::vector<Seat>{{}} : seats();
  const std::size_t none = choices.size(), n = shot.words.size(), moments = take.weighed(), step = take.step;
  const double dt = double(step) / take.rate();
  std::vector<Covered> cover;
  if (!on && !shot.cover.empty())
    for (std::size_t m = 0; m < moments; ++m) cover.emplace_back(shot.cover[take.first + m * step], shot.area);
  std::vector<Vec2> middles(moments);
  for (std::size_t m = 0; m < moments; ++m) {
    const Area& r = take.reach[m * step];
    middles[m] = {(r.left + r.right) / 2, (r.low + r.high) / 2};
  }
  middles = bell(middles, .5 / dt);

  // On its place a name rides exactly with it, and beside it hardly smoothed.
  std::vector<std::vector<Vec2>> at(n);
  for (std::size_t w = 0; w < n; ++w) at[w] = take.near[w];

  // What was planned before stands, and each of these is chosen given all chosen so far, the first with the first
  // choice; then each once more, given all others.
  std::vector<std::vector<Taken>> taken(n + shot.others.size(), std::vector<Taken>(moments));
  for (std::size_t o = 0; o < shot.others.size(); ++o)
    for (const Piece& p : shot.others[o]->pieces)
      for (std::size_t m = 0; m < moments; ++m) {
        const std::size_t t = take.first + m * step;
        if (t < p.shown.first || t >= p.shown.last) continue;
        const Vec2 q = p.where(double(t));
        const Word& w = *shot.other_words[o];
        const double x = p.side > 0 ? q[0] : p.side < 0 ? q[0] - w.width : q[0] - w.width / 2;
        taken[n + o][m] = {true, false, {x, q[1] - w.height / 2, x + w.width, q[1] + w.height / 2}, q, q};
      }
  // The seats of each word's stretches, from the moment in which the stretch begins: two may share one.
  std::vector<std::vector<std::vector<std::size_t>>> chosen(n);
  for (int sweep = 0; sweep < 2; ++sweep)
    for (std::size_t w = 0; w < n; ++w) {
      const Word& word = shot.words[w];
      for (std::size_t m = 0; m < moments; ++m) taken[w][m].there = false;
      chosen[w].clear();
      for (const auto& [first, last] : take.on[w]) {
        const std::size_t from = first / step, until = std::min((last + step - 1) / step, moments);
        std::vector<double> costs;
        for (std::size_t m = from; m < until; ++m) {
          const std::size_t t = m * step;
          const Vec2 p = at[w][t];
          const double ox = p[0] - middles[m][0], oy = p[1] - middles[m][1], far = std::max(std::hypot(ox, oy), .4);
          for (const Seat& s : choices) {
            const Area box = words_at(p, s, word, on);
            const Vec2 turn{p[0] + s.x, p[1] + s.y};
            const double length = std::hypot(s.x, s.y);
            double c = kPast * (std::max(shot.area.left - box.left, 0.) + std::max(box.right - shot.area.right, 0.) +
                                std::max(shot.area.low - box.low, 0.) + std::max(box.high - shot.area.high, 0.));
            if (on) {
              const auto& room = word.places[0].room;
              if (!room.empty()) c += std::hypot(word.width, word.height) / 2 > room[take.first + t] ? kSmall : 0;
            } else {
              c += kOutward * (1 - (ox * s.x + oy * s.y) / far / length) + kLong * length;
              if (!cover.empty()) c += kOnThing * cover[m].share(box);
            }
            for (std::size_t o = 0; o < taken.size(); ++o) {
              const Taken& q = taken[o][m];
              if (o == w || !q.there) continue;
              if (const double a = touch(box, q.words, shot.gap); a > 0) c += kTouch * a + kMark;
              if (on) continue;
              if (q.leads && cross(p, turn, q.from, q.turn)) c += kCross;
              if (through(p, turn, q.words)) c += kThrough;
              if (q.leads && through(q.from, q.turn, box)) c += kThrough;
            }
            for (std::size_t o = 0; o < n; ++o) {
              if (o == w || shot.words[o].places.empty()) continue;
              const Vec2& x = at[o][t];
              const bool under = in(box, x, .06), by = !on && from_line(x, p, turn) < kByMark && std::hypot(x[0] - p[0], x[1] - p[1]) > kByMark;
              if (!under && !by) continue;
              for (const auto& [a, b] : take.on[o])
                if (t >= a && t < b) c += by ? kPointsAt : kMark;
            }
            costs.push_back(c * dt);
          }
          costs.push_back(kNone * dt);
        }
        const auto way = course(costs, choices.size() + 1, kSeatChange);
        for (std::size_t k = 0; k < way.size(); ++k) {
          const std::size_t m = from + k;
          if (way[k] == none) continue;
          const Vec2 p = at[w][m * step];
          const Seat& s = choices[way[k]];
          taken[w][m] = {true, !on, words_at(p, s, word, on), p, {p[0] + s.x, p[1] + s.y}};
        }
        chosen[w].push_back(way);
      }
    }

  // A name's stretches, each in one seat.
  struct Stay {
    std::size_t first, last, seat;
    bool after = false, glides = false;  // it stood in another seat until then, and moves over from it
  };
  std::vector<std::vector<Stay>> stays(n);
  for (std::size_t w = 0; w < n; ++w)
    for (std::size_t r = 0; r < take.on[w].size(); ++r)
      for (std::size_t first = take.on[w][r].first, last = take.on[w][r].second, t = first; t < last;) {
        const auto seat = [&, &way = chosen[w][r]](std::size_t at) { return way[std::min(at / step - first / step, way.size() - 1)]; };
        const std::size_t now = seat(t);
        std::size_t end = t;
        while (end < last && seat(end) == now) ++end;
        if (now != none) {
          const bool after = t > first && !stays[w].empty() && stays[w].back().last == t;
          stays[w].push_back({t, end, now, after, false});
          if (after) {
            const Seat &a = choices[stays[w][stays[w].size() - 2].seat], &b = choices[now];
            stays[w].back().glides = a.x * b.x > 0 && std::hypot(a.x - b.x, a.y - b.y) < kGlide &&
                                     double(std::min(end - t, t - stays[w][stays[w].size() - 2].first)) > .4 * take.rate();
          }
        }
        t = end;
      }
  // Where each stands from its place on, `moves` or changing at once.
  struct Course {
    std::vector<std::uint8_t> there, moving;
    std::vector<Vec2> by;
  };
  const auto run = [&](std::size_t w, bool moves) {
    Course c{std::vector<std::uint8_t>(take.instants), std::vector<std::uint8_t>(take.instants), std::vector<Vec2>(take.instants)};
    for (const Stay& s : stays[w])
      for (std::size_t t = s.first; t < s.last; ++t) c.there[t] = 1, c.by[t] = {choices[s.seat].x, choices[s.seat].y};
    for (std::size_t k = 1; moves && k < stays[w].size(); ++k) {
      const Stay &a = stays[w][k - 1], &b = stays[w][k];
      if (!b.glides) continue;
      const Seat &p = choices[a.seat], &q = choices[b.seat];
      const double takes = (.4 + .5 * std::hypot(p.x - q.x, p.y - q.y)) * take.rate();
      const std::size_t half = std::min({std::size_t(takes / 2), (a.last - a.first) / 2, (b.last - b.first) / 2});
      for (std::size_t t = b.first - half; t < b.first + half; ++t) {
        const double x = double(t + half - b.first) / double(2 * half), e = x * x * x * (x * (6 * x - 15) + 10);
        c.by[t] = {p.x + e * (q.x - p.x), p.y + e * (q.y - p.y)}, c.moving[t] = 1;
      }
    }
    return c;
  };
  const auto as_taken = [&](std::size_t w, const Course& c, std::size_t t) {
    const Vec2 p = at[w][t], d = c.by[t];
    return Taken{c.there[t] != 0, !on, words_at(p, {d[0], d[1]}, shot.words[w], on), p, {p[0] + d[0], p[1] + d[1]}};
  };
  const auto meet = [&](const Taken& a, const Taken& b) {
    return a.there && b.there && (touch(a.words, b.words, shot.gap / 2) > 0 || (a.leads && through(a.from, a.turn, b.words)) || (b.leads && through(b.from, b.turn, a.words)));
  };
  std::vector<Course> courses(n), steps(n);
  for (std::size_t w = 0; w < n; ++w) courses[w] = run(w, true), steps[w] = run(w, false);
  // A move that would take a name over another is none: it goes and comes on again. Of two that move the later one gives way.
  for (bool again = !on; again;) {
    again = false;
    for (std::size_t w = 0; w < n; ++w)
      for (std::size_t t = 0; t < take.instants; ++t) {
        if (!courses[w].moving[t]) continue;
        std::size_t gives = n;
        for (std::size_t o = 0; o < taken.size() && gives == n; ++o) {
          if (o == w) continue;
          const Taken other = o < n ? as_taken(o, courses[o], t) : taken[o][t / step];
          if (!meet(as_taken(w, courses[w], t), other)) continue;
          if (meet(as_taken(w, steps[w], t), o < n ? as_taken(o, steps[o], t) : other)) continue;
          gives = o < n && o > w && courses[o].moving[t] ? o : w;
        }
        if (gives == n) continue;
        Stay* nearest = nullptr;
        const auto away = [&](const Stay& s) { return s.first > t ? s.first - t : t - s.first; };
        for (Stay& s : stays[gives])
          if (s.glides && (!nearest || away(s) < away(*nearest))) nearest = &s;
        nearest->glides = false, courses[gives] = run(gives, true), again = true;
      }
  }

  for (std::size_t w = 0; w < n; ++w)
    for (std::size_t k = 0; k < stays[w].size(); ++k) {
      const bool after = stays[w][k].after;
      const std::size_t from = stays[w][k].first;
      while (k + 1 < stays[w].size() && stays[w][k + 1].glides) ++k;
      const std::size_t to = stays[w][k].last;
      Piece p;
      p.shown = stretch(take, from, to, after, k + 1 < stays[w].size() && stays[w][k + 1].after);
      p.side = on ? 0 : choices[stays[w][k].seat].x > 0 ? 1 : -1;
      for (std::size_t t = from; t < to; ++t) {
        const Vec2& by = courses[w].by[t];
        p.at.push_back({at[w][t][0] + by[0] + (on ? 0 : p.side * kShelf), at[w][t][1] + by[1]});
      }
      out[w].push_back(std::move(p));
    }
}

}  // namespace palladion::names
