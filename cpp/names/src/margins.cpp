// Names in two columns, left and right of the thing.
#include <limits>
#include <numeric>

#include "plan_impl.h"

namespace palladion::names {
namespace {

constexpr double kSideChange = 1.2;   // what a change of sides costs, in seconds of an even choice's difference
constexpr double kOrderChange = .9;   // and one of the order
constexpr double kOver = 3;           // a second of a leader that crosses the whole thing
constexpr double kCrossing = 2.5;     // a second of two leaders that cross
constexpr double kNoRoom = 20;        // a second of a column that is over full
constexpr double kEven = 1;            // a second on a side whose column is full already, as far as it is
constexpr double kNone = 4;                   // a second of no name: worse than its worst side
constexpr double kSlide = .6;         // seconds in which room opens for a name before it comes
constexpr double kShelf = .36;        // from the column to where the leader turns to its place
constexpr double kCalm = 1.5;         // units a second that no name goes faster than
constexpr double kBells[] = {.16, .24, .36, .54, .8, 1.2};  // seconds; the first that is calm

/// A name on one side, for a while.
struct Stay {
  std::size_t word, first, last;
  int side;
};

struct Columns {
  std::vector<double> left, right;  // of each instant, the column's inner edge
  bool hold = true;
};

/// Clear of the farthest that the thing reaches in the take. Where that leaves no room for the widest name, clear of what
/// it reaches about each moment, so that the columns give way slowly.
Columns columns(const Take& take) {
  const Shot& shot = *take.shot;
  double wide = 0;
  for (const Word& w : shot.words) wide = std::max(wide, w.width);
  const double least = shot.area.left + wide, most = shot.area.right - wide;
  Columns out;
  std::vector<double> l(take.instants), r(take.instants);
  for (std::size_t t = 0; t < take.instants; ++t) l[t] = take.reach[t].left - shot.buff, r[t] = take.reach[t].right + shot.buff;
  const double far_l = *std::min_element(l.begin(), l.end()), far_r = *std::max_element(r.begin(), r.end());
  if (far_l >= least && far_r <= most) {
    out.left.assign(take.instants, far_l), out.right.assign(take.instants, far_r);
    return out;
  }
  const std::ptrdiff_t about = std::ptrdiff_t(1.2 * take.rate()), n = std::ptrdiff_t(take.instants);
  std::vector<double> el(l), er(r);
  for (std::ptrdiff_t t = 0; t < n; ++t)
    for (std::ptrdiff_t k = std::max<std::ptrdiff_t>(t - about, 0); k < std::min(t + about + 1, n); ++k)
      el[std::size_t(t)] = std::min(el[std::size_t(t)], l[std::size_t(k)]), er[std::size_t(t)] = std::max(er[std::size_t(t)], r[std::size_t(k)]);
  out.left = bell(el, .4 * take.rate()), out.right = bell(er, .4 * take.rate());
  std::size_t bad = 0;
  for (std::size_t t = 0; t < take.instants; ++t) {
    // A tenth of a name's width past the edge of the thing is no harm to either.
    if (out.left[t] < least - .1 * wide || out.right[t] > most + .1 * wide) ++bad;
    out.left[t] = std::max(out.left[t], least), out.right[t] = std::min(out.right[t], most);
  }
  out.hold = bad == 0;
  return out;
}

/// The heights nearest to the levels wanted at which names in this order, from the lowest, stay apart: least squares by
/// pooling neighbours. `room` is what each needs, its gap included; both go to 0 for one that isn't there. Then into the
/// area, which keeps the least squares (all of them are of numbers that only grow, cut off at two bounds).
void settle(std::span<const double> levels, std::span<const double> room, std::span<const double> weight, double low, double high,
            std::vector<double>& out) {
  struct Block {
    double sum, weight;
    std::size_t count;
  };
  const std::size_t n = levels.size();
  std::vector<Block> blocks;
  double before = 0;
  out.resize(n);
  for (std::size_t i = 0; i < n; ++i) {
    out[i] = before + room[i] / 2, before += room[i];
    const double w = std::max(weight[i], 1e-3);
    Block b{(levels[i] - out[i]) * w, w, 1};
    while (!blocks.empty() && blocks.back().sum / blocks.back().weight > b.sum / b.weight)
      b.sum += blocks.back().sum, b.weight += blocks.back().weight, b.count += blocks.back().count, blocks.pop_back();
    blocks.push_back(b);
  }
  const double top = std::max(high - before, low);
  std::size_t i = 0;
  for (const Block& b : blocks) {
    const double at = std::clamp(b.sum / b.weight, low, top);
    for (std::size_t k = 0; k < b.count; ++k) out[i++] += at;
  }
}

class Column {
 public:
  Column(const Take& take, int side, const std::vector<double>& edge, std::vector<Stay> stays)
      : take_(take), shot_(*take.shot), side_(side), edge_(edge), stays_(std::move(stays)) {}

