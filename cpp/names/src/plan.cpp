#include "palladion/names/plan.h"

#include <limits>

#include "plan_impl.h"

namespace palladion::names {
namespace {

constexpr double kTooFast = 8;  // units a second, at which nobody reads a name or finds its place

using Runs = std::vector<std::pair<std::size_t, std::size_t>>;

Runs runs(const std::vector<std::uint8_t>& on) {
  Runs out;
  for (std::size_t t = 0; t < on.size(); ++t)
    if (on[t] && (t == 0 || !on[t - 1])) out.push_back({t, t + 1});
    else if (on[t]) out.back().second = t + 1;
  return out;
}

/// Its stretches without the gaps too short to matter, and then without the shows too short to read. What an end of the
/// take cuts short may be longer than is seen of it, and stays.
Runs steady(const std::vector<std::uint8_t>& on, double rate) {
  Runs joined, out;
  for (const auto& r : runs(on))
    if (!joined.empty() && double(r.first - joined.back().second) < kShortGap * rate) joined.back().second = r.second;
    else joined.push_back(r);
  for (const auto& r : joined)
    if (r.first == 0 || r.second == on.size() || double(r.second - r.first) >= kShortShow * rate) out.push_back(r);
  return out;
}

/// A place's course in the take: where it is Out, what stands nearest in time, so that nothing smooth is led astray.
std::vector<Vec2> filled(const Place& place, std::size_t first, std::size_t count) {
  std::vector<Vec2> out(place.at.begin() + std::ptrdiff_t(first), place.at.begin() + std::ptrdiff_t(first + count));
  std::vector<std::size_t> good;
  for (std::size_t t = 0; t < count; ++t)
    if (place.sight[first + t] != Sight::Out && std::isfinite(out[t][0]) && std::isfinite(out[t][1])) good.push_back(t);
  if (good.empty()) return std::vector<Vec2>(count, Vec2{0, 0});
  std::size_t next = 0;
  for (std::size_t t = 0; t < count; ++t) {
    while (next < good.size() && good[next] < t) ++next;
    if (next < good.size() && good[next] == t) continue;
    if (next == 0) out[t] = out[good[0]];
    else if (next == good.size()) out[t] = out[good.back()];
    else {
      // The later one is still as it was given: it lies ahead.
      const std::size_t a = good[next - 1], b = good[next];
      const double k = double(t - a) / double(b - a);
      for (int c = 0; c < 2; ++c) out[t][c] = out[a][c] + k * (out[b][c] - out[a][c]);
    }
  }
  return out;
}

}  // namespace

double Stretch::at(double instant, double rate) const {
  if (instant < double(first) || instant >= double(last)) return 0;
  const double up = in > 0 ? ease((instant - double(first)) / (in * rate)) : 1;
  const double down = out > 0 ? ease((double(last) - instant) / (out * rate)) : 1;
  return std::min(up, down);
}

Vec2 Piece::where(double instant) const {
  if (at.size() < 2) return at.empty() ? Vec2{0, 0} : at[0];
  const double t = std::max(instant - double(shown.first), 0.);
  const std::size_t i = std::min(std::size_t(t), at.size() - 2);
  const double k = std::min(t - double(i), 2.);
  return {at[i][0] + k * (at[i + 1][0] - at[i][0]), at[i][1] + k * (at[i + 1][1] - at[i][1])};
}

std::vector<double> bell(std::span<const double> values, double deviation) {
  std::vector<double> out(values.begin(), values.end());
  const std::ptrdiff_t reach = std::ptrdiff_t(std::ceil(4 * deviation)), n = std::ptrdiff_t(values.size());
  if (!(deviation > 0) || n < 2) return out;
  std::vector<double> weight(std::size_t(reach) + 1);
  double sum = 0;
  for (std::ptrdiff_t k = 0; k <= reach; ++k)
    weight[std::size_t(k)] = std::exp(-.5 * double(k * k) / (deviation * deviation)), sum += (k ? 2 : 1) * weight[std::size_t(k)];
  for (double& w : weight) w /= sum;
  for (std::ptrdiff_t t = 0; t < n; ++t) {
    double s = weight[0] * values[std::size_t(t)];
    for (std::ptrdiff_t k = 1; k <= reach; ++k)
      s += weight[std::size_t(k)] * (values[std::size_t(std::max<std::ptrdiff_t>(t - k, 0))] + values[std::size_t(std::min(t + k, n - 1))]);
    out[std::size_t(t)] = s;
  }
  return out;
}

std::vector<Vec2> bell(std::span<const Vec2> values, double deviation) {
  std::vector<double> one(values.size());
  std::vector<Vec2> out(values.size());
  for (int c = 0; c < 2; ++c) {
    for (std::size_t t = 0; t < values.size(); ++t) one[t] = values[t][c];
    const std::vector<double> s = bell(one, deviation);
    for (std::size_t t = 0; t < values.size(); ++t) out[t][c] = s[t];
  }
  return out;
}

std::vector<std::size_t> course(std::span<const double> costs, std::size_t choices, double change) {
  const std::size_t moments = choices ? costs.size() / choices : 0;
  if (!moments) return {};
  std::vector<double> sum(costs.begin(), costs.begin() + std::ptrdiff_t(choices));
  std::vector<std::uint32_t> from(costs.size());
  const auto least = [&] { return std::size_t(std::min_element(sum.begin(), sum.end()) - sum.begin()); };
  for (std::size_t t = 1; t < moments; ++t) {
    const std::size_t best = least();
    const double by_change = sum[best] + change;
    for (std::size_t c = 0; c < choices; ++c) {
      const bool changed = by_change < sum[c];
      from[t * choices + c] = std::uint32_t(changed ? best : c);
      sum[c] = (changed ? by_change : sum[c]) + costs[t * choices + c];
    }
  }
  std::vector<std::size_t> out(moments);
  out[moments - 1] = least();
  for (std::size_t t = moments - 1; t > 0; --t) out[t - 1] = from[t * choices + out[t]];
  return out;
}

std::vector<std::size_t> cheapest(const std::vector<double>& costs, std::size_t choices, double change) {
  return course(costs, choices, change);
}

bool cross(const Vec2& p, const Vec2& a, const Vec2& q, const Vec2& b) {
  const auto turn = [](const Vec2& o, const Vec2& u, const Vec2& v) {
    return (u[0] - o[0]) * (v[1] - o[1]) - (u[1] - o[1]) * (v[0] - o[0]);
  };
  return turn(p, a, q) * turn(p, a, b) < 0 && turn(q, b, p) * turn(q, b, a) < 0;
}

Stretch stretch(const Take& take, std::size_t first, std::size_t last, bool after_another, bool before_another) {
  Stretch s{first, last, first ? take.shot->fade : 0, last < take.instants ? take.shot->fade : 0};
  if (after_another) s.in = kChange;
  if (before_another) s.out = kChange;
  // A short one comes and goes in half of it each.
  const double half = double(last - first) / 2 / take.rate();
  s.in = std::min(s.in, half), s.out = std::min(s.out, half);
  return s;
}

Planned plan(const Shot& shot) {
  Planned out;
  out.words.resize(shot.words.size());
  for (std::size_t w = 0; w < shot.words.size(); ++w) out.words[w].places.resize(shot.words[w].places.size());
  std::vector<std::size_t> ends;
  for (const std::size_t c : shot.cuts)
    if (c > 0 && c < shot.instants && (ends.empty() || c > ends.back())) ends.push_back(c);
  ends.push_back(shot.instants);

  std::vector<Take> takes;
  std::size_t first = 0;
  for (const std::size_t end : ends) {
    Take take;
    take.shot = &shot, take.first = first, take.instants = end - first;
    take.step = std::max<std::size_t>(1, std::size_t(std::lround(shot.rate / 10)));
    first = end;
    if (!take.instants) continue;
    const double rate = shot.rate;
    for (std::size_t w = 0; w < shot.words.size(); ++w) {
      const Word& word = shot.words[w];
      std::vector<std::vector<Vec2>> at;
      std::vector<std::vector<double>> weight;
      std::vector<std::uint8_t> on(take.instants), seen(take.instants);
      for (std::size_t p = 0; p < word.places.size(); ++p) {
        const Place& place = word.places[p];
        at.push_back(filled(place, take.first, take.instants));
        for (std::size_t t = 0; t < take.instants; ++t) {
          const Sight s = place.sight[take.first + t];
          seen[t] = s == Sight::Seen;
        }
        const Runs held = steady(seen, rate);
        std::vector<double> there(take.instants);
        for (const auto& [a, b] : held) {
          Stretch s = stretch(take, a, b, false, false);
          s.first += take.first, s.last += take.first;
          out.words[w].places[p].push_back(s);
          for (std::size_t t = a; t < b; ++t) there[t] = 1;
        }
        for (std::size_t t = 0; t < take.instants; ++t)
          on[t] |= shot.keeps_hidden ? place.sight[take.first + t] != Sight::Out : there[t] > 0;
        weight.push_back(std::move(there));
      }
      // With several places the name is level with the middle of those that are seen, which moves over as one goes.
      std::vector<Vec2> middle = at.empty() ? std::vector<Vec2>(take.instants) : at[0];
      if (at.size() > 1) {
        for (auto& there : weight) there = bell(there, .35 * rate);
        for (std::size_t t = 0; t < take.instants; ++t) {
          Vec2 sum{0, 0};
          double all = 0;
          for (std::size_t p = 0; p < at.size(); ++p) {
            const double k = weight[p][t] + 1e-3;
            sum[0] += k * at[p][t][0], sum[1] += k * at[p][t][1], all += k;
          }
          middle[t] = {sum[0] / all, sum[1] / all};
        }
      }
      take.near.push_back(bell(middle, .10 * rate));
      take.smooth.push_back(bell(middle, .35 * rate));
      const std::vector<Vec2>& m = take.smooth.back();
      for (std::size_t t = 0; t + 1 < take.instants; ++t)
        if (std::hypot(m[t + 1][0] - m[t][0], m[t + 1][1] - m[t][1]) * rate > kTooFast) on[t] = 0;
      Runs whole = steady(on, rate), cut;
      for (auto [a, b] : whole) {
        // Between two ends of its leader too it isn't there for less than is read.
        const std::size_t from = a;
        const auto add = [&](std::size_t end) {
          if ((a == from && end == b) || double(end - a) >= kShortShow * rate) cut.push_back({a, end});
          a = end;
        };
        for (const std::size_t at : word.breaks)
          if (at > take.first + a && at < take.first + b) add(at - take.first);
        add(b);
      }
      take.on.push_back(std::move(cut));
    }
    takes.push_back(std::move(take));
  }

  for (Take& take : takes) {
    take.reach.resize(take.instants);
    for (std::size_t t = 0; t < take.instants; ++t) {
      if (!shot.reach.empty()) {
        take.reach[t] = shot.reach[take.first + t];
        continue;
      }
      constexpr double kFar = std::numeric_limits<double>::infinity();
      Area a{kFar, kFar, -kFar, -kFar};
      for (const auto& m : take.smooth)
        a = {std::min(a.left, m[t][0]), std::min(a.low, m[t][1]), std::max(a.right, m[t][0]), std::max(a.high, m[t][1])};
      take.reach[t] = a;
    }
    Pieces pieces(shot.words.size());
    const bool in_margins = shot.stand == Stand::Margins && margins_hold(take);
    if (shot.stand == Stand::Margins && !in_margins) out.beside = true;
    in_margins ? margins(take, pieces) : beside(take, pieces);
    for (std::size_t w = 0; w < pieces.size(); ++w)
      for (Piece& p : pieces[w]) {
        p.shown.first += take.first, p.shown.last += take.first;
        out.words[w].pieces.push_back(std::move(p));
      }
  }
  return out;
}

}  // namespace palladion::names
