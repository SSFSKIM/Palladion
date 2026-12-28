#include "palladion/scene/clouds.h"

#include <algorithm>
#include <cmath>

#include "palladion/scene/hashes.h"

namespace palladion::scene {
namespace {
float mix(float a, float b, float t) { return a + (b - a) * t; }
float unit(float x) { return std::clamp(x, 0.f, 1.f); }
float smooth(float a, float b, float x) {
  const float t = unit((x - a) / (b - a));
  return t * t * (3 - 2 * t);
}

/// How wide a ball is that has come so far, and frays.
float width(float high, float by) { return (.4f + .6f * std::pow(high, .7f)) * (1 - .4f * by); }
/// How much of its way it has to go still, or how far it has gone on: a share of `rises`.
float comes(float high, float drawn) { return (high - 1) * (high < 1 ? 1 : drawn); }
/// What an age makes of a ball.
struct Life {
  float high = 1;            // how much of its way it has come, of that at the age 1; to a little over 1
  float wide = 1;            // how wide it is, of that
  float torn = 0, left = 1;  // how much of it is torn, and how much of its mist is there
  static constexpr float kLeast = 1e-3f;  // so that nothing is divided by 0, whatever a row says
  /// How far it has come of all the way that it ever goes.
  static float rise(float age, const std::array<float, 4>& life) {
    const float born = std::min(life[0], 1 - kLeast), full = std::max(life[1], born + kLeast), x = 1 - unit((age - born) / (full - born));
    return 1 - x * x;
  }
  static Life of(float age, const std::array<float, 4>& life) {
    const float frays = std::max(life[2], 1.f), gone = std::max(life[3], frays + kLeast);
    const float by = smooth(frays, gone, age), still = 1 - by;
    Life o;
    o.high = rise(age, life) / rise(1, life), o.wide = width(o.high, by);
    o.torn = std::max(.7f * (1 - smooth(0, .5f, o.high)), smooth(0, .4f, by));
    o.left = smooth(0, .3f, o.high) * still * still * still;
    return o;
  }
};

/// A row's ball with nothing in it that isn't a number, or that no ball is; whether there is one.
bool plain(Cloud::Ball& b) {
  if (!(b.radius > 0) || !std::isfinite(b.radius + b.at[0] + b.at[1] + b.at[2] + b.moved[0] + b.moved[1] + b.moved[2])) return false;
  b.flat = std::isfinite(b.flat) ? std::clamp(b.flat, .01f, 100.f) : 1, b.lumps = std::isfinite(b.lumps) ? std::max(b.lumps, 0.f) : 1;
  b.torn = unit(b.torn), b.thin = unit(b.thin), b.sheet = unit(b.sheet);
  return true;
}
bool lives(const Puffs::Puff& x) { return x.life[3] < std::numeric_limits<float>::infinity(); }

Cloud made(const Puffs& p, float age) {
  Cloud c;
  c.lump = p.heads, c.billow = p.heads / 8, c.soft = p.edge, c.torn = p.ragged, c.wind = p.wind, c.seed = p.seed;
  if (p.base) c.floor = 0;
  c.balls.reserve(p.all.size());
  std::array<float, 4> last{};
  Life l;
  bool first = true;
  for (const Puffs::Puff& x : p.all) {
    Cloud::Ball b = x.ball;
    if (!plain(b)) continue;
    if (age != 1 && lives(x)) {
      if (first || x.life != last) l = Life::of(age, x.life), last = x.life, first = false;  // parts of one life mostly follow each other
      const float on = comes(l.high, x.drawn);
      for (std::size_t k = 0; k < 3; ++k) {
        const float way = x.rises[k] * on;
        b.at[k] += x.spreads[k] * (l.wide - 1) + way, b.moved[k] += way;
      }
      b.radius *= l.wide, b.torn = mix(b.torn, 1, l.torn), b.thin *= l.left;
    }
    if (b.thin > 0 && b.radius > 0 && (!p.base || b.at[2] + b.radius * b.flat > -c.lump)) c.balls.push_back(b);
  }
  return c;
}

/// Boxes about them, by where in all of it their middles lie: at most six along its longest side.
std::vector<Cloud::Box> boxes_of(const Cloud& c) {
  constexpr std::size_t kFew = 48, kAlong = 6;
  if (c.balls.size() <= kFew) return {};
  constexpr float kMost = std::numeric_limits<float>::infinity();
  Cloud::Box all{{kMost, kMost, kMost}, {-kMost, -kMost, -kMost}};
  for (const auto& b : c.balls)
    for (std::size_t k = 0; k < 3; ++k) all.low[k] = std::min(all.low[k], b.at[k]), all.high[k] = std::max(all.high[k], b.at[k]);
  const float side = std::max({all.high[0] - all.low[0], all.high[1] - all.low[1], all.high[2] - all.low[2], 1e-30f}) / float(kAlong);
  std::array<Cloud::Box, kAlong * kAlong * kAlong> parts;
  parts.fill({{kMost, kMost, kMost}, {-kMost, -kMost, -kMost}});
  for (const auto& b : c.balls) {
    std::size_t at = 0;
    for (std::size_t k = 0; k < 3; ++k) at = at * kAlong + std::min(std::size_t((b.at[k] - all.low[k]) / side), kAlong - 1);
    const auto [wide, high] = c.reach(b);
    for (std::size_t k = 0; k < 3; ++k) {
      const float r = float(k == 2 ? high : wide);
      parts[at].low[k] = std::min(parts[at].low[k], b.at[k] - r), parts[at].high[k] = std::max(parts[at].high[k], b.at[k] + r);
    }
  }
  std::vector<Cloud::Box> out;
  std::ranges::copy_if(parts, std::back_inserter(out), [](const Cloud::Box& b) { return b.low[0] <= b.high[0]; });
  return out;
}
}  // namespace

Cloud cloud_of(const Puffs& p, double age, const CloudBox* always) {
  Cloud c = made(p, float(age));
  c.boxes = boxes_of(c);
  if (always) c.ages = true, c.low = always->low, c.high = always->high;
  c.hash = cloud_hash(c);
  return c;
}
Cloud gas_of(const Cloud::Gas& gas, const CloudBox& now, const CloudBox& always) {
  Cloud c;
  c.gas = gas, c.boxes = {{now.low, now.high}}, c.ages = true, c.low = always.low, c.high = always.high;
  c.hash = cloud_hash(c);
  return c;
}
CloudBox cloud_box(const Puffs& p) {
  constexpr float kMost = std::numeric_limits<float>::infinity();
  CloudBox out{{kMost, kMost, kMost}, {-kMost, -kMost, -kMost}};
  Cloud c;
  c.lump = p.heads, c.billow = p.heads / 8;
  for (const Puffs::Puff& x : p.all) {
    Cloud::Ball b = x.ball;
    if (!plain(b)) continue;
    const std::array<double, 2> all = c.reach(b), heads{all[0] - b.radius, all[1] - b.radius * double(b.flat)};
    const auto hold = [&](std::size_t a, double from, double to, double w) {
      const std::size_t up = a == 2;
      out.low[a] = std::min(out.low[a], float(from - w * (all[up] - heads[up]) - heads[up])), out.high[a] = std::max(out.high[a], float(to + w * (all[up] - heads[up]) + heads[up]));
    };
    if (!lives(x)) {
      for (std::size_t a = 0; a < 3; ++a) hold(a, b.at[a], b.at[a], 1);
      continue;
    }
    // Its way in steps, from where it is born to the farthest it comes, in each of which both how far it has come and how wide it is
    // only grow; and while it frays it is narrower by up to 2 / 5. So it is nowhere else at any age.
    constexpr int kSteps = 8;
    const float end = 1 / Life::rise(1, x.life);
    for (int k = 0; k < kSteps; ++k) {
      const float a0 = end * float(k) / kSteps, a1 = end * float(k + 1) / kSteps, w0 = width(a0, 1), w1 = width(a1, 0);
      for (std::size_t a = 0; a < 3; ++a) {
        const auto [s0, s1] = std::minmax({x.spreads[a] * (w0 - 1), x.spreads[a] * (w1 - 1)});
        const auto [r0, r1] = std::minmax({x.rises[a] * comes(a0, x.drawn), x.rises[a] * comes(std::clamp(1.f, a0, a1), x.drawn), x.rises[a] * comes(a1, x.drawn)});
        hold(a, b.at[a] + s0 + r0, b.at[a] + s1 + r1, w1);
      }
    }
  }
  for (std::size_t a = 0; a < 3; ++a)
    if (!(out.low[a] <= out.high[a])) out.low[a] = out.high[a] = 0;  // nothing of it, ever
  return out;
}

}  // namespace palladion::scene