  std::vector<Stay> run(std::vector<std::vector<double>>& heights) {
    cut();
    order();
    uncross();
    heights = places();
    return stays_;
  }

 private:
  /// A name that was planned before: it stands where it does, and the others keep clear of it.
  bool fixed(std::size_t word) const { return word >= shot_.words.size() - shot_.others.size(); }
  double room(std::size_t word) const { return shot_.words[word].height + shot_.gap; }
  std::size_t slide() const { return std::size_t(std::ceil(kSlide * take_.rate())); }

  /// Room for a stay, 0 to 1, whole from well before it comes to well after it went: what is smoothed then has all of it.
  double there(const Stay& s, std::size_t t) const {
    const double held = .3 * take_.rate(), slide = kSlide * take_.rate();
    const double up = s.first ? ease((double(t) - double(s.first) + held) / slide + 1) : 1;
    const double down = s.last < take_.instants ? ease((double(s.last) + held - double(t)) / slide + 1) : 1;
    return std::min(up, down);
  }

  /// What it costs a second that `a` stands above `b`, by where the two would stand alone.
  double above(std::size_t a, std::size_t b, std::size_t t) const {
    const Vec2 &p = take_.smooth[a][t], &q = take_.smooth[b][t];
    const double apart = (room(a) + room(b)) / 2;
    double ya = p[1], yb = q[1];
    if (ya - yb < apart) {
      const double mid = fixed(a) ? ya - apart / 2 : fixed(b) ? yb + apart / 2 : (ya + yb) / 2;
      ya = mid + apart / 2, yb = mid - apart / 2;
    }
    const double none = (fixed(b) && ya + shot_.words[a].height / 2 > shot_.area.high) || (fixed(a) && yb - shot_.words[b].height / 2 < shot_.area.low) ? kNoRoom : 0;
    const double turn = edge_[t] - side_ * kShelf;
    return (std::fabs(ya - p[1]) + std::fabs(yb - q[1])) / apart + (cross(p, {turn, ya}, q, {turn, yb}) ? kCrossing : 0) + none;
  }

  /// The instants in which both are there or room for both is.
  std::pair<std::size_t, std::size_t> together(const Stay& a, const Stay& b) const {
    const std::size_t s = std::max(a.first, b.first), e = std::min(a.last, b.last), more = slide() + std::size_t(.3 * take_.rate()) + 1;
    return {s > more ? s - more : 0, std::min(e + more, take_.instants)};
  }

  /// Where two names of a column had better change their order, one of them goes and comes on anew. One such change of a
  /// name serves all the names that it passes about then.
  void cut() {
    struct Pass {
      std::size_t a, b, at;  // two words, and when
    };
    std::vector<Pass> passes;
    const std::size_t step = take_.step;
    const double dt = double(step) / take_.rate();
    for (std::size_t i = 0; i < stays_.size(); ++i)
      for (std::size_t j = 0; j < i; ++j) {
        const Stay &a = stays_[i], &b = stays_[j];
        const std::size_t s = std::max(a.first, b.first), e = std::min(a.last, b.last);
        if (a.word == b.word || s >= e || (fixed(a.word) && fixed(b.word))) continue;
        std::vector<double> costs;
        for (std::size_t t = s; t < e; t += step)
          costs.push_back(above(a.word, b.word, t) * dt), costs.push_back(above(b.word, a.word, t) * dt);
        const auto way = course(costs, 2, kOrderChange);
        for (std::size_t k = 1; k < way.size(); ++k)
          if (way[k] != way[k - 1]) passes.push_back({a.word, b.word, s + k * step});
      }
    const std::size_t about = std::size_t(.6 * take_.rate()), least = std::size_t(kShortShow * take_.rate());
    const auto stay_of = [&](std::size_t word, std::size_t at) {
      std::size_t i = 0;
      while (i < stays_.size() && !(stays_[i].word == word && stays_[i].first < at && at < stays_[i].last)) ++i;
      return i;
    };
    while (!passes.empty()) {
      std::size_t best = 0, best_stay = 0, best_at = 0;
      std::size_t best_rest = 0;
      for (const Pass& p : passes)
        for (const std::size_t word : {p.a, p.b}) {
          const std::size_t i = stay_of(word, p.at);
          if (i == stays_.size() || fixed(word)) continue;
          const std::size_t before = p.at - stays_[i].first, after = stays_[i].last - p.at, rest = std::min(before, after);
          // At an end of the shot less will do: what the picture stops on has to be right.
          if (before < (stays_[i].first ? least : least / 2) || after < (stays_[i].last < take_.instants ? least : least / 2)) continue;
          std::size_t serves = 0;
          for (const Pass& q : passes)
            serves += (q.a == word || q.b == word) && std::max(q.at, p.at) - std::min(q.at, p.at) <= about;
          if (serves > best || (serves == best && rest > best_rest)) best = serves, best_rest = rest, best_stay = i, best_at = p.at;
        }
      if (!best) break;  // what is left lies too near an end of both
      const std::size_t word = stays_[best_stay].word;
      std::erase_if(passes, [&](const Pass& q) {
        return (q.a == word || q.b == word) && std::max(q.at, best_at) - std::min(q.at, best_at) <= about;
      });
      Stay later = stays_[best_stay];
      later.first = best_at, stays_[best_stay].last = best_at;
      stays_.push_back(later);
    }
  }

  /// One order of all stays, from the lowest, that holds for every instant: whichever of them are there stand by it, so
  /// none ever has to pass another. The pairs that care most have their way first, and a pair for which that would close
  /// a circle has the other way.
  void order() {
    const std::size_t n = stays_.size(), step = take_.step;
    struct Pair {
      std::size_t low, high;
      double strength;
    };
    std::vector<Pair> pairs;
    for (std::size_t i = 0; i < n; ++i)
      for (std::size_t j = 0; j < i; ++j) {
        const auto [s, e] = together(stays_[i], stays_[j]);
        if (s >= e) continue;
        double sum = 0;
        const std::size_t both_s = std::max(stays_[i].first, stays_[j].first), both_e = std::min(stays_[i].last, stays_[j].last);
        for (std::size_t t = s; t < e; t += step) {
          const double k = t >= both_s && t < both_e ? 1 : .05;
          sum += k * (above(stays_[j].word, stays_[i].word, t) - above(stays_[i].word, stays_[j].word, t));
        }
        pairs.push_back(sum > 0 ? Pair{j, i, sum} : Pair{i, j, -sum});
      }
    std::stable_sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.strength > b.strength; });
    std::vector<std::vector<std::uint8_t>> under(n, std::vector<std::uint8_t>(n));  // under[a][b]: a stands below b
    for (const Pair& p : pairs) {
      const auto [a, b] = under[p.high][p.low] ? std::pair{p.high, p.low} : std::pair{p.low, p.high};
      if (under[a][b]) continue;
      for (std::size_t x = 0; x < n; ++x)
        if (x == a || under[x][a])
          for (std::size_t y = 0; y < n; ++y)
            if (y == b || under[b][y]) under[x][y] = 1;
    }
    std::vector<double> level(n);
    for (std::size_t i = 0; i < n; ++i) {
      std::size_t count = 0;
      for (std::size_t t = stays_[i].first; t < stays_[i].last; t += step) level[i] += take_.smooth[stays_[i].word][t][1], ++count;
      level[i] /= double(std::max<std::size_t>(count, 1));
    }
    std::vector<Stay> sorted;
    std::vector<std::uint8_t> done(n);
    for (std::size_t k = 0; k < n; ++k) {
      std::size_t next = n;
      for (std::size_t i = 0; i < n; ++i) {
        if (done[i]) continue;
        bool free = true;
        for (std::size_t j = 0; j < n && free; ++j) free = done[j] || !under[j][i];
        if (free && (next == n || level[i] < level[next])) next = i;
      }
      done[next] = 1, sorted.push_back(stays_[next]);
    }
    stays_ = std::move(sorted);
  }

  /// The heights of all stays at an instant, NaN for those that have no room there.
  /// `near`: the heights that they would have, else those of their places.
  void at(std::size_t t, const std::vector<Stay>& stays, std::vector<double>& out, const std::vector<std::vector<double>>* near = nullptr) {
    live_.clear(), levels_.clear(), rooms_.clear(), weights_.clear();
    for (std::size_t i = 0; i < stays.size(); ++i)
      if (const double w = there(stays[i], t); w > 0) {
        live_.push_back(i), levels_.push_back(near && !fixed(stays[i].word) ? (*near)[i][t] : take_.near[stays[i].word][t][1]);
        rooms_.push_back(w * room(stays[i].word)), weights_.push_back(fixed(stays[i].word) && t >= stays[i].first && t < stays[i].last ? 1e6 : w);
      }
    settle(levels_, rooms_, weights_, shot_.area.low, shot_.area.high, settled_);
    out.assign(stays.size(), std::numeric_limits<double>::quiet_NaN());
    for (std::size_t i = 0; i < live_.size(); ++i) out[live_[i]] = settled_[i];
  }

  /// What the order costs by where the names really stand; the crossings, pair by pair, in seconds.
  double cost(const std::vector<Stay>& stays, std::vector<double>* crossings) {
    const std::size_t n = stays.size(), step = 2 * take_.step;
    const double dt = double(step) / take_.rate();
    if (crossings) crossings->assign(n * n, 0);
    double sum = 0;
    std::vector<double> y;
    for (std::size_t t = 0; t < take_.instants; t += step) {
      at(t, stays, y);
      const double turn = edge_[t] - side_ * kShelf;
      for (std::size_t i = 0; i < n; ++i) {
        if (t < stays[i].first || t >= stays[i].last) continue;
        const Vec2& p = take_.near[stays[i].word][t];
        sum += dt * std::fabs(y[i] - p[1]) / room(stays[i].word) * (fixed(stays[i].word) ? 20 : 1);
        for (std::size_t j = 0; j < i; ++j) {
          if (t < stays[j].first || t >= stays[j].last) continue;
          if (!cross(p, {turn, y[i]}, take_.near[stays[j].word][t], {turn, y[j]})) continue;
          sum += dt * kCrossing;
          if (crossings) (*crossings)[i * n + j] += dt;
        }
      }
    }
    return sum;
  }

  /// Where the names push each other, leaders may still cross: then one of the two is tried on the other's far side.
  void uncross() {
    std::vector<double> crossings;
    double now = cost(stays_, &crossings);
    for (int tries = 0; tries < 40;) {
      const std::size_t n = stays_.size();
      std::vector<std::size_t> worst;
      for (std::size_t k = 0; k < crossings.size(); ++k)
        if (crossings[k] > .1) worst.push_back(k);
      std::stable_sort(worst.begin(), worst.end(), [&](std::size_t a, std::size_t b) { return crossings[a] > crossings[b]; });
      bool better = false;
      for (const std::size_t k : worst) {
        const std::ptrdiff_t high = std::ptrdiff_t(k / n), low = std::ptrdiff_t(k % n);
        for (int which = 0; which < 2 && !better; ++which, ++tries) {
          std::vector<Stay> other = stays_;
          const auto b = other.begin();
          which ? std::rotate(b + low, b + low + 1, b + high + 1) : std::rotate(b + low, b + high, b + high + 1);
          if (const double c = cost(other, nullptr); c < now - 1e-9) stays_ = std::move(other), better = true;
        }
        if (better || tries >= 40) break;
      }
      if (!better) break;
      now = cost(stays_, &crossings);
    }
  }

  std::vector<std::vector<double>> places() {
    const std::size_t n = stays_.size();
    std::vector<std::vector<double>> raw(n, std::vector<double>(take_.instants)), out;
    std::vector<double> y;
    for (std::size_t t = 0; t < take_.instants; ++t) {
      at(t, stays_, y);
      for (std::size_t i = 0; i < n; ++i) raw[i][t] = y[i];
    }
    // Past its room a stay keeps the height it had.
    for (std::vector<double>& r : raw) {
      std::size_t a = 0, b = r.size();
      while (a < b && std::isnan(r[a])) ++a;
      while (b > a && std::isnan(r[b - 1])) --b;
      if (a == b) continue;
      std::fill(r.begin(), r.begin() + std::ptrdiff_t(a), r[a]), std::fill(r.begin() + std::ptrdiff_t(b), r.end(), r[b - 1]);
    }
    // One bell for the whole column keeps every gap.
    for (const double seconds : kBells) {
      out.clear();
      double fastest = 0;
      for (std::size_t i = 0; i < n; ++i) {
        out.push_back(bell(raw[i], seconds * take_.rate()));
        for (std::size_t t = stays_[i].first + 1; t < stays_[i].last; ++t)
          fastest = std::max(fastest, std::fabs(out[i][t] - out[i][t - 1]) * take_.rate());
      }
      if (fastest <= kCalm) break;
    }
    // The bell took those that stand still for this column a little off their heights: the others give way to where they are.
    if (std::ranges::any_of(stays_, [&](const Stay& s) { return fixed(s.word); }))
      for (std::size_t t = 0; t < take_.instants; ++t) {
        at(t, stays_, y, &out);
        for (std::size_t i = 0; i < n; ++i)
          if (!std::isnan(y[i])) out[i][t] = y[i];
      }
    return out;
  }

  const Take& take_;
  const Shot& shot_;
  int side_;
  const std::vector<double>& edge_;
  std::vector<Stay> stays_;
  std::vector<std::size_t> live_;
  std::vector<double> levels_, rooms_, weights_, settled_;
};

}  // namespace

bool margins_hold(const Take& take) { return columns(take).hold; }

void margins(const Take& given, Pieces& out) {
  const Columns edges = columns(given);
  // The names that were planned before are words of these columns too, those that stand in them.
  Take take = given;
  Shot shot = *given.shot;
  take.shot = &shot;
  const std::size_t own = shot.words.size();
  double wide = 0;
  for (const Word& w : shot.words) wide = std::max(wide, w.width);
  std::vector<Stay> before[2];
  for (std::size_t o = 0; o < shot.others.size(); ++o) {
    const Word& word = *given.shot->other_words[o];
    shot.words.push_back(word);
    std::vector<Vec2> at(take.instants);
    for (const Piece& p : shot.others[o]->pieces) {
      const std::size_t a = std::max(p.shown.first, take.first), b = std::min(p.shown.last, take.first + take.instants);
      if (a >= b) continue;
      bool in[2] = {false, false};
      for (std::size_t t = a; t < b; ++t) {
        const Vec2 q = p.where(double(t));
        const double left = p.side > 0 ? q[0] : p.side < 0 ? q[0] - word.width : q[0] - word.width / 2;
        const std::size_t i = t - take.first;
        in[0] = in[0] || (left < edges.left[i] && left + word.width > edges.left[i] - wide);
        in[1] = in[1] || (left < edges.right[i] + wide && left + word.width > edges.right[i]);
        at[i] = {left + word.width / 2, q[1]};
      }
      for (int side = 0; side < 2; ++side)
        if (in[side]) before[side].push_back({own + o, a - take.first, b - take.first, side ? 1 : -1});
    }
    // Before it comes and after it went it stands where it will and did.
    const auto& pieces = shot.others[o]->pieces;
    for (std::size_t i = 0, k = 0; i < take.instants && !pieces.empty(); ++i) {
      const std::size_t t = take.first + i;
      while (k + 1 < pieces.size() && pieces[k].shown.last <= t && t - pieces[k].shown.last > pieces[k + 1].shown.first - std::min(t, pieces[k + 1].shown.first)) ++k;
      if (t < pieces[k].shown.first || t >= pieces[k].shown.last)
        at[i] = {at[i][0], pieces[k].where(double(std::clamp(t, pieces[k].shown.first, pieces[k].shown.last - 1)))[1]};
    }
    take.near.push_back(at), take.smooth.push_back(at);
  }
  const std::size_t step = take.step, moments = take.weighed();
  const double dt = double(step) / take.rate(), full = shot.area.high - shot.area.low + shot.gap;
  std::vector<double> load(2 * moments);  // of each side at each moment, by those that chose before
  std::vector<Stay> stays[2];
  for (int side = 0; side < 2; ++side)
    for (const Stay& s : before[side])
      for (std::size_t m = s.first / step; m < moments && m * step < s.last; ++m) load[2 * m + std::size_t(side)] += shot.words[s.word].height + shot.gap;
  for (std::size_t w = 0; w < own; ++w)
    for (const auto& [first, last] : take.on[w]) {
      const double room = shot.words[w].height + shot.gap;
      std::vector<double> costs;
      std::vector<std::size_t> at;
      for (std::size_t t = first; t < last; t += step) at.push_back(t);
      for (const std::size_t t : at) {
        const Area& r = take.reach[t];
        const double over = std::clamp((take.smooth[w][t][0] - r.left) / std::max(r.right - r.left, 1e-9), 0., 1.);
        for (int side = 0; side < 2; ++side) {
          const double held = load[2 * (t / step) + std::size_t(side)];
          costs.push_back(dt * (kOver * (side ? 1 - over : over) + kEven * held / full + (held + room > full ? kNoRoom : 0)));
        }
        costs.push_back(dt * kNone + (t == first ? 1e-6 : 0));
      }
      const auto way = course(costs, 3, kSideChange);
      for (std::size_t k = 0, from = 0; k < way.size(); ++k) {
        if (way[k] < 2) load[2 * (at[k] / step) + way[k]] += room;
        if (k + 1 < way.size() && way[k + 1] == way[k]) continue;
        const std::size_t end = k + 1 < way.size() ? at[k + 1] : last;
        if (way[k] < 2) stays[way[k]].push_back({w, at[from], end, way[k] ? 1 : -1});
        from = k + 1;
      }
    }
  for (int side = 0; side < 2; ++side) {
    if (stays[side].empty()) continue;
    stays[side].insert(stays[side].end(), before[side].begin(), before[side].end());
    const std::vector<double>& edge = side ? edges.right : edges.left;
    std::vector<std::vector<double>> heights;
    const std::vector<Stay> placed = Column(take, side ? 1 : -1, edge, stays[side]).run(heights);
    for (std::size_t i = 0; i < placed.size(); ++i) {
      if (placed[i].word >= own) continue;
      Piece p;
      p.shown.first = placed[i].first, p.shown.last = placed[i].last, p.side = placed[i].side;
      for (std::size_t t = p.shown.first; t < p.shown.last; ++t) p.at.push_back({edge[t], heights[i][t]});
      out[placed[i].word].push_back(std::move(p));
    }
  }
  for (std::vector<Piece>& pieces : out) {
    std::sort(pieces.begin(), pieces.end(), [](const Piece& a, const Piece& b) { return a.shown.first < b.shown.first; });
    for (std::size_t i = 0; i < pieces.size(); ++i)
      pieces[i].shown = stretch(take, pieces[i].shown.first, pieces[i].shown.last, i && pieces[i - 1].shown.last == pieces[i].shown.first,
                                i + 1 < pieces.size() && pieces[i + 1].shown.first == pieces[i].shown.last);
  }
}

}  // namespace palladion::names
